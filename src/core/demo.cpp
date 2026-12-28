#include "core/demo.h"
#include "core/geo.h"
#include "core/output.h"
#include "core/context.h"
#include "analysis/raster.h"
#include <gdal_priv.h>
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
QPointF pos(QPointF local) {return local+QPointF(ox,oy);}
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

QPointF street(double x,double y) {
    const double angle=(y<-600?-.12:.2);
    return {x+.19*y+80*std::sin(y/760.+.9)+65*std::sin(x/1300.),y+.10*x+130*std::sin(x/700.)+angle*200};
}
Path blob(double x,double y,double w,double h,int seed) {
    Path points;
    for(int i=0;i<72;++i) {
        auto a=2*pi*i/72.;
        auto r=1+.12*std::sin(seed+3*a)+.08*std::cos(seed+5*a)+.06*std::sin(seed+7*a);
        points<<QPointF(x+w*r*std::cos(a),y+h*r*std::sin(a));
    }
    return points;
}
double hill(double x,double y,double cx,double cy,double w,double h) {
    auto xx=(x-cx)/w,yy=(y-cy)/h;
    return std::exp(-xx*xx-yy*yy);
}
double altitude(double x,double y) {
    double z=18+278*hill(x,y,-2700,2300,1600,1300)+175*hill(x,y,3000,-1850,1350,1250)+
            125*hill(x,y,2100,3500,1800,1230)+68*hill(x,y,-1000,-3200,1600,900);
    return z*(1+.1*std::sin(x/160+y/300)+.08*std::cos(y/180-x/270)+.02*std::sin(x/70-y/90));
}

void makeGrid(const QString& name,bool dem) {
    if(QFileInfo::exists(name)) return;
    NewDataset stage(name);
    constexpr int n=840;
    const char* opts[]={"COMPRESS=DEFLATE","TILED=YES",nullptr};
    auto* driver=GetGDALDriverManager()->GetDriverByName("GTiff");
    if (!driver) problem("示例需要 GeoTIFF 驱动。");
    GDALDatasetUniquePtr ds(driver->Create(stage.path().toUtf8(),n,n,dem?1:4,dem?GDT_Float32:GDT_UInt16,opts));
    if (!ds) problem("无法创建练习数据。",true);
    double gt[]={ox-4200.,10,0,oy+4200.,0,-10};
    auto sr=parseCrs("32650");
    if(ds->SetSpatialRef(&sr)!=CE_None || ds->SetGeoTransform(gt)!=CE_None) problem("无法定位练习数据。");
    std::array<QVector<float>,4> samples;
    for(auto& buf:samples) buf.resize(n*n);
    for(int r=0;r<n;++r) for(int c=0;c<n;++c) {
        double x=(c+.5)*10-4200,y=4200-(r+.5)*10;
        const double z=altitude(x,y);
        if (dem) {samples[0][r*n+c]=float(z);continue;}
        const auto noise=14*std::sin(x/47.)*std::sin(y/32.)+32*std::cos((x-y)/127.);
        const bool water=y>=south(x)&&y<=north(x);
        const double veg=std::clamp((z-28)/94+.16*std::cos(x/400.)+.08*std::sin(y/160.),0.,1.);
        auto set=[&](int i,double v){samples[i][r*n+c]=float(v+noise);};
        set(0,water?230:1630-veg*1140);
        set(1,water?650:1760-veg*690);
        set(2,water?790:1420-veg*1040);
        set(3,water?96:2060+veg*3520);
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
    for(const char* c:{"#e7e4d8","#ecdbc4","#e0dce5","#b1d6ac","#d5dfe4","#dedbd5"}) blocks.symbol.palette<<QColor(c);
    auto streets=layer("城市道路",wkbLineString,"#ffffff",2.2);
    auto parks=layer("滨水绿地",wkbPolygon,"#add4a5",0.);
    auto water=layer("水系与湖泊",wkbPolygon,"#76bdde",.6);
    auto bridges=layer("跨河桥梁",wkbLineString,"#fffdf4",5.);
    auto routes=layer("公交线路",wkbLineString,"#e27736",3.);
    auto stops=layer("公交站点",wkbPoint,"#0b7972",1.6);
    auto labels=layer("片区地名",wkbPoint,"#45646b",1.);
    labels.symbol.pointSize=1.8;labels.symbol.labelField=0;
    routes.symbol.scheme="category";routes.symbol.classifyField=0;
    routes.symbol.categories={"海湾环线","滨江线","公园线"};
    routes.symbol.palette={QColor("#ec8242"),QColor("#0c9188"),QColor("#826bb2")};
    stops.symbol.pointSize=4.4;
    stops.data.fields={{"名称",OFTString},{"线路",OFTString},{"日客流",OFTInteger}};
    QRandomGenerator rand(2621);
    auto crosses=[&](double u,double v) {
        return (v>=south(u)-48 && v<=north(u)+48) ||
               (std::hypot((u+1780)/690,(v-1360)/590)<1.01) ||
               (std::hypot((u-2160)/620,(v+1420)/360)<1.);
    };
    auto blockCorner=[](int col,int row,int i,int j) {
        return street((col+i)*300+(i?-18:18),(row+j)*223+(j?-15:15));
    };
    for (int row=-18;row<18;++row) for(int col=-15;col<15;++col) {
        auto mid=street((col+.5)*300,(row+.5)*223);
        if (altitude(mid.x(),mid.y())>89 || crosses(mid.x(),mid.y())) continue;
        Path ring{blockCorner(col,row,0,0),blockCorner(col,row,1,0),blockCorner(col,row,1,1),blockCorner(col,row,0,1)};
        auto kind=rand.bounded(16);
        int j=kind<7?0:kind<10?1:kind==10?2:kind<13?3:kind==13?4:5;
        feature(blocks,polygon(ring),{QString("地块 %1").arg(blocks.data.features.size()+1),
            blocks.symbol.categories.at(j),j==3?0:rand.bounded(90,1700),std::round(100*(j==3?.8:rand.generateDouble()*.35))/100.});
    }
    for(int i=-12;i<=12;++i) {
        if(i%3!=0 && i%4!=0) continue;
        Path a,b;
        for(int k=-30;k<=30;++k) {
            a<<street(i*300,k*160);b<<street(k*168,i*223);
        }
        feature(streets,line(a),{QString("纵路 %1").arg(i+13)});
        feature(streets,line(b),{QString("横路 %1").arg(i+13)});
    }
    Path riverPath,shore;
    for(int x=-5400;x<=5400;x+=50) {riverPath<<QPointF(x,north(x));shore<<QPointF(x,north(x)+65);}
    for(int x=5400;x>=-5400;x-=50) {riverPath<<QPointF(x,south(x));shore<<QPointF(x,south(x)-72);}
    feature(parks,polygon(shore),{"云江绿廊"});
    feature(parks,polygon(blob(-1780,1360,780,660,5)),{"镜湖公园"});
    feature(parks,polygon(blob(2160,-1420,690,420,3)),{"东湖湿地"});
    feature(water,polygon(riverPath),{"云江"});
    feature(water,polygon(blob(-1780,1360,530,440,5)),{"镜湖"});
    feature(water,polygon(blob(2160,-1420,510,280,3)),{"东湖"});
    feature(water,polygon(blob(2910,-1840,200,124,4)),{"小东湖"});
    for(auto x:{-2450.,-1260.,-200.,1250.,2370.}) {
        feature(bridges,line({{x-50,south(x)-105},{x+50,north(x)+105}}),{QString("云江桥 %1").arg(bridges.data.features.size()+1)});
    }
    const QVector<Path> lines{
        {{-2820,-800},{-2510,-720},{-2050,-710},{-1460,-560},{-800,-405},{-280,-506},{-70,195},{480,319},{963,572},{1650,955},{2040,1160},{2420,1520},{2790,1570}},
        {{-1860,-1820},{-1480,-1550},{-1010,-1450},{-530,-1190},{-60,-1050},{456,-780},{998,-690},{1510,-450},{1970,-130},{2490,110},{2850,260}},
        {{-880,2020},{-790,1560},{-710,1100},{-370,735},{-70,195},{-280,-506},{-60,-1050},{320,-1480},{610,-1935},{1150,-2210}}
    };
    for(int i=0;i<lines.size();++i) {
        QString route=routes.symbol.categories[i];
        feature(routes,line(lines[i]),{route});
        int k=0;
        for(auto pt:lines[i]) feature(stops,dot(pt),{QString("%1 %2站").arg(route).arg(++k),route,rand.bounded(120,3600)});
    }
    for(const auto& entry:QVector<QPair<QString,QPointF>>{
            {"望山公园",{-2780,2040}},{"镜湖",{-1930,1400}},{"科创园",{-830,920}},{"青屿广场",{48,740}},
            {"北城", {1240,1740}},{"江口码头",{1730,420}},{"东湖",{1990,-1440}},{"体育中心",{0,-1710}},
            {"云江新城",{-1320,-1900}},{"水岸街",{-1700,220}},{"美术馆",{805,-1060}},{"南山",{2880,-2200}}})
        feature(labels,dot(entry.second),{entry.first});
    p.layers={labels,stops,routes,bridges,water,parks,streets,blocks};
    for(int i=0;i<2;++i) {
        const auto path=QDir(directory).filePath(i?"青屿湾_高程.tif":"青屿湾_多光谱.tif");
        makeGrid(path,i==1);
        Layer l;l.raster=true;l.source=path;l.name=i?"高程 DEM":"多光谱 RGB + 近红外";
        l.visible=false;l.image=readRaster(path);p.layers.append(l);
    }
    p.active=stops.id;
    return p;
}
}
