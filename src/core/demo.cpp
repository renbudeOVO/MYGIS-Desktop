#include "core/maps.h"
#include "map/layout.h"
#include "core/demo.h"
#include "core/geo.h"
#include "core/output.h"
#include "core/context.h"
#include "analysis/raster.h"
#include <gdal_priv.h>
#include <gdal_alg.h>
#include <QDir>
#include <QFileInfo>
#include <QRandomGenerator>
#include <cmath>
#include <array>

// A fully synthetic training landscape. Coordinates and names do not identify a real city.
namespace mygis {
namespace {
constexpr double ox=500000,oy=3300000;
constexpr double pi=3.141592653589793;
using Path=QVector<QPointF>;
Geometry polygon(const Path& path) {
    OGRLinearRing ring;
    for(const auto& p:path) ring.addPoint(ox+p.x(),oy+p.y());
    ring.closeRings();
    auto g=std::make_unique<OGRPolygon>();g->addRing(&ring);
    return owned(g.release());
}
Geometry line(const Path& path) {
    auto g=std::make_unique<OGRLineString>();
    for(const auto& p:path) g->addPoint(ox+p.x(),oy+p.y());
    return owned(g.release());
}
Geometry dot(QPointF p) {return owned(new OGRPoint(ox+p.x(),oy+p.y()));}
void feature(Layer& layer,Geometry g,QVector<QVariant> values) {
    layer.data.features.append(Feature{std::move(g),std::move(values),qint64(layer.data.features.size()+1)});
}
Layer layer(QString name,OGRwkbGeometryType kind,QString color,double lineWidth=1.,double fill=1.) {
    Layer l;
    l.name=name;l.data.crs="EPSG:32650";l.data.geometryType=kind;l.embedded=true;
    l.symbol.color=QColor(color);l.symbol.outline=lineWidth;l.symbol.fill=fill;
    l.data.fields={{"名称",OFTString}};
    return l;
}
double river(double x) {return 0.36*x+360*std::sin(x/1030.)-260*std::sin(x/660.)-180;}
double radius(double x) {return 205+105*std::sin(x/530.)+55*std::cos(x/320.);}
double north(double x) {return river(x)+radius(x)+38*std::sin(x/220.);}
double south(double x) {return river(x)-radius(x)-56*std::sin(x/136.);}

// Shared road vertices are also used for parcels, bus routes and bridge ends.
// Positive rows are on the north bank; row zero is the river.
QPointF node(int i,int row) {
    double d=(std::abs(row)-1)*214.;
    int s=row>0?1:-1;
    double x=i*270.-200+s*(55+.09*d+40*std::sin(d/520))+62*std::sin(i*.52+d*.0018);
    double bank=s>0?north(x):south(x);
    double mix=std::exp(-d/700);
    double inland=.33*x-170+s*423+90*std::sin(i*.58+s*d/940);
    return {x,mix*(bank+s*120)+(1-mix)*inland+s*d};
}

struct Parcel {
    QPointF a,b,c,d;
    QPointF at(double u,double v) const {
        return (a+(b-a)*u)*(1-v)+(d+(c-d)*u)*v;
    }
    Path outline(double l,double t,double r,double btm) const {
        return {at(l,t),at(r,t),at(r,btm),at(l,btm)};
    }
};

Path blob(double x,double y,double w,double h,int seed) {
    Path points;
    for(int i=0;i<180;++i) {
        auto a=2*pi*i/180.;
        auto r=1+.17*std::sin(seed+3*a)+.09*std::cos(seed+5*a)+.06*std::sin(seed+7*a)+
            .045*std::sin(13*a-.9*seed)+.021*std::sin(22*a+seed)+.01*std::cos(36*a);
        points<<QPointF(x+w*r*std::cos(a),y+h*r*std::sin(a));
    }
    return points;
}

double hill(double x,double y,double cx,double cy,double w,double h) {
    auto xx=(x-cx)/w,yy=(y-cy)/h;
    return std::exp(-xx*xx-yy*yy);
}
double altitude(double x,double y) {
    double z=263*hill(x,y,-2700,2320,1140,1010)+106*hill(x,y,-1600,3000,1120,1040)+
        192*hill(x,y,3100,-2100,1170,1020)+115*hill(x,y,2100,3500,1680,1050)+
        91*hill(x,y,-1260,-3300,1210,680)+40*hill(x,y,-3840,-2030,860,740);
    return 18+z*(1+.10*std::sin(x/160+y/300)+.06*std::cos(y/180-x/270)+.023*std::sin(x/70-y/90));
}

bool reserved(QPointF p) {
    const auto x=p.x(),y=p.y();
    return altitude(x,y)>76 ||
       (std::hypot((x+1810)/735,(y-1450)/607)<1.03) ||
       (std::hypot((x-2170)/715,(y+1535)/542)<1.03);
}

void makeCity(Layer& streets,Layer& blocks,Layer& buildings,Layer& bridges) {
    QRandomGenerator random(2621);
    streets.data.fields={{"名称",OFTString},{"道路等级",OFTString},{"限速",OFTInteger}};
    buildings.data.fields={{"地块编号",OFTInteger},{"楼层",OFTInteger},{"高度_m",OFTReal}};
    const QStringList bridgeNames{"西津大桥","云江一桥","青屿大桥","星港大桥","东江大桥"};
    for(auto i:{-9,-5,0,5,10}) {
        const auto& name=bridgeNames.at(bridges.data.features.size());
        auto geometry=line({node(i,-1),node(i,1)});
        feature(bridges,geometry,{name});
        feature(streets,geometry,{name,"桥梁",60});
    }
    const auto road=[&](QString name,bool arterial,const Path& nodes) {
        Path path;
        int section=0;
        auto finish=[&] {
            if(path.size()>1) {
                feature(streets,line(path),{section?name+QString::number(section+1)+"段":name,
                    arterial?"主干路":"次干路",arterial?50:30});
                ++section;
            }
            path.clear();
        };
        for(auto p:nodes) {
            if(reserved(p))finish();
            else path<<p;
        }
        finish();
    };
    for(int sign:{1,-1}) {
        for(int j=1;j<=18;++j) {
            Path row;
            for(int i=-16;i<=17;++i)row<<node(i,j*sign);
            QString name=sign>0?"江北":"江南";
            road(name+(j==1?"滨江路":QString("%1路").arg(j)),j%3==1,row);
        }
        for(int i=-16;i<=17;++i) {
            Path col;
            for(int j=1;j<=18;++j)col<<node(i,j*sign);
            QString name=sign>0?"北城":"南城";
            road(name+QString("%1街").arg(17+i),i%5==0||i==-9,col);
        }
        for(int j=1;j<18;++j)for(int i=-16;i<17;++i) {
            Parcel cell{node(i,j*sign),node(i+1,j*sign),node(i+1,(j+1)*sign),node(i,(j+1)*sign)};
            auto mid=cell.at(.5,.5);
            if(reserved(mid)||reserved(cell.at(.16,.16))||reserved(cell.at(.84,.84)))continue;
            auto geometry=polygon(cell.outline(.043,.052,.957,.948));
            if(!geometry->IsValid()||geometry->toPolygon()->get_Area()<19000)continue;
            int lottery=random.bounded(24);
            int k=lottery<13?0:lottery<16?1:lottery==16?2:lottery<20?3:lottery<22?4:5;
            if(std::abs(i)<=2 && j<=4 && k!=3) k=random.bounded(4)?1:4;
            int id=int(blocks.data.features.size()+1);
            feature(blocks,geometry,{QString("地块 %1").arg(id,4,10,QChar('0')),
                blocks.symbol.categories.at(k),k==0?random.bounded(190,1850):0,
                random.bounded(k==3?70:10,k==3?95:43)/100.});
            if(k==3)continue;
            int nx=k==0?3:2,ny=k==0?3:2;
            bool wide=random.bounded(2)!=0;
            for(int ix=0;ix<nx;++ix)for(int iy=0;iy<ny;++iy) {
                if(random.bounded(6)==0)continue;
                auto px=.092+.813*(ix+.5)/nx,py=.09+.82*(iy+.5)/ny;
                double halfW=(wide?.34:.18)/nx,halfH=(wide?.18:.33)/ny;
                if(k==5){halfW=.13;halfH=.135;}
                int levels=k==0?random.bounded(4,16):k==1?random.bounded(7,27):random.bounded(1,5);
                auto shape=cell.outline(px-halfW,py-halfH,px+halfW,py+halfH);
                feature(buildings,polygon(shape),{id,levels,levels*3.2});
            }
        }
    }
}

void makeTransit(Layer& routes,Layer& stops) {
    routes.symbol.scheme="category";routes.symbol.classifyField=0;
    routes.symbol.categories={"滨江线","新城线","公园线"};
    routes.symbol.palette={QColor("#e97932"),QColor("#008e83"),QColor("#8165b5")};
    stops.symbol.pointSize=4.45;
    stops.data.fields={{"名称",OFTString},{"线路",OFTString},{"日客流",OFTInteger},{"换乘",OFTString}};
    QRandomGenerator random(171);
    auto route=[&](int index,const QVector<QPoint>& joints,const QStringList& names) {
        auto name=routes.symbol.categories[index];
        Path path;
        if(joints.size()!=names.size())problem("练习站点名称数量不符。");
        for(int k=0;k<joints.size();++k) {
            auto at=joints[k];
            if(k) {
                const auto prev=joints[k-1];
                if(prev.y()==at.y()) {
                    for(int i=prev.x()+1;i<at.x();++i)path<<node(i,at.y());
                } else {
                    for(int j=prev.y()-1;j>at.y();--j)if(j)path<<node(at.x(),j);
                }
            }
            path<<node(at.x(),at.y());
            auto found=std::find_if(stops.data.features.begin(),stops.data.features.end(),[&](const Feature& f){
                return f.values[0].toString()==names[k];});
            if(found==stops.data.features.end())
                feature(stops,dot(path.last()),{names[k],name,random.bounded(260,3300),"否"});
            else {
                found->values[1]=found->values[1].toString()+" / "+name;
                found->values[2]=random.bounded(3500,6500);
                found->values[3]="是";
            }
        }
        feature(routes,line(path),{name});
    };
    route(0,{{-10,2},{-9,2},{-7,2},{-5,2},{-3,2},{-1,2},{0,2},{2,2},{4,2},{6,2},{8,2},{10,2},{11,2}},
        {"西津","西津桥北","水岸街","江湾公园","观江台","文华街","青屿广场","市图书馆",
         "星港西","星港东","金桂路","东江桥北","东客站"});
    route(1,{{-7,-3},{-5,-3},{-3,-3},{-2,-3},{0,-3},{2,-3},{4,-3},{5,-3},{7,-3},{9,-3},{11,-3}},
        {"新城西","云江南路","科技馆","青年路","南桥口","美术馆","榆林街","星港桥南","湿地北门","柳岸","江口码头"});
    route(2,{{-2,10},{-2,8},{-2,6},{-2,4},{0,4},{0,2},{0,1},{0,-1},{0,-3},{0,-5},{0,-7},{0,-9}},
        {"望山公园","镜湖东路","科创园","实验中学","广场北","青屿广场","青屿桥北","青屿桥南",
         "南桥口","体育中心","展览馆","南客站"});
}
enum Cover { Bare=0,City=1,Forest=2,Park=3,Roof=4,Street=5,Water=6,Bridge=7 };
constexpr int n=840;
QVector<quint8> coverGrid(const QVector<std::pair<const Layer*,int>>& order) {
    auto* driver=GetGDALDriverManager()->GetDriverByName("MEM");
    if(!driver) problem("示例需要 GDAL 内存驱动。");
    GDALDatasetUniquePtr ds(driver->Create("",n,n,1,GDT_Byte,nullptr));
    double gt[]={ox-4200.,10,0,oy+4200.,0,-10};
    if(!ds||ds->SetGeoTransform(gt)!=CE_None)problem("练习网格初始化失败。");
    int band=1;
    for(auto [layer,code]:order) {
        QVector<OGRGeometryH> geom;
        QVector<double> classes;
        for(const auto& f:layer->data.features) {
            geom<<OGRGeometry::ToHandle(f.geom.get());
            classes<<(code==City&&f.values.at(1).toString()=="公园"?int(Park):code);
        }
        if(GDALRasterizeGeometries(ds.get(),1,&band,int(geom.size()),geom.data(),nullptr,nullptr,
            classes.constData(),nullptr,nullptr,nullptr)!=CE_None)problem("无法创建练习网格。",true);
    }
    QVector<quint8> surface(n*n);
    if(ds->GetRasterBand(1)->RasterIO(GF_Read,0,0,n,n,surface.data(),n,n,GDT_Byte,0,0)!=CE_None)
        problem("练习网格读取失败。");
    return surface;
}

// Give the fictional water bodies continuous banks, instead of cutting
// sheer cliffs through hills. Distances are in ten-metre sample cells.
QVector<float> distanceToWater(const QVector<quint8>& cover){
    QVector<float> d(n*n);
    for(int i=0;i<d.size();++i)d[i]=(cover[i]==Water||cover[i]==Bridge)?0.f:10000.f;
    for(int dir:{1,-1}){
        for(int v=0;v<n;++v)for(int u=0;u<n;++u){
            int i=dir>0?v*n+u:n*n-1-(v*n+u);
            if(u)d[i]=std::min(d[i],d[i-dir]+1.f);
            if(v){
                d[i]=std::min(d[i],d[i-dir*n]+1.f);
                if(u)d[i]=std::min(d[i],d[i-dir*(n+1)]+1.414214f);
                if(u+1<n)d[i]=std::min(d[i],d[i-dir*(n-1)]+1.414214f);
            }
        }
    }
    return d;
}
// Smoothly interpolate a deterministic, irregular height field. A regular
// sinusoid creates a conspicuous washboard pattern under oblique lighting.
double terrainNoise(double x,double y){
    auto sample=[](int i,int j){
        quint32 h=quint32(i)*0x85ebca6bu+quint32(j)*0xc2b2ae35u+0x163a82fu;
        h=(h^(h>>16))*0x7feb352du;
        h=(h^(h>>15))*0x846ca68bu;
        return double((h^(h>>16))&65535u)/32767.5-1.;
    };
    int i=int(std::floor(x)),j=int(std::floor(y));
    auto smooth=[](double v){return v*v*(3-2*v);};
    double u=smooth(x-i),v=smooth(y-j);
    return (1-v)*((1-u)*sample(i,j)+u*sample(i+1,j))+v*((1-u)*sample(i,j+1)+u*sample(i+1,j+1));
}
void makeGrid(const QString& name,bool dem,const QVector<quint8>& cover) {
    if(QFileInfo::exists(name)) return;
    NewDataset stage(name);
    const char* opts[]={"COMPRESS=DEFLATE","TILED=YES",nullptr};
    auto* driver=GetGDALDriverManager()->GetDriverByName("GTiff");
    if (!driver) problem("示例需要 GeoTIFF 驱动。");
    GDALDatasetUniquePtr ds(driver->Create(stage.path().toUtf8(),n,n,dem?1:4,dem?GDT_Float32:GDT_UInt16,opts));
    if (!ds) problem("无法创建练习数据。",true);
    double gt[]={ox-4200.,10,0,oy+4200.,0,-10};
    auto sr=parseCrs("32650");
    if(ds->SetSpatialRef(&sr)!=CE_None || ds->SetGeoTransform(gt)!=CE_None) problem("无法定位练习数据。");
    QRandomGenerator random(1421);
    const auto distance=dem?distanceToWater(cover):QVector<float>{};
    std::array<QVector<float>,4> samples;
    for(int i=0;i<ds->GetRasterCount();++i) samples[i].resize(n*n);
    for(int r=0;r<n;++r) for(int c=0;c<n;++c) {
        double x=(c+.5)*10-4200,y=4200-(r+.5)*10;
        const double z=altitude(x,y);
        int area=cover[r*n+c];
        if(dem){
            double d=distance[r*n+c],slope=1.-std::exp(-d*d/1480.);
            const double t=std::clamp((z-18.)/180.,0.,1.);
            double ground=14+4*(1-std::exp(-d/7.))+(z-18)*slope;
            double detail=terrainNoise((.75*x-.62*y)/245,(.62*x+.75*y)/173)*11.
                         +terrainNoise((.87*x+.5*y)/116,(-.5*x+.87*y)/85)*5.
                         +terrainNoise((x-.42*y)/48,(.42*x+y)/57)*2.;
            samples[0][r*n+c]=float(ground+detail*(.13+.87*t)*slope);
            continue;
        }
        const double noise=random.generateDouble()-.5;
        const double local=.13*std::sin(x/47.)*std::sin(y/32.)+.06*std::cos((x-y)/127.);
        double veg=std::clamp((z-24)/61.+.33+local+noise*.35,0.,1.);
        if(area==Forest)veg=std::clamp(.85+local+noise*.27,0.,1.);
        if(area==Park)veg=std::clamp(.71+local+noise*.24,0.,1.);
        if(area==City)veg=std::clamp(.19+local+noise*.34,0.,1.);
        double illum=1+.07*noise+.017*(altitude(x+10,y-10)-altitude(x-10,y+10));
        double red=illum*(1830-veg*1400),green=illum*(1770-veg*930),blue=illum*(1580-veg*1120);
        double nir=illum*(2070+veg*3350);
        if(area==Water){red=245+noise*35;green=585+noise*52;blue=740+noise*60;nir=99+noise*35;}
        if(area==Roof){red=2540+noise*804;green=2470+noise*646;blue=2320+noise*580;nir=2440+noise*721;}
        if(area==Street||area==Bridge){red=1330+noise*137;green=1310+noise*152;blue=1280+noise*155;nir=1420+noise*160;}
        samples[0][r*n+c]=float(red);samples[1][r*n+c]=float(green);
        samples[2][r*n+c]=float(blue);samples[3][r*n+c]=float(nir);
    }
    const char* names[]={"Red","Green","Blue","NIR"};
    for(int i=0;i<ds->GetRasterCount();++i) {
        auto* band=ds->GetRasterBand(i+1);
        if(dem) band->SetUnitType("m");
        band->SetDescription(dem?"Elevation (m)":names[i]);
        if(band->RasterIO(GF_Write,0,0,n,n,samples[i].data(),n,n,GDT_Float32,0,0)!=CE_None)
            problem("写入练习数据失败。");
    }
    if (ds->Close()!=CE_None) problem("写入练习数据失败。");
    ds.reset();stage.commit();
}
}

Project sampleProject(const QString& directory) {
    if (!QDir().mkpath(directory)) problem("无法建立本地示例目录。");
    Project p;p.crs=asWkt(parseCrs("32650"));
    p.description="青屿湾 · 教学地图。所有要素与影像均为模拟数据，仅供练习。";
    p.view={ox-3100,oy-2600,6200,5200};
    auto blocks=layer("城市地块",wkbPolygon,"#e9e4d7",0.);
    blocks.data.fields={{"名称",OFTString},{"用地",OFTString},{"居民数",OFTInteger},{"绿地率",OFTReal}};
    blocks.symbol.scheme="category";
    blocks.symbol.classifyField=1;
    blocks.symbol.categories={"居住","商业","学校","公园","公共设施","工业"};
    for(const char* c:{"#f0ebdf","#f5e1c8","#ebe3e6","#b9dcb3","#dce6e9","#e4e3de"}) blocks.symbol.palette<<QColor(c);
    auto streets=layer("城市道路",wkbLineString,"#ffffff",1.6);
    auto buildings=layer("建筑轮廓",wkbPolygon,"#ac9987",0.,.32);
    auto parks=layer("滨水绿地",wkbPolygon,"#a6d4a1",0.);
    auto forest=layer("山地林场",wkbPolygon,"#acd29d",0.);
    forest.symbol.scheme="category";forest.symbol.classifyField=0;
    forest.symbol.categories={"望山林场","南山林场","鹿野公园","北岭林场"};
    forest.symbol.palette={QColor("#beddb4"),QColor("#b3d8ac"),QColor("#bcd9ad"),QColor("#afcfa5")};
    auto water=layer("水系与湖泊",wkbPolygon,"#74c0dc",.55);
    auto bridges=layer("跨河桥梁",wkbLineString,"#fffdfa",5.2);
    auto routes=layer("公交线路",wkbLineString,"#e27736",3.25);
    auto stops=layer("公交站点",wkbPoint,"#006967",1.75);
    auto labels=layer("片区地名",wkbPoint,"#45646b",1.);
    labels.symbol.pointSize=1.8;labels.symbol.labelField=0;
    makeCity(streets,blocks,buildings,bridges);
    makeTransit(routes,stops);
    Path riverPath,shore;
    for(int x=-5400;x<=5400;x+=25) {
        riverPath<<QPointF(x,north(x));
        shore<<QPointF(x,north(x)+86+12*std::cos(x/66.));
    }
    for(int x=5400;x>=-5400;x-=25) {
        riverPath<<QPointF(x,south(x));
        shore<<QPointF(x,south(x)-86+12*std::cos(x/72.));
    }
    auto riverShape=polygon(riverPath);
    auto green=polygon(shore);
    feature(parks,owned(green->Difference(riverShape.get())),{"云江绿廊"});
    feature(water,riverShape,{"云江"});
    auto lake=[&](QString name,double x,double y,double w,double h,int seed) {
        auto park=polygon(blob(x,y,w*1.28,h*1.35,seed));
        auto surface=polygon(blob(x,y,w,h,seed));
        feature(parks,owned(park->Difference(surface.get())),{name+"公园"});
        feature(water,surface,{name});
    };
    lake("镜湖",-1810,1450,461,356,5);
    lake("东湖",2170,-1535,504,296,3);
    lake("小东湖",2900,-1940,142,91,2);
    feature(forest,polygon(blob(-2730,2400,1400,1350,1)),{"望山林场"});
    feature(forest,polygon(blob(3390,-2180,1360,1250,7)),{"南山林场"});
    feature(forest,polygon(blob(-1200,-3580,1630,740,6)),{"鹿野公园"});
    feature(forest,polygon(blob(2510,3770,2180,1190,3)),{"北岭林场"});
    for(const auto& entry:QVector<QPair<QString,QPointF>>{
            {"望山公园",{-2810,2130}},{"镜湖",{-1900,1440}},{"科创园",{-1100,920}},{"青屿广场",{-71,545}},
            {"北城", {1080,1620}},{"星港码头",{1550,309}},{"东湖",{2070,-1510}},{"体育中心",{-293,-1710}},
            {"云江新城",{-1940,-2070}},{"水岸街",{-2020,60}},{"美术馆",{444,-1100}},{"南山",{2500,-2235}},
            {"云江",{260,-83}},{"江口",{2400,886}},{"金桂园",{2205,1738}},{"榆林公园",{939,-305}}})
        feature(labels,dot(entry.second),{entry.first});
    p.layers={labels,stops,routes,bridges,water,parks,streets,buildings,blocks};
    const auto ortho=QDir(directory).filePath("青屿湾_多光谱.tif");
    const auto dem=QDir(directory).filePath("青屿湾_高程_溪谷.tif");
    if(!QFileInfo::exists(ortho)||!QFileInfo::exists(dem)) {
        auto cover=coverGrid({{&forest,Forest},{&blocks,City},{&buildings,Roof},{&parks,Park},
                               {&streets,Street},{&water,Water},{&bridges,Bridge}});
        makeGrid(ortho,false,cover);
        makeGrid(dem,true,cover);
    }
    auto terrain=readRaster(dem);
    auto contoursLayer=layer("等高线 · 20 m",wkbLineString,"#669765",.8);
    contoursLayer.opacity=.48;
    contoursLayer.data=contours(terrain,1,20);
    contoursLayer.data.features.removeIf([](const Feature& f){return f.values.last().toDouble()<59.;});
    p.layers<<contoursLayer<<forest;
    for(int i=0;i<2;++i) {
        Layer l;l.raster=true;l.source=i?dem:ortho;l.name=i?"高程 DEM":"多光谱 RGB + 近红外";
        l.visible=false;l.image=i?terrain:readRaster(ortho);p.layers.append(l);
    }
    p.mapName="公交与街区";
    p.active=stops.id;
    newGroup(p,"交通与地名",{labels.id,stops.id,routes.id,bridges.id});
    newGroup(p,"城市底图",{water.id,parks.id,streets.id,buildings.id,blocks.id});
    newGroup(p,"地形与影像",{contoursLayer.id,forest.id,p.layers.at(11).id,p.layers.at(12).id});
    p.groups[1].folded=true;p.groups[2].folded=true;
    MapState hills;hills.mapName="地形概览";hills.crs=p.crs;hills.view=p.view;
    auto height=p.layers.constLast();
    height.groupId={};height.visible=true;height.rasterStyle.mode="relief";height.rasterStyle.ramp="alpine";
    height.rasterStyle.smooth=true;height.rasterStyle.exaggeration=3.5;
    height.rasterStyle.stretch="range";height.rasterStyle.gamma=1.65;
    hills.view=height.image.bounds;
    hills.layers={labels,water,contoursLayer,height};hills.active=height.id;
    newGroup(hills,"地名与水系",{labels.id,water.id});
    newGroup(hills,"高程与等高线",{contoursLayer.id,height.id});
    // Both sheets are editable examples. They reference the same synthetic
    // raster, while their visibility, layout and terrain angle stay independent.
    ReliefOptions camera;camera.vertical=4;
    p.relief=reliefJson(camera);p.relief["source"]=height.id.toString(QUuid::WithoutBraces);
    hills.relief=p.relief;hills.relief["texture"]="map";hills.relief["mix"]=.84;
    Layout urban;urban.title="青屿湾  ·  公交与街区";urban.subtitle="滨江线、新城线、公园线  /  公交站点与城市路网";
    urban.byline="MYGIS 练习地图    ·    虚构城市，数据仅供练习";urban.ratio=true;
    p.printLayout=layoutJson(urban);
    Layout land;setPreset(land,"compare");land.insetTerrain=true;land.ratio=true;
    land.fillFrame=true;land.title="青屿湾  ·  河谷与山地";
    land.subtitle="高程晕渲与等高线  /  同一高程模型的立体视角";
    land.byline="MYGIS 练习地图    ·    模拟高程，比例尺仅适用于左侧主图";
    land.annotation="地势沿河谷降低。右图放大了垂直起伏，示意山峰与河谷的位置关系。";
    land.legendTitle="主图图例";land.northStyle=1;land.insetTitle="青屿湾地形与水系";
    hills.printLayout=layoutJson(land);
    p.otherMaps<<hills;
    return p;
}
}
