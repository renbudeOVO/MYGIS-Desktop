#include "analysis/raster_internal.h"
#include "core/geo.h"
#include "core/output.h"
#include <ogrsf_frmts.h>
#include <gdal_alg.h>
#include <QTemporaryDir>
#include "core/validation.h"

namespace mygis {
using namespace raster_detail;
namespace {
VectorData inGridCrs(const VectorData& src,const RasterInfo& raster) {
    if (src.crs.isEmpty() || raster.crs.isEmpty()) fail("请先指定矢量和栅格的坐标系。");
    if (src.features.isEmpty()) fail("矢量图层为空。");
    return project(src,parseCrs(raster.crs));
}
void addNumber(VectorData& d,const QString& name,OGRFieldType type=OFTReal) {
    d.fields.append({uniqueField(d.fields,name),type});
}
void burn(GDALDataset& dest, std::vector<OGRGeometryH>& shapes, const std::vector<double>& scalars,
          bool allTouched,bool report) {
    int band=1;
    CPLStringList args;
    args.SetNameValue("ALL_TOUCHED",allTouched?"TRUE":"FALSE");
    check(GDALRasterizeGeometries(&dest,1,&band,int(shapes.size()),shapes.data(),nullptr,nullptr,
                                  scalars.data(),args.List(),report?reportGdal:nullptr,nullptr),
          "栅格化失败，请检查几何。");
}
struct Summary {
    double min=std::numeric_limits<double>::infinity(),max=-std::numeric_limits<double>::infinity();
    long double sum=0;
    qint64 count=0;
};

Summary inPolygon(GDALDataset& source, Band& band, const Geometry& g) {
    Grid grid(source);
    const auto e=boundsOf(g);
    const int w=source.GetRasterXSize(),h=source.GetRasterYSize();
    int x0=w,x1=0,y0=h,y1=0;
    for(double x:{e.MinX,e.MaxX}) for(double y:{e.MinY,e.MaxY}) {
        const auto* inv=grid.inverse;
        double col=std::clamp(inv[0]+inv[1]*x+inv[2]*y,0.,double(w));
        double row=std::clamp(inv[3]+inv[4]*x+inv[5]*y,0.,double(h));
        x0=std::min(x0,int(std::floor(col)));x1=std::max(x1,int(std::ceil(col)));
        y0=std::min(y0,int(std::floor(row)));y1=std::max(y1,int(std::ceil(row)));
    }
    auto* driver=GetGDALDriverManager()->GetDriverByName("MEM");
    Summary out;
    std::vector<OGRGeometryH> shapes{OGRGeometry::ToHandle(g.get())};
    for(int y=y0;y<y1;) {
        int ny=std::min(512,y1-y);
        for(int x=x0;x<x1;) {
            progress();
            const int nx=std::min(512,x1-x);
            Dataset mask(driver->Create("",nx,ny,1,GDT_Byte,nullptr));
            if (!mask) fail("无法分配分区统计缓冲区。");
            double gt[6];std::copy_n(grid.gt,6,gt);
            gt[0]+=x*gt[1]+y*gt[2];gt[3]+=x*gt[4]+y*gt[5];
            check(mask->SetGeoTransform(gt),"遮罩定位失败。");
            burn(*mask,shapes,{1.},false,false);
            std::vector<GByte> pixels(size_t(nx)*ny);
            check(getBand(*mask,1).RasterIO(GF_Read,0,0,nx,ny,pixels.data(),nx,ny,GDT_Byte,0,0),
                  "无法读取分区掩膜。");
            const auto raw=values(band,{x,y,nx,ny});
            for(size_t j=0;j<raw.size();++j) if (pixels[j] && std::isfinite(raw[j])) {
                out.min=std::min(out.min,raw[j]);
                out.max=std::max(out.max,raw[j]);
                out.sum+=raw[j];++out.count;
            }
            x+=nx;
        }
        y+=ny;
    }
    return out;
}
}

VectorData samplePoints(const RasterInfo& info,int band,const VectorData& points) {
    RasterInput src(info);
    getBand(*src,band);
    Grid grid(*src);
    const auto projected=inGridCrs(points,info);
    VectorData result=points;
    addNumber(result,"value_"+QString::number(band));
    for(int i=0;i<projected.features.size();++i) {
        if(i%128==0) progress(double(i)/projected.features.size(),"提取点位置像元值");
        const auto& g=projected.features[i].geom;
        QVariant value;
        if(present(g)) {
            if (wkbFlatten(g->getGeometryType())!=wkbPoint) fail("请选择点图层。多点要素可先拆分。");
            const auto* p=g->toPoint();
            auto raw=atPoint(*src,grid,{p->getX(),p->getY()},band);
            if (!raw.isEmpty() && std::isfinite(raw.first())) value=raw.first();
        }
        result.features[i].values.append(value);
    }
    return result;
}

VectorData zonalStatistics(const RasterInfo& info,int band,const VectorData& polygons) {
    RasterInput src(info);
    auto& b=getBand(*src,band);
    auto projected=inGridCrs(polygons,info);
    auto result=polygons;
    addNumber(result,"px_count",OFTInteger64);
    for(const auto& key:{"px_min","px_max","px_mean","px_sum"}) addNumber(result,key);
    for(int i=0;i<projected.features.size();++i) {
        progress(double(i)/projected.features.size(),"按面统计像元中心");
        const auto& g=projected.features[i].geom;
        if (!present(g)||g->getDimension()!=2 || !g->IsValid()) fail("分区统计需要有效的面图层。请先修复几何。");
        auto z=inPolygon(*src,b,g);
        auto& attr=result.features[i].values;
        attr<<z.count;
        if (z.count) attr<<z.min<<z.max<<double(z.sum/z.count)<<double(z.sum);
        else attr<<QVariant()<<QVariant()<<QVariant()<<QVariant();
    }
    return result;
}

void rasterize(const VectorData& data,const RasterInfo& reference,const QString& output,int field,bool allTouched) {
    if (!output.endsWith(".tif",Qt::CaseInsensitive) && !output.endsWith(".tiff",Qt::CaseInsensitive))
        fail("栅格化输出请使用 .tif。");
    if (field>=data.fields.size() || field< -1) fail("请选择有效字段。");
    auto converted=inGridCrs(data,reference);
    RasterInput src(reference);
    NewDataset stage(output);
    auto options=arguments({"TILED=YES","COMPRESS=DEFLATE","BIGTIFF=IF_SAFER"});
    Dataset out(GetGDALDriverManager()->GetDriverByName("GTiff")->Create(stage.path().toUtf8(),
            src->GetRasterXSize(),src->GetRasterYSize(),1,GDT_Float64,options.List()));
    if(!out) fail("无法创建栅格。",true);
    Grid grid(*src);
    check(out->SetGeoTransform(grid.gt),"写入定位失败。");
    auto sr=parseCrs(reference.crs);
    check(out->SetSpatialRef(&sr),"写入坐标系失败。");
    auto& dst=getBand(*out,1);
    check(dst.SetNoDataValue(missing),"设置背景无效值失败。");
    check(dst.Fill(missing),"填充背景失败。");
    std::vector<OGRGeometryH> shapes;
    std::vector<double> numbers;
    for (const auto& f:converted.features) {
        if (!present(f.geom)) continue;
        bool ok=true;
        if (field>=0 && f.values.at(field).isNull()) continue;
        const double value=field<0?1:f.values.at(field).toDouble(&ok);
        if (!ok || !std::isfinite(value)) fail("选中的字段含非数值内容。请选择数值字段。");
        shapes.push_back(OGRGeometry::ToHandle(f.geom.get()));
        numbers.push_back(value);
    }
    if (shapes.empty()) fail("没有可写入的要素。");
    burn(*out,shapes,numbers,allTouched,true);
    check(out->Close(),"保存栅格失败。");
    out.reset();
    if (!sameGrid(reference,readRaster(stage.path()))) fail("输出网格未能与参考栅格对齐。");
    stage.commit();
}

VectorData contours(const RasterInfo& info,int band,double interval) {
    if(!(interval>0 && std::isfinite(interval))) fail("等高距必须大于 0。");
    RasterInput src(info);
    if (!Grid(*src).hasTransform) fail("请先为 DEM 定位。");
    QTemporaryDir temp;
    if(!temp.isValid())fail("无法创建临时目录。");
    auto numeric=numericCopy(*src,band,temp.filePath("surface.tif"),true);
    auto& b=getBand(*numeric,1);
    Dataset ds(GetGDALDriverManager()->GetDriverByName("MEM")->Create("",0,0,0,GDT_Unknown,nullptr));
    auto sr=parseCrs(info.crs);
    auto* dst=ds->CreateLayer("contours",&sr,wkbLineString,nullptr);
    OGRFieldDefn elev("elevation",OFTReal);
    if (!dst || dst->CreateField(&elev)!=OGRERR_NONE) fail("创建等高线图层失败。");
    int ok=0;
    double noData=b.GetNoDataValue(&ok);
    double range[2];
    if (b.ComputeRasterMinMax(FALSE,range)==CE_None && (range[1]-range[0])/interval>100000)
        fail("等高距太小。请增大间距或先裁剪分析区域。");
    check(GDALContourGenerate(&b,interval,0,0,nullptr,ok,noData,dst,-1,0,reportGdal,nullptr),"提取等高线失败。");
    VectorData result;
    result.crs=info.crs;
    result.fields.append({"elevation",OFTReal});
    result.geometryType=wkbLineString;
    LayerBudget budget;
    dst->ResetReading();
    while (OGRFeatureUniquePtr row{dst->GetNextFeature()}) {
        progress();
        Feature f{owned(row->StealGeometry()),{row->GetFieldAsDouble(0)},row->GetFID()};
        budget.add(f);
        result.features.append(std::move(f));
    }
    if(result.features.isEmpty()) fail("未提取到等高线。请检查高程范围并减小等高距。");
    return result;
}
}
