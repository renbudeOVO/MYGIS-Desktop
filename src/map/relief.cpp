#include <QJsonArray>
#include "map/relief.h"
#include "map/renderer.h"
#include "analysis/raster_internal.h"
#include "core/geo.h"
#include "core/output.h"
#include <QFileInfo>
#include <QPainter>
#include <QRadialGradient>
#include <QImageWriter>
#include <numbers>
#include <cmath>
#include <limits>

namespace mygis {
namespace {
constexpr double rad=std::numbers::pi/180.;
constexpr float gap=std::numeric_limits<float>::quiet_NaN();
constexpr double farAway=std::numeric_limits<double>::infinity();
QPointF location(const double* gt,double x,double y) {
    return {gt[0]+x*gt[1]+y*gt[2],gt[3]+x*gt[4]+y*gt[5]};
}
struct Box {
    double x1=farAway,y1=farAway,x2=-farAway,y2=-farAway;
    void add(QPointF p){
        x1=std::min(x1,p.x());x2=std::max(x2,p.x());y1=std::min(y1,p.y());y2=std::max(y2,p.y());
    }
    QRectF rect()const{return {x1,y1,x2-x1,y2-y1};}
};
Box transformed(const double* gt,QRectF box) {
    Box b;
    for(auto p:{box.topLeft(),box.topRight(),box.bottomLeft(),box.bottomRight()})
        b.add(location(gt,p.x(),p.y()));
    return b;
}
double step(double approximate) {
    if(approximate<=0)return 1;
    const auto base=std::pow(10.,std::floor(std::log10(approximate)));
    const auto r=approximate/base;
    return base*(r<1.5?1:r<3.5?2:r<7.5?5:10);
}
void limits(const ReliefOptions& o) {
    auto check=[](double v,double a,double b){return std::isfinite(v)&&v>=a&&v<=b;};
    if(!check(o.rotation,-360.,360.)||!check(o.elevation,5.,90.)||!check(o.vertical,.1,50.)||
       !check(o.zoom,.25,5.)||!check(o.light,0.,360.)||!check(o.altitude,1.,90.)||
       !check(o.textureMix,0.,1.)||!check(o.interval,0.,1e6)||
       !check(o.shift.x(),-3,3)||!check(o.shift.y(),-3,3))
        problem("地形显示参数超出范围。");
}
} // namespace

double reliefNorth(const ReliefOptions& o){
    return -std::atan2(std::sin(o.rotation*rad),std::cos(o.rotation*rad)*std::sin(o.elevation*rad))/rad;
}
QJsonObject reliefJson(const ReliefOptions& o){
    limits(o);
    return {{"band",o.band},{"unit",o.unit},{"ramp",o.ramp},{"rotation",o.rotation},
        {"elevation",o.elevation},{"vertical",o.vertical},{"zoom",o.zoom},
        {"shiftX",o.shift.x()},{"shiftY",o.shift.y()},{"light",o.light},{"altitude",o.altitude},
        {"mix",o.textureMix},{"contours",o.contours},{"interval",o.interval},
        {"base",o.base},{"night",o.night},{"reverse",o.reverse}};
}
ReliefOptions reliefOptions(const QJsonObject& j){
    ReliefOptions o;
    o.band=std::clamp(j["band"].toInt(1),1,65535);
    o.unit=j["unit"].toString(o.unit);o.ramp=j["ramp"].toString(o.ramp);
    o.rotation=j["rotation"].toDouble(o.rotation);o.elevation=j["elevation"].toDouble(o.elevation);
    o.vertical=j["vertical"].toDouble(o.vertical);o.zoom=j["zoom"].toDouble(1.);
    o.light=j["light"].toDouble(o.light);o.altitude=j["altitude"].toDouble(o.altitude);
    o.textureMix=j["mix"].toDouble(o.textureMix);
    o.shift={j["shiftX"].toDouble(),j["shiftY"].toDouble()};
    o.contours=j["contours"].toBool();o.interval=j["interval"].toDouble();
    o.base=j["base"].toBool(true);o.night=j["night"].toBool();o.reverse=j["reverse"].toBool();
    try{limits(o);}catch(const std::exception&){return {};}
    return o;
}
ReliefGrid readRelief(const RasterInfo& info,int bandId,const QString& unit,int edge,const QRectF& crop) {
    using namespace raster_detail;
    if(info.crs.isEmpty()||!info.georeferenced)problem("地形显示需要已定位并带坐标系的高程栅格。");
    if(edge<8||edge>1400)problem("地形网格分辨率超出范围。");
    RasterInput dataset(info);Grid affine(*dataset);
    auto& band=getBand(*dataset,bandId);
    if(band.GetColorInterpretation()==GCI_AlphaBand||GDALDataTypeIsComplex(band.GetRasterDataType()))
        problem("透明通道或复数波段无法用作高程。");
    auto factor=heightToMetres(info.units.value(bandId-1),unit);
    const auto scale=band.GetScale(),offset=band.GetOffset();
    if(!std::isfinite(scale)||!std::isfinite(offset)||scale==0)problem("高程波段定标参数无效。");
    QRect pixels(0,0,info.width,info.height);
    if(crop.isValid()){
        auto region=info.bounds.intersected(crop);
        if(region.isEmpty())problem("视野内没有所选高程数据。请试试「完整范围」。");
        auto rect=transformed(affine.inverse,region).rect().intersected(QRectF(pixels));
        pixels=pixels.intersected(rect.toAlignedRect());
    }
    if(pixels.width()<2||pixels.height()<2)problem("高程范围过小，至少需要两行两列有效采样。");
    const double ratio=std::min(1.,double(edge)/std::max(pixels.width(),pixels.height()));
    ReliefGrid out;
    out.width=std::max(2,qRound(ratio*pixels.width()));
    out.height=std::max(2,qRound(ratio*pixels.height()));
    out.sourceBounds=transformed(affine.gt,QRectF(pixels)).rect();
    out.assumedMetres=unit=="auto"&&info.units.value(bandId-1).trimmed().isEmpty();
    out.name=QFileInfo(info.path).completeBaseName();
    auto data=values(band,{pixels.x(),pixels.y(),pixels.width(),pixels.height()},out.width,out.height,true);
    // Convert the grid to a local azimuthal equidistant CRS centred on this
    // patch. Never treat degrees, US survey feet or Web Mercator units as metres.
    const auto origin=Transform(info.crs,"4326")(out.sourceBounds.center());
    OGRSpatialReference horizontal;
    if(horizontal.SetWellKnownGeogCS("WGS84")!=OGRERR_NONE||
       horizontal.SetAE(origin.y(),origin.x(),0.,0.)!=OGRERR_NONE)
        problem("无法构造局部米制坐标。");
    horizontal.SetAxisMappingStrategy(OAMS_TRADITIONAL_GIS_ORDER);
    auto source=parseCrs(info.crs);
    using CT=OGRCoordinateTransformation;
    std::unique_ptr<CT,decltype(&CT::DestroyCT)> tx(OGRCreateCoordinateTransformation(&source,&horizontal),CT::DestroyCT);
    if(!tx)problem("高程坐标无法转换至局部米制坐标。");
    out.vertices.resize(out.width*out.height);
    std::vector<double> x(out.width),y(out.width);std::vector<int> valid(out.width);
    Box bounds;
    out.low=farAway;out.high=-farAway;
    const double sx=double(pixels.width())/out.width,sy=double(pixels.height())/out.height;
    for(int j=0;j<out.height;++j){
        if(j%32==0)progress(double(j)/out.height,"读取高程与定标参数");
        for(int i=0;i<out.width;++i){
            auto p=location(affine.gt,pixels.x()+(i+.5)*sx,pixels.y()+(j+.5)*sy);
            x[i]=p.x();y[i]=p.y();
            auto& q=out.vertices[j*out.width+i];
            q.u=float((p.x()-out.sourceBounds.left())/out.sourceBounds.width());
            q.v=float((out.sourceBounds.bottom()-p.y())/out.sourceBounds.height());
        }
        if(!tx->Transform(out.width,x.data(),y.data(),nullptr,valid.data()))
            problem("该范围无法完整投影。可先裁剪到较小的区域。");
        for(int i=0;i<out.width;++i){
            const int k=j*out.width+i;
            auto& p=out.vertices[k];p.x=x[i];p.y=y[i];
            if(!valid[i]||!std::isfinite(p.x)||!std::isfinite(p.y))problem("高程位置无法定位。");
            bounds.add({p.x,p.y});
            p.z=(data[size_t(k)]*scale+offset)*factor;
            if(!std::isfinite(p.z))continue;
            if(std::abs(p.z)>1e8)problem("高程值超出可显示范围。请核对无数据值、比例和偏移。");
            ++out.valid;out.low=std::min(out.low,p.z);out.high=std::max(out.high,p.z);
        }
    }
    out.metricBounds=bounds.rect();
    if(out.valid<3)problem("所选高程波段缺少有效像元，请检查掩膜和无数据值。");
    if(!validRect(out.metricBounds)||std::max(out.metricBounds.width(),out.metricBounds.height())>2500000.)
        problem("请先缩小到区域尺度再观察山体。大范围数据可选择按当前视野显示。");
    return out;
}

void drapeRelief(ReliefGrid& grid,const Layer& source,const Layer* texture,const Project* map,int edge) {
    if(!texture&&!map){grid.texture={};return;}
    if(edge<64||edge>4096||!source.raster)problem("贴图参数有误。");
    auto area=grid.sourceBounds;
    const double scale=edge/std::max(area.width(),area.height());
    QSize size(std::max(2,qRound(area.width()*scale)),std::max(2,qRound(area.height()*scale)));
    QImage image;
    if(texture){
        if(!texture->raster)problem("请选取带坐标的影像作为贴图。");
        auto style=texture->rasterStyle;style.smooth=true;
        image=renderRaster(texture->image,style,source.crs(),area,size);
    }else {
        Project scene;scene.crs=source.crs();scene.view=area;
        for(const auto& l:map->layers)if(l.id!=source.id&&l.shown()&&l.opacity>0)scene.layers<<l;
        if(scene.layers.isEmpty())problem("请先在地图中显示一份位于高程范围内的其他数据。");
        auto frame=render(scene,{size,1.35,QColor(0,0,0,0),false,false});
        if(!frame.errors.isEmpty())problem(frame.errors.join("\n"));
        image=frame.image;
        // Frame::view is aspect fitted, so use the returned extent for UVs.
        for(auto& v:grid.vertices){
            v.u=float((area.left()+v.u*area.width()-frame.view.left())/frame.view.width());
            v.v=float((frame.view.bottom()-area.bottom()+v.v*area.height())/frame.view.height());
        }
    }
    grid.texture=image.convertToFormat(QImage::Format_ARGB32);
    bool visible=false;
    for(int y=0;y<grid.texture.height()&&!visible;++y){
        const auto* row=reinterpret_cast<const QRgb*>(grid.texture.constScanLine(y));
        for(int x=0;x<grid.texture.width();++x)if(qAlpha(row[x])>0){visible=true;break;}
    }
    if(!visible)problem("高程范围中没有可用贴图像元。请检查坐标系与覆盖范围。");
}

namespace {
struct Vertex {
    double x=0,y=0,depth=0,z=gap;
    float u=0,v=0,light=1;
    bool ok()const{return std::isfinite(z);}
};
struct PaintBuffer {
    QRgb* pixels;
    float *depth,*height;
    const QRgb* texture;
    const QRgb* ramp;
    int width,heightPixels,tw,th;
    double z0,range,tint,contour;
    QRgb sample(double x,double y) const {
        x=std::clamp(x*tw-.5,0.,tw-1.);y=std::clamp(y*th-.5,0.,th-1.);
        const int ix=int(x),iy=int(y);
        const int x2=std::min(tw-1,ix+1),y2=std::min(th-1,iy+1);
        const auto a=texture[iy*tw+ix],b=texture[iy*tw+x2],c=texture[y2*tw+ix],d=texture[y2*tw+x2];
        x-=ix;y-=iy;
        auto mix=[&](int s) {
            auto channel=[s](QRgb color){return (color>>s)&255u;};
            return int((channel(a)*(1-x)+channel(b)*x)*(1-y)+(channel(c)*(1-x)+channel(d)*x)*y+.5);
        };
        return qRgba(mix(16),mix(8),mix(0),mix(24));
    }
    void triangle(const Vertex& a,const Vertex& b,const Vertex& c,bool side=false) const {
        const double x1=b.x-a.x,x2=c.x-a.x,y1=b.y-a.y,y2=c.y-a.y;
        const double determinant=x1*y2-x2*y1;
        if(std::abs(determinant)<1.e-7)return;
        const int left=std::max(0,int(std::floor(std::min({a.x,b.x,c.x}))));
        const int right=std::min(width-1,int(std::ceil(std::max({a.x,b.x,c.x}))));
        const int top=std::max(0,int(std::floor(std::min({a.y,b.y,c.y}))));
        const int bottom=std::min(heightPixels-1,int(std::ceil(std::max({a.y,b.y,c.y}))));
        if(left>right||top>bottom)return;
        const double zx=((b.z-a.z)*y2-(c.z-a.z)*y1)/determinant;
        const double zy=((c.z-a.z)*x1-(b.z-a.z)*x2)/determinant;
        const double lineWidth=contour>0?std::min(contour*.18,.65*std::hypot(zx,zy)):0;
        for(int y=top;y<=bottom;++y)for(int x=left;x<=right;++x){
            double sx=x+.5-a.x,sy=y+.5-a.y;
            double v=(sx*y2-sy*x2)/determinant,w=(sy*x1-sx*y1)/determinant,u=1-v-w;
            if(std::min({u,v,w})<-.000001)continue;
            const int i=y*width+x;
            const float d=float(u*a.depth+v*b.depth+w*c.depth);
            if(d>=depth[i])continue;
            depth[i]=d;
            const double z=u*a.z+v*b.z+w*c.z;
            height[i]=side?gap:float(z);
            const double rel=std::clamp((z-z0)/range,0.,1.);
            const QRgb hue=ramp[std::clamp(int(rel*255+.5),0,255)];
            double red=qRed(hue),green=qGreen(hue),blue=qBlue(hue);
            double value=u*a.light+v*b.light+w*c.light;
            if(side){
                double stripe=.055*std::sin(96*rel)+.036*std::sin(153*rel);
                red=112+32*rel;green=110+31*rel;blue=95+26*rel;
                value*=.9+stripe;
            }else{
                if(texture) {
                    const auto rgb=sample(u*a.u+v*b.u+w*c.u,u*a.v+v*b.v+w*c.v);
                    const double amount=tint*qAlpha(rgb)/255.;
                    red+=(qRed(rgb)-red)*amount;green+=(qGreen(rgb)-green)*amount;blue+=(qBlue(rgb)-blue)*amount;
                }
                if(lineWidth>0&&std::abs(std::remainder(z,contour))<lineWidth)value*=.67;
            }
            auto channel=[&](double n){return std::clamp(int(n*value+.5),0,255);};
            pixels[i]=qRgb(channel(red),channel(green),channel(blue));
        }
    }
};
}

std::optional<double> ReliefFrame::at(QPoint xy)const {
    if(!image.valid(xy))return {};
    int k=xy.y()*image.width()+xy.x();
    if(k>=height.size()||!std::isfinite(height.at(k)))return {};
    return height.at(k);
}
ReliefFrame renderRelief(const ReliefGrid& grid,const ReliefOptions& o,QSize size,bool moving) {
    limits(o);
    if(size.width()<64||size.height()<64||size.width()>6200||size.height()>6200||
       qint64(size.width())*size.height()>18000000)problem("请调整地形图大小。");
    const int w=grid.width,h=grid.height;
    if(w<2||h<2||grid.vertices.size()!=qint64(w)*h||grid.valid<3)problem("地形数据为空。");
    const double a=o.rotation*rad,tilt=o.elevation*rad;
    const double ca=std::cos(a),sa=std::sin(a),ct=std::cos(tilt),st=std::sin(tilt);
    const double east=std::cos(o.altitude*rad)*std::sin(o.light*rad);
    const double north=std::cos(o.altitude*rad)*std::cos(o.light*rad);
    const double up=std::sin(o.altitude*rad);
    const double span=std::max(grid.metricBounds.width(),grid.metricBounds.height());
    const double range=std::max(1.e-9,grid.high-grid.low);
    const double floor=grid.low-.038*span/o.vertical;
    const int stride=moving?std::max(1,std::max(w,h)/118):1;
    const int cols=(w-2)/stride+2,rows=(h-2)/stride+2;
    QVector<Vertex> points(cols*rows);
    const auto* data=grid.vertices.constData();
    auto point=[&](int x,int y)->const ReliefPoint&{
        return data[std::clamp(y,0,h-1)*w+std::clamp(x,0,w-1)];
    };
    auto project=[&](const ReliefPoint& v,double z){
        Vertex out;
        const auto reach=sa*v.x+ca*v.y;
        const auto height=(z-grid.low)*o.vertical;
        out.x=ca*v.x-sa*v.y;out.y=-st*reach-ct*height;out.depth=ct*reach-st*height;
        out.z=z;out.u=v.u;out.v=v.v;
        return out;
    };
    Box bounds;
    for(int j=0;j<rows;++j){
        if(j%24==0)progress();
        for(int i=0;i<cols;++i){
            int x=std::min(i*stride,w-1),y=std::min(j*stride,h-1);
            const auto& v=point(x,y);
            if(!std::isfinite(v.z))continue;
            auto& out=points[j*cols+i];
            out=project(v,v.z);
            bounds.add({out.x,out.y});
            if(o.base)bounds.add({out.x,project(v,floor).y});
            const auto neighbor=[&](int dx,int dy)->const ReliefPoint&{
                const auto& n=point(x+dx*stride,y+dy*stride);
                return std::isfinite(n.z)?n:v;
            };
            const auto &l=neighbor(-1,0),&r=neighbor(1,0),&t=neighbor(0,-1),&b=neighbor(0,1);
            double x1=r.x-l.x,y1=r.y-l.y,z1=(r.z-l.z)*o.vertical;
            double x2=t.x-b.x,y2=t.y-b.y,z2=(t.z-b.z)*o.vertical;
            double nx=y1*z2-z1*y2,ny=z1*x2-x1*z2,nz=x1*y2-y1*x2;
            if(nz<0){nx=-nx;ny=-ny;nz=-nz;}
            double length=std::sqrt(nx*nx+ny*ny+nz*nz);
            double diffuse=length>0?(nx*east+ny*north+nz*up)/length:up;
            double concavity=0;
            if(!moving)for(int delta:{2,6,15}) {
                for(const auto* n:{&neighbor(-delta,0),&neighbor(delta,0),&neighbor(0,-delta),&neighbor(0,delta)}){
                    double dz=(n->z-v.z)*o.vertical;
                    if(dz>0)concavity+=std::min(1.,dz/(std::hypot(n->x-v.x,n->y-v.y)+1.e-8));
                }
            }
            out.light=float((.49+.68*std::max(0.,diffuse)+.09*std::min(0.,diffuse))*(1.-concavity*.026));
        }
    }
    const auto rect=bounds.rect();
    if(!rect.isValid())problem("有效高程值不足以构成地形表面。");
    const double scale=.88*o.zoom*std::min(size.width()/rect.width(),size.height()/rect.height());
    const QPointF center(size.width()*(.5+o.shift.x()),size.height()*(.48+o.shift.y()));
    auto screen=[&](Vertex v){
        v.x=center.x()+(v.x-rect.center().x())*scale;
        v.y=center.y()+(v.y-rect.center().y())*scale;
        return v;
    };
    for(auto& v:points)if(v.ok())v=screen(v);
    ReliefFrame result;result.image=QImage(size,QImage::Format_RGB32);
    if(result.image.isNull())problem("没有足够的内存绘制地形。");
    {
        QPainter p(&result.image);
        QLinearGradient bg(0,0,size.width()*.1,size.height());
        bg.setColorAt(0,QColor(o.night?"#1c353f":"#f4f8f7"));
        bg.setColorAt(1,QColor(o.night?"#0e2029":"#e0e9e9"));
        p.fillRect(result.image.rect(),bg);
        if(o.base){
            p.save();p.translate(center.x(),center.y()+rect.height()*scale*.27);
            p.scale(1.,.28+.32*st);auto width=rect.width()*scale*.52;
            QRadialGradient shadow({0.,0.},width);
            shadow.setColorAt(0,QColor(15,35,38,105));shadow.setColorAt(.5,QColor(24,44,46,70));
            shadow.setColorAt(1,QColor(37,50,50,0));p.setBrush(shadow);p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(0,0),width,width);
            p.restore();
        }
    }
    result.height.fill(gap,size.width()*size.height());
    QVector<float> depth(result.height.size(),std::numeric_limits<float>::infinity());
    const auto palette=colorTable(o.ramp,o.reverse);
    result.contourStep=o.contours?(o.interval>0?o.interval:step(range/16)):0;
    PaintBuffer paint{reinterpret_cast<QRgb*>(result.image.bits()),depth.data(),result.height.data(),
        reinterpret_cast<const QRgb*>(grid.texture.constBits()),palette.constData(),size.width(),size.height(),
        grid.texture.width(),grid.texture.height(),grid.low,range,o.textureMix,result.contourStep};
    auto triangle=[&](const Vertex& p,const Vertex& q,const Vertex& r){
        if(!p.ok()||!q.ok()||!r.ok())return;
        paint.triangle(p,q,r);++result.triangles;
    };
    const auto* vertices=points.constData();
    for(int y=0;y<rows-1;++y) {
        if(y%12==0)progress();
        for(int x=0;x<cols-1;++x){
            const auto* cell=vertices+y*cols+x;
            const auto &nw=cell[0],&ne=cell[1],&sw=cell[cols],&se=cell[cols+1];
            if(nw.ok()&&se.ok()&&(!ne.ok()||!sw.ok()||std::abs(nw.z-se.z)<std::abs(ne.z-sw.z))){
                triangle(nw,se,ne);triangle(nw,sw,se);
            }else{
                triangle(ne,sw,nw);triangle(ne,se,sw);
            }
        }
    }
    if(result.triangles==0)problem("没有连续的有效高程面，请换一个波段或检查空值。");
    if(o.base) {
        auto skirt=[&](int x,int y,int dx,int dy,float light){
            auto p=vertices[y*cols+x],q=vertices[(y+dy)*cols+x+dx];
            if(!p.ok()||!q.ok())return;
            auto lower=[&](Vertex v){
                const double delta=o.vertical*(v.z-floor);
                v.z=floor;v.y+=delta*ct*scale;v.depth+=delta*st;
                v.light=light*.68f;return v;
            };
            p.light=q.light=light;
            auto b1=lower(p),b2=lower(q);
            paint.triangle(p,q,b2,true);paint.triangle(b2,b1,p,true);
        };
        for(int x=0;x<cols-1;++x){skirt(x,0,1,0,.94f);skirt(x,rows-1,1,0,.87f);}
        for(int y=0;y<rows-1;++y){skirt(0,y,0,1,1.05f);skirt(cols-1,y,0,1,.7f);}
    }
    return result;
}

double recommendedHeight(const ReliefGrid& mesh){
    const auto r=(mesh.high-mesh.low)/std::max(mesh.metricBounds.width(),mesh.metricBounds.height());
    return r>.24?1.:r>.115?1.4:r>.065?2.:r>.02?4.:r>.005?7.:10.;
}
TerrainPlate terrainPlate(const MapState& map,QSize requested){
    const auto& state=map.relief;
    auto lookup=[&](const QString& id)->const Layer*{
        for(const auto& l:map.layers)if(l.raster&&l.id==QUuid(id))return &l;
        return nullptr;
    };
    if(requested.isEmpty())problem("请调整立体插图的大小。");
    const auto* source=lookup(state["source"].toString());
    if(!source)problem("立体视角的高程图层不存在。请打开「"+map.mapName+"」的立体地形，选择高程并保存视角。");
    const auto texture=state["texture"].toString();
    const auto* overlay=lookup(texture);
    if(!texture.isEmpty()&&texture!="map"&&!overlay)
        problem("地形贴图的来源已经移除。请在「立体地形」里重新选择贴图并保存视角。");
    auto camera=reliefOptions(state);
    QRectF crop;
    if(state["crop"].toBool()){
        auto saved=state["cropRect"].toArray();
        if(saved.size()==4){
            crop=QRectF(saved.at(0).toDouble(),saved.at(1).toDouble(),saved.at(2).toDouble(),saved.at(3).toDouble());
            auto reference=state["cropCrs"].toString();
            if(!reference.isEmpty()&&reference!=source->crs())crop=Transform(reference,source->crs())(crop);
        }else if(map.view.isValid())crop=Transform(map.crs,source->crs())(map.view);
        if(!crop.isValid()||!std::isfinite(crop.x()+crop.y()+crop.width()+crop.height()))
            problem("保存的地形范围已失效，请重新保存视角。");
    }
    auto grid=readRelief(source->image,camera.band,camera.unit,600,crop);
    TerrainPlate out;
    if(!texture.isEmpty()){
        Project scene;static_cast<MapState&>(scene)=map;
        drapeRelief(grid,*source,overlay,texture=="map"?&scene:nullptr,1620);
        out.texture=overlay?overlay->name:QStringLiteral("地图贴图");
    }
    if(state["automaticHeight"].toBool())camera.vertical=recommendedHeight(grid);
    auto size=requested;
    if(size.width()>3840||size.height()>3840)size.scale(3840,3840,Qt::KeepAspectRatio);
    if(size.width()<96||size.height()<96)size.scale(96,96,Qt::KeepAspectRatioByExpanding);
    const auto frame=renderRelief(grid,camera,size);
    out.image=frame.image;out.camera=camera;out.extent=grid.sourceBounds;out.crs=source->crs();
    out.low=grid.low;out.high=grid.high;out.source=source->name;out.step=frame.contourStep;
    out.assumedMetres=grid.assumedMetres;
    return out;
}
void saveRelief(const QString& output,const ReliefGrid& grid,const ReliefOptions& o,QSize size) {
    if(QFileInfo(output).suffix().compare("png",Qt::CaseInsensitive)!=0)problem("立体地形快照请使用 PNG 格式。");
    if(size.width()<640||size.height()<420)problem("导出尺寸过小。");
    NewDataset target(output);
    auto result=renderRelief(grid,o,size);
    {
        QPainter p(&result.image);p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::TextAntialiasing);
        const double s=std::min(size.width()/1024.,size.height()/620.);
        p.scale(s,s);
        const double w=size.width()/s,h=size.height()/s;
        auto ink=QColor(o.night?"#e4f1f2":"#203c42");
        p.setPen(ink);QFont font("Microsoft YaHei UI");font.setPixelSize(23);font.setBold(true);p.setFont(font);
        p.drawText(QPointF(28,39),p.fontMetrics().elidedText(grid.name,Qt::ElideRight,int(w)-150));
        p.save();p.translate(w-48,50);p.rotate(reliefNorth(o));
        p.setBrush(ink);p.drawPolygon(QPolygonF{{0,-14},{9,13},{0,8},{-9,13}});
        p.translate(0,-24);p.rotate(-reliefNorth(o));
        font.setPixelSize(13);p.setFont(font);p.drawText(QRect(-16,-10,32,20),Qt::AlignCenter,"N");p.restore();
        font.setPixelSize(13);font.setBold(false);p.setFont(font);
        auto label=QString("MYGIS   /   立体示意图   ·   垂直夸张 %1×   ·   仰角 %2°   ·   不能用于量测").arg(o.vertical).arg(o.elevation);
        p.drawText(QPointF(28,h-23),label);
        const auto span=QString("采样高程    %1 – %2 m").arg(grid.low,0,'f',1).arg(grid.high,0,'f',1);
        p.drawText(QRectF(w-355,h-41,327,27),Qt::AlignRight|Qt::AlignVCenter,span);
    }
    {
        QImageWriter writer(target.path(),"png");
        if(!writer.write(result.image))problem("地形快照保存失败。\n"+writer.errorString());
    }
    target.commit();
}
} // namespace mygis
