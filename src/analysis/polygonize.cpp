#include "analysis/raster_internal.h"
#include "analysis/classify.h"
#include "core/geo.h"
#include <gdal_alg.h>
#include <ogrsf_frmts.h>
#include <QTemporaryDir>

namespace mygis {
namespace {
using namespace raster_detail;
struct Mask {
    Dataset ds;
    QHash<qint64,qint64> classes;
};
// Validate before allocating a vector for each region. In particular, never
// allow GDALPolygonize's implicit Int64 conversion to truncate real values.
Mask validClasses(Band& band,const QTemporaryDir& temp) {
    int w=band.GetXSize(),h=band.GetYSize();
    if(w>10000000)fail("影像单行过宽，请先裁剪需要的区域。");
    const bool large=qint64(w)*h>64*1024*1024;
    if(large&&!temp.isValid())fail("无法创建掩膜工作目录。");
    auto name=large?temp.filePath("valid.tif"):QString();
    auto* driver=GetGDALDriverManager()->GetDriverByName(large?"GTiff":"MEM");
    auto params=arguments(large?QStringList{"COMPRESS=DEFLATE","BIGTIFF=IF_SAFER"}:QStringList{});
    Mask mask;
    mask.ds.reset(driver->Create(name.toUtf8(),w,h,1,GDT_Byte,params.List()));
    if(!mask.ds)fail("无法创建有效像元掩膜。",true);
    auto& valid=getBand(*mask.ds,1);
    qint64 starts=0;
    std::vector<double> previous(w,missing);
    for(int y=0;y<h;){
        progress(double(y)/h*.25,"检查类别与有效像元");
        int lines=std::min(h-y,std::max(1,524288/w));
        auto block=values(band,{0,y,w,lines});
        std::vector<GByte> data(block.size());
        for(int j=0;j<lines;++j){
            double left=missing;
            for(int x=0;x<w;++x){
                auto k=size_t(j)*w+x;auto v=block[k];
                if(std::isfinite(v)){
                    if(std::trunc(v)!=v||std::abs(v)>9007199254740991.)
                        fail("栅格转面需要整数类别。连续数值请先用「重分类」划分区间。");
                    data[k]=255;
                    ++mask.classes[qint64(v)];
                    if(mask.classes.size()>65536)fail("类别过多，请先将像元重分类。");
                    if(left!=v&&previous[x]!=v&&++starts>500000)
                        fail("图斑过于破碎。请裁剪范围或合并类别后再转面。");
                }
                left=previous[x]=v;
            }
        }
        check(valid.RasterIO(GF_Write,0,y,w,lines,data.data(),w,lines,GDT_Byte,0,0),"写入分类掩膜失败。");
        y+=lines;
    }
    if(mask.classes.isEmpty())fail("此波段没有可用像元。");
    return mask;
}
Geometry validArea(OGRGeometry* raw){
    auto g=owned(raw);
    // Corner-touching regions can form a self-touching ring even with
    // four-neighbour tracing. Keep all areal pieces as one record.
    CPLErrorHandlerPusher quiet(CPLQuietErrorHandler);
    if(g->IsValid())return g;
    auto fixed=owned(g->MakeValid());
    if(wkbFlatten(fixed->getGeometryType())==wkbGeometryCollection){
        auto area=owned(OGRGeometryFactory::removeLowerDimensionSubGeoms(fixed.get()));
        fixed=owned(OGRGeometryFactory::forceToMultiPolygon(area->clone()));
    }
    auto type=wkbFlatten(fixed->getGeometryType());
    if(!present(fixed)||(type!=wkbPolygon&&type!=wkbMultiPolygon)||!fixed->IsValid())
        fail("图斑边界存在无效几何，请改用四邻域或先简化分类。");
    return fixed;
}
}
VectorData polygonize(const RasterInfo& info,int band,bool eightConnected,int minPixels,Symbol* symbol) {
    if(minPixels<1)fail("每个保留图斑的像元数至少为 1。");
    RasterInput src(info);Grid grid(*src);
    if(!grid.hasTransform||info.crs.isEmpty())fail("请先为分类栅格配准并指定源坐标系。");
    auto& b=getBand(*src,band);
    auto sr=parseCrs(info.crs);
    QTemporaryDir temp;
    auto mask=validClasses(b,temp);
    Dataset ds(GetGDALDriverManager()->GetDriverByName("MEM")->Create("",0,0,0,GDT_Unknown,nullptr));
    if(!ds)fail("无法分配图斑缓冲区。");
    auto* layer=ds->CreateLayer("regions",&sr,wkbPolygon,nullptr);
    OGRFieldDefn value("value",OFTInteger64);
    if(!layer||layer->CreateField(&value)!=OGRERR_NONE)fail("无法建立分类图斑图层。");
    CPLStringList options;
    if(eightConnected)options.SetNameValue("8CONNECTED","8");
    progress(.25,"沿同类像元边缘生成图斑");
    check(GDALPolygonize(&b,mask.ds->GetRasterBand(1),layer,0,options.List(),reportGdal,nullptr),"栅格转面失败。");
    double pixelArea=std::abs(grid.gt[1]*grid.gt[5]-grid.gt[2]*grid.gt[4]);
    if(!(pixelArea>0.)||!std::isfinite(pixelArea))fail("像元面积无效。");
    VectorData out;out.crs=info.crs;out.geometryType=wkbPolygon;
    out.fields={{"value",OFTInteger64},{"pixels",OFTInteger64}};
    layer->ResetReading();
    qint64 id=0;
    while(OGRFeatureUniquePtr row{layer->GetNextFeature()}){
        progress();
        auto g=validArea(row->StealGeometry());
        qint64 code=row->GetFieldAsInteger64(0);
        double pixels=OGR_G_Area(OGRGeometry::ToHandle(g.get()))/pixelArea;
        if(!(pixels>0.)||pixels>qint64(info.width)*info.height+.5||
           std::abs(std::round(pixels)-pixels)>.02)
            fail("图斑与像元面积不一致。请检查分辨率、定位或先投影到本地区域。");
        auto n=qint64(std::llround(pixels));
        if(!n||!mask.classes.contains(code)||(mask.classes[code]-=n)<0)
            fail("图斑类别或面积与原始像元不一致，处理已中止。");
        if(n<minPixels)continue;
        out.features.append({std::move(g),{code,n},++id});
    }
    for(qint64 count:std::as_const(mask.classes))if(count)fail("图斑回读未覆盖原始有效像元。");
    if(out.features.isEmpty())fail("没有达到最小像元数的图斑，请调低阈值。");
    if(symbol&&mask.classes.size()<=64){
        classify(*symbol,out,0,"category",5,0,false);
        if(auto* table=b.GetColorTable()){
            for(int i=0;i<symbol->categories.size();++i){
                qint64 code=symbol->categories[i].toLongLong();
                GDALColorEntry color;
                if(code>=0&&code<table->GetColorEntryCount()&&table->GetColorEntryAsRGB(int(code),&color))
                    symbol->palette[i]=QColor(color.c1,color.c2,color.c3);
            }
        }
    }
    return out;
}
} // namespace mygis
