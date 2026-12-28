#include "analysis/profile.h"
#include "analysis/raster_internal.h"
#include "core/geo.h"
#include <QCache>
#include <geodesic.h>

namespace mygis {
using namespace raster_detail;
namespace {
struct Track {
    struct Leg {QPointF start;double bearing,length;};
    geod_geodesic earth{};
    std::vector<Leg> legs;
    double length=0;
    QPointF end;
    Track(const Geometry& path,const QString& crs) {
        geod_init(&earth,6378137.,1./298.257223563);
        if(!present(path)||wkbFlatten(path->getGeometryType())!=wkbLineString)
            fail("请画一条剖面线或选择一条连续折线。多部件要素可先拆分。");
        if(crs.isEmpty())fail("请先指定剖面线的坐标系。");
        Transform convert(crs,"4326");
        const auto* line=path->toLineString();
        for(int i=0;i<line->getNumPoints();++i){
            progress();
            auto pos=convert(QPointF(line->getX(i),line->getY(i)));
            if(!(std::abs(pos.x())<=180&&std::abs(pos.y())<=90))fail("剖面线超出经纬度范围。");
            if(i>0){
                double d=0,az=0;
                geod_inverse(&earth,end.y(),end.x(),pos.y(),pos.x(),&d,&az,nullptr);
                if(d>1e-8) {legs.push_back({end,az,d});length+=d;}
            }
            end=pos;
        }
        if(legs.empty()||!std::isfinite(length))fail("剖面线太短，请选择两个不同的位置。");
    }
};

// Read only a small neighbourhood, reusing recently visited tiles. The centre
// of a missing cell remains a gap. Never fill a gap by interpolating across it.
class Sampler {
    static constexpr int edge=128;
    Band& band;
    Grid grid;
    int width,height;
    double scale,offset,factor;
    QCache<quint64,std::vector<double>> cache{16};
    double raw(int x,int y){
        const int tileX=x/edge,tileY=y/edge;
        quint64 key=(quint64(tileY)<<32)|quint64(tileX);
        auto* entry=cache.object(key);
        const int left=tileX*edge,top=tileY*edge,nx=std::min(edge,width-left);
        if(!entry) {
            auto data=values(band,{left,top,nx,std::min(edge,height-top)});
            entry=new std::vector<double>(std::move(data));
            cache.insert(key,entry);
        }
        return entry->at(size_t(y-top)*nx+x-left);
    }
public:
    Sampler(GDALDataset& src,const ProfileOptions& options):
        band(getBand(src,options.band)),grid(src),width(src.GetRasterXSize()),height(src.GetRasterYSize()),
        scale(band.GetScale()),offset(band.GetOffset()),
        factor(heightToMetres(QString::fromUtf8(band.GetUnitType()),options.heightUnit)){
        if(band.GetColorTable()||band.GetColorInterpretation()==GCI_AlphaBand)
            fail("请使用连续高程波段。");
        if(!grid.hasTransform||!src.GetSpatialRef())fail("剖面分析需要已定位的高程影像。");
        if(!std::isfinite(scale)||!std::isfinite(offset)||scale==0)fail("波段定标参数无效。");
    }
    double at(QPointF xy,bool smooth){
        double col=0,row=0;
        GDALApplyGeoTransform(grid.inverse,xy.x(),xy.y(),&col,&row);
        if(!(col>=0&&col<width&&row>=0&&row<height))return missing;
        double value=raw(int(col),int(row));
        if(!std::isfinite(value))return missing;
        if(smooth) {
            const double x=std::clamp(col-.5,0.,double(width-1)),y=std::clamp(row-.5,0.,double(height-1));
            double total=0,sum=0;
            for(int i=0;i<=1;++i)for(int j=0;j<=1;++j) {
                const int u=int(x)+i,v=int(y)+j;
                if(u>=width||v>=height)continue;
                const double w=(1-std::abs(u-x))*(1-std::abs(v-y));
                if(w<=1e-12)continue;
                const double z=raw(u,v);
                if(std::isfinite(z)){sum+=w*z;total+=w;}
            }
            if(total<=0)return missing;
            value=sum/total;
        }
        const double result=(value*scale+offset)*factor;
        if(!std::isfinite(result))fail("高程超出数值范围，请检查定标系数和单位。");
        return result;
    }
};

double estimateStep(const RasterInfo& image,const Track& track){
    auto center=image.bounds.center();
    Transform geo(image.crs,"4326");
    auto from=geo(center);
    const auto& gt=image.transform;
    double result=std::numeric_limits<double>::infinity();
    for(auto step:{QPointF(gt.value(1),gt.value(4)),QPointF(gt.value(2),gt.value(5))}){
        auto to=geo(center+step);double distance=0;
        geod_inverse(&track.earth,from.y(),from.x(),to.y(),to.x(),&distance,nullptr,nullptr);
        if(distance>1e-7)result=std::min(distance,result);
    }
    if(!std::isfinite(result))fail("无法估计像元大小，请手动输入采样间距。");
    return std::max(track.length/5000.,std::min(result,track.length/2));
}
} // namespace

Profile sampleProfile(const RasterInfo& image,const Geometry& path,const QString& pathCrs,const ProfileOptions& options){
    if(image.crs.isEmpty()||!image.georeferenced)fail("请先为高程数据指定坐标系和像元位置。");
    Track track(path,pathCrs);
    Profile out;
    out.crs=image.crs;
    out.length=track.length;
    out.interval=options.interval==0?estimateStep(image,track):options.interval;
    if(!(out.interval>0&&std::isfinite(out.interval)))fail("采样间距必须为正数。");
    if(track.length/out.interval>100000.)fail("沿线超过 100001 个样本。请增大采样间距或选择自动。");
    RasterInput file(image);
    Sampler sampler(*file,options);
    Transform toGrid("4326",image.crs);
    double base=0;
    size_t current=0;
    const int last=std::max(1,int(std::ceil(track.length/out.interval-1e-10)));
    out.points.reserve(last+1);
    for(int i=0;i<=last;++i) {
        if((i&63)==0)progress(double(i)/last,"沿椭球测地线提取高程");
        const double distance=i==last?track.length:i*out.interval;
        while(current+1<track.legs.size()&&distance>base+track.legs[current].length){
            base+=track.legs[current].length;++current;
        }
        auto& leg=track.legs[current];
        auto pos=track.end;
        if(i<last) {
            geod_direct(&track.earth,leg.start.y(),leg.start.x(),leg.bearing,distance-base,&pos.ry(),&pos.rx(),nullptr);
        }
        const auto xy=toGrid(pos);
        const double z=sampler.at(xy,options.bilinear);
        double grade=missing;
        if(std::isfinite(z)) {
            if(out.valid>0) {out.minimum=std::min(out.minimum,z);out.maximum=std::max(out.maximum,z);}
            else out.minimum=out.maximum=z;
            ++out.valid;
            if(!out.points.isEmpty()&&std::isfinite(out.points.back().height)){
                const auto& before=out.points.back();
                const double delta=z-before.height;
                out.ascent+=std::max(0.,delta);out.descent+=std::max(0.,-delta);
                grade=delta/(distance-before.distance)*100;
            }
        }
        out.points.append({pos,xy,distance,z,grade});
    }
    if(!out.valid)fail("剖面线上没有有效高程。请检查线与影像是否重叠，或减小采样间距。");
    return out;
}

VectorData profilePoints(const Profile& p) {
    VectorData result;
    result.crs=p.crs;
    result.geometryType=wkbPoint;
    result.fields={{"里程_m",OFTReal},{"高程_m",OFTReal},{"坡度_%",OFTReal},{"经度",OFTReal},{"纬度",OFTReal}};
    auto number=[](double x){return std::isfinite(x)?QVariant(x):QVariant{};};
    for(const auto& s:p.points) result.features.append({owned(new OGRPoint(s.location.x(),s.location.y())),
        {s.distance,number(s.height),number(s.grade),s.lonLat.x(),s.lonLat.y()},result.features.size()+1});
    return result;
}

QByteArray profileCsv(const Profile& p) {
    QByteArray out="\xEF\xBB\xBF里程_m,高程_m,坡度_百分比,经度_WGS84,纬度_WGS84\r\n";
    for(const auto& sample:p.points) {
        bool first=true;
        for(double v:{sample.distance,sample.height,sample.grade,sample.lonLat.x(),sample.lonLat.y()}) {
            if(!first)out+=',';
            if(std::isfinite(v))out+=QByteArray::number(v,'g',16);
            first=false;
        }
        out+="\r\n";
    }
    return out;
}
} // namespace mygis
