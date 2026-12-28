#include "analysis/surface.h"
#include "analysis/raster_internal.h"
#include "analysis/vector.h"
#include "core/geo.h"
#include "core/output.h"
#include "core/spatial_index.h"
#include <QFileInfo>
#include <QJsonDocument>
#include <QStorageInfo>
#include <map>
#include <numbers>

namespace mygis {
using namespace raster_detail;
namespace {
bool webMercator(const OGRSpatialReference& sr) {
    auto code=sr.GetAuthorityCode(nullptr);
    auto web=parseCrs("3857");
    return (code&&QByteArray(code)=="3857")||sr.IsSame(&web);
}
struct Site { double x,y,value; int measurements; };
struct Observations {
    std::vector<Site> sites;
    std::vector<OGREnvelope> boxes;
    double total=0;
    qint64 count=0,skipped=0;
};
Observations gather(const VectorData& input,const SurfaceGrid& grid,const SurfaceOptions& options) {
    Observations out;
    if(options.field< -1 || options.field>=input.fields.size() || (options.field<0&&!options.density))
        fail("请选择包含样本值的数值字段。");
    auto projection=Transform(input.crs,grid.crs);
    // Round sub-micrometre conversion noise before merging coincident sites.
    // Sorting by coordinates also gives a deterministic policy for distance ties.
    std::map<std::pair<double,double>,std::pair<double,int>> combined;
    for(const auto& feature:input.features) {
        progress();
        if(!present(feature.geom)){++out.skipped;continue;}
        double value=1;
        if(options.field>=0){
            auto attr=feature.values.value(options.field);
            if(attr.isNull()){++out.skipped;continue;}
            bool ok=false;
            value=attr.toDouble(&ok);
            if(!ok||!std::isfinite(value))fail("样本字段包含非数值。请先检查属性表。");
            if(options.density&&value<0)fail("核密度的权重不能为负，请检查所选字段。");
        }
        auto add=[&](const OGRPoint& geo){
            if(geo.IsEmpty())return;
            auto xy=projection(QPointF(geo.getX(),geo.getY()))*grid.unit;
            if(!(std::abs(xy.x())<1e11&&std::abs(xy.y())<1e11))fail("坐标数值异常，请检查点图层的源坐标系。");
            auto key=std::make_pair(std::round(xy.x()*1e6)/1e6,std::round(xy.y()*1e6)/1e6);
            auto& [sum,n]=combined[key];
            sum+=value;++n;
            out.total+=value;++out.count;
            if(!std::isfinite(sum)||!std::isfinite(out.total))fail("样本累计值超出计算范围。");
        };
        switch(wkbFlatten(feature.geom->getGeometryType())) {
        case wkbPoint:add(*feature.geom->toPoint());break;
        case wkbMultiPoint:for(auto* p:*feature.geom->toMultiPoint())add(*p);break;
        default:fail("请选择点或多点图层。线面数据可先提取中心点。");
        }
    }
    if(combined.empty())fail("没有可用的样本。请检查空值和已选要素。");
    if(!options.density&&int(combined.size())<options.minimum)
        fail("有效的独立位置少于最少邻点数。同一位置的多个观测会先取均值。");
    for(const auto& [point,sample]:combined) {
        const auto [x,y]=point;
        const auto [sum,n]=sample;
        out.sites.push_back({x,y,options.density?sum:sum/n,n});
        OGREnvelope box;
        box.Merge(x,y);
        out.boxes.push_back(box);
    }
    return out;
}

void interpolate(const Observations& points,const SpatialIndex& index,const SurfaceOptions& options,
                 std::vector<double>& output,const Tile& t,double startX,double startY,double dx,double dy) {
    std::vector<SpatialIndex::Neighbor> neighbors;
    neighbors.reserve(options.maximum);
    for(int y=0;y<t.h;++y){
        progress();
        for(int x=0;x<t.w;++x){
            index.pointNeighbors(startX+dx*x,startY-dy*y,options.radius+1e-6,options.maximum,neighbors);
            if(neighbors.empty())continue;
            auto& sample=output[size_t(y)*t.w+x];
            const double nearest=neighbors.front().first;
            if(nearest<=1e-12){sample=points.sites[neighbors.front().second].value;continue;}
            if(int(neighbors.size())<options.minimum)continue;
            // Normalize by minimum distance so all weights are in (0,1].
            double sum=0,total=0;
            for(const auto& [squared,i]:neighbors){
                const double weight=options.power==2?nearest/squared:std::pow(nearest/squared,.5*options.power);
                sum+=weight*points.sites[i].value;
                total+=weight;
            }
            sample=sum/total;
            if(!std::isfinite(sample))fail("插值溢出，请先缩放样本值。");
        }
    }
}

void kernel(const Observations& points,const SpatialIndex& index,double radius,std::vector<double>& pixels,
            const Tile& t,double startX,double startY,double dx,double dy) {
    const double radius2=radius*radius;
    const double scale=3e6/(std::numbers::pi*radius2);
    OGREnvelope area;
    area.Merge(startX-radius,startY+radius);
    area.Merge(startX+dx*(t.w-1)+radius,startY-dy*(t.h-1)-radius);
    for(auto i:index.query(area)) {
        progress();
        auto p=points.sites[i];
        const int x0=int(std::clamp(std::floor((p.x-radius-startX)/dx),0.,double(t.w)));
        const int x1=int(std::clamp(std::ceil((p.x+radius-startX)/dx)+1,0.,double(t.w)));
        const int y0=int(std::clamp(std::floor((startY-p.y-radius)/dy),0.,double(t.h)));
        const int y1=int(std::clamp(std::ceil((startY-p.y+radius)/dy)+1,0.,double(t.h)));
        for(int row=y0;row<y1;++row) {
            const double ry=startY-dy*row-p.y;
            for(int col=x0;col<x1;++col) {
                const double rx=startX+dx*col-p.x;
                const double f=1-(rx*rx+ry*ry)/radius2;
                if(f>0)pixels[size_t(row)*t.w+col]+=p.value*scale*f*f;
            }
        }
    }
}
} // namespace

SurfaceGrid planSurface(const VectorData& data,const SurfaceOptions& options){
    if(data.crs.isEmpty()||data.features.isEmpty())fail("请使用带有坐标系的非空点图层。");
    if(!(options.radius>0&&std::isfinite(options.radius)))fail("搜索半径必须为正数。");
    if(!options.density&&(!(options.power>0&&options.power<=12)||options.minimum<1||
       options.maximum<options.minimum||options.maximum>512))fail("邻点数应在 1 至 512 之间，最少不能超过最多。幂指数应大于 0 且不超过 12。");
    SurfaceGrid grid;
    if(options.reference){
        const auto& info=*options.reference;
        if(!info.georeferenced||info.crs.isEmpty()||info.transform.size()!=6||info.transform[2]!=0||info.transform[4]!=0||
           info.transform[1]<=0||info.transform[5]>=0)
            fail("参考影像应具有坐标系且正北朝上。");
        auto sr=parseCrs(info.crs);
        if(!sr.IsProjected()||webMercator(sr))fail("请选用当地投影坐标的参考栅格，或使用自动网格。经纬度和网络墨卡托不适合直接计算地面距离。");
        grid.crs=info.crs;
        grid.unit=sr.GetLinearUnits();
        grid.width=info.width;grid.height=info.height;
        grid.extent=info.bounds;
        grid.dx=info.transform[1];grid.dy=-info.transform[5];
        grid.originX=info.transform[0];grid.originY=info.transform[3];
    }else{
        if(!(options.cell>0&&std::isfinite(options.cell)))fail("像元大小必须为正数。");
        auto sr=metricCrs(data);
        grid.crs=asWkt(sr);
        grid.unit=sr.GetLinearUnits();
        if(!(grid.unit>0&&std::isfinite(grid.unit)))fail("源投影没有有效的长度单位。");
        double pixel=options.cell/grid.unit;
        double pad=options.radius/grid.unit;
        auto extent=Transform(data.crs,grid.crs)(extentOf(data));
        double left=std::floor((extent.left()-pad)/pixel)*pixel;
        double top=std::ceil((extent.bottom()+pad)/pixel)*pixel;
        double width=std::ceil((extent.right()+pad-left)/pixel);
        double height=std::ceil((top-extent.top()+pad)/pixel);
        if(!(width>=1&&width<INT_MAX&&height>=1&&height<INT_MAX))fail("计算范围异常，请增大像元大小并核对坐标系。");
        grid.width=int(width);grid.height=int(height);
        grid.dx=grid.dy=pixel;
        grid.originX=left;grid.originY=top;
        grid.extent={left,top-height*pixel,width*pixel,height*pixel};
    }
    if(!(grid.unit>0&&std::isfinite(grid.unit))||!validRect(grid.extent)||grid.width<=0||grid.height<=0)
        fail("计算网格无效。");
    if(options.density&&options.radius+1e-9<3*std::max(grid.dx,grid.dy)*grid.unit)
        fail("核密度半径至少应为像元边长的 3 倍，避免采样过粗。请增大半径或减小像元。");
    if(grid.pixels()>(qint64(1)<<31))fail("计算网格超过 21 亿像元。请减小范围或增大像元大小。");
    return grid;
}


void buildSurface(const VectorData& data,const SurfaceOptions& options,const QString& target){
    if(!QStringList{"tif","tiff"}.contains(QFileInfo(target).suffix().toLower()))fail("请将分析结果保存为 .tif 文件。");
    const auto grid=planSurface(data,options);
    const QStorageInfo disk(QFileInfo(target).absolutePath());
    if(disk.isValid()&&disk.bytesAvailable()<grid.pixels()*4)fail("目标磁盘空间不足，请增大像元或更换位置。");
    NewDataset stage(target);
    progress(0,"投影采样点并合并同一位置的观测");
    const auto points=gather(data,grid,options);
    SpatialIndex index(points.boxes);
    const double dx=grid.dx*grid.unit,dy=grid.dy*grid.unit;
    auto sr=parseCrs(grid.crs);
    double transform[]={grid.originX,grid.dx,0,grid.originY,0,-grid.dy};
    auto opts=arguments({"TILED=YES","COMPRESS=DEFLATE","BIGTIFF=IF_SAFER","PREDICTOR=3"});
    Dataset dst(GetGDALDriverManager()->GetDriverByName("GTiff")->Create(stage.path().toUtf8(),
        grid.width,grid.height,1,GDT_Float32,opts.List()));
    if(!dst)fail("创建结果栅格失败。",true);
    check(dst->SetGeoTransform(transform),"设置栅格范围失败。");
    check(dst->SetSpatialRef(&sr),"设置投影失败。");
    auto& out=getBand(*dst,1);
    const auto name=options.field<0?QString("点数"):data.fields.at(options.field).name;
    out.SetDescription((options.density?(name+" / km²"):(name+" · IDW")).toUtf8());
    if(options.density)check(out.SetUnitType(options.field<0?"points/km²":"weight/km²"),"写入密度单位失败。");
    else check(out.SetNoDataValue(missing),"写入无效值失败。");
    double sum=0,done=0;
    qint64 count=0;
    forTiles(*dst,[&](Tile t){
        std::vector<double> output(size_t(t.w)*t.h,options.density?0.:missing);
        double x=grid.originX*grid.unit+(t.x+.5)*dx,y=grid.originY*grid.unit-(t.y+.5)*dy;
        if(options.density)kernel(points,index,options.radius,output,t,x,y,dx,dy);
        else interpolate(points,index,options,output,t,x,y,dx,dy);
        for(auto v:output){
            if(std::isnan(v)&&!options.density)continue;
            if(!std::isfinite(float(v)))fail("输出超出浮点栅格范围，请先调整数值单位。");
            sum+=double(float(v));++count;
        }
        check(out.RasterIO(GF_Write,t.x,t.y,t.w,t.h,output.data(),t.w,t.h,GDT_Float64,0,0),"写入结果失败。");
        done+=output.size();
        progress(done/grid.pixels(),options.density?"计算每平方公里核密度":"按邻点距离插值");
    });
    if(!count)fail("没有满足条件的像元。请增大搜索半径、减少最少邻点数或检查参考影像范围。");
    if(options.density&&sum==0&&points.total>0)fail("计算范围未覆盖有效样本，请重新选择网格。");
    QJsonObject report{{"method",options.density?"density":"idw"},{"field",name},{"radius",options.radius},
        {"weight",options.field>=0},{"points",points.count},{"sites",qint64(points.sites.size())},
        {"skipped",points.skipped},{"count",count},{"reference",options.reference.has_value()}};
    if(options.density){
        report.insert("sum",points.total);
        report.insert("integral",sum*dx*dy/1e6);
    }else {
        report.insert("power",options.power);
        report.insert("maximum",options.maximum);
        report.insert("minimum",options.minimum);
    }
    check(dst->SetMetadataItem("MYGIS_ANALYSIS",QJsonDocument(report).toJson(QJsonDocument::Compact)),
          "保存结果参数失败。");
    check(dst->Close(),"写入栅格失败，请检查磁盘余量。");
    dst.reset();
    const auto checkBack=readRaster(stage.path());
    if(checkBack.width!=grid.width||checkBack.height!=grid.height||!sameCrs(grid.crs,checkBack.crs)||
       (options.reference&&!sameGrid(*options.reference,checkBack)))fail("回读结果与目标网格不符。");
    stage.commit();
}
} // namespace mygis
