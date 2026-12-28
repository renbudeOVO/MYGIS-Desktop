#include "analysis/operation.h"
#include "analysis/vector.h"
#include "analysis/merge.h"
#include "core/geo.h"
#include "core/context.h"
#include "core/project.h"
#include "core/vector_io.h"
#include <QFileInfo>

namespace mygis {
namespace {
const QSet<QString> pairs{"intersection","join","clip","difference","select","within",
        "count","disjoint","nearest","farther","nearby","union"};
const QSet<QString> vectorOps{"merge","geometry","reproject","repair","hull","convex","envelope","centroid",
        "surface","boundary","explode","dissolve","buffer","simplify"};
const QSet<QString> twoBands{"ndvi","ndwi","ndbi","savi","formula","add","subtract","multiply","divide"};
VectorData input(const Layer& l,bool selected,bool repair,int& fixes) {
    if (l.raster) problem("本操作需要矢量图层。");
    if (selected && l.selected.isEmpty()) problem("没有选中的要素。");
    auto data=selected?subset(l.data,l.selected):l.data;
    if (repair) {
        for (const auto& f:std::as_const(data.features)) {
            progress();
            if(present(f.geom) && !f.geom->IsValid()) ++fixes;
        }
        if (fixes) data=analyzeVector("repair",data);
    }
    return data;
}
}
bool pairOperation(const QString& id) {return pairs.contains(id);}
bool bandPair(const QString& id) {return twoBands.contains(id);}
bool pointSurface(const QString& id){return id=="idw"||id=="density";}
bool multipleFiles(const QString& id) {return id=="stack" || id=="mosaic";}
bool usesMask(const QString& id) {return id=="zonal"||id=="mask"||id=="sample"||id=="rasterize";}
bool primaryRaster(const QString& id) {return !(vectorOps.contains(id)||pairs.contains(id)||pointSurface(id));}
bool vectorOutput(const QString& id) {return (!primaryRaster(id)&&!pointSurface(id))||id=="zonal"||id=="sample"||id=="contours"||id=="polygonize";}

const Layer& requireLayer(const Project& p,QUuid id) {
    for(const auto& l:p.layers) if (l.id==id) return l;
    problem("请选择有效图层。");
}

OperationResult execute(const Project& p,const Operation& req) {
    const auto& op=req.id;
    const auto& first=requireLayer(p,req.first);
    int fixA=0,fixB=0;
    OperationResult result;
    auto& out=result.layer;
    out.name=req.resultName;
    out.embedded=vectorOutput(op);
    if(pointSurface(op)){
        auto options=req.surface;
        options.density=op=="density";
        if(!req.second.isNull())options.reference=requireLayer(p,req.second).image;
        buildSurface(input(first,req.selectionA,false,fixA),options,req.raster.output);
        out=openLayer(req.raster.output,true);
        if(!req.resultName.isEmpty())out.name=req.resultName;
        out.rasterStyle.mode="pseudo";
        out.rasterStyle.ramp=options.density?"thermal":"marine";
        out.rasterStyle.hideZero=options.density;
        if(options.density)out.opacity=.85;
    }else if(op=="merge"){
        out.data=mergeLayers(p,req.sources,req.selectionA);
    }else if (!primaryRaster(op)) {
        auto a=input(first,req.selectionA,req.repair && op!="repair",fixA);
        VectorData b;
        if(pairOperation(op)) b=input(requireLayer(p,req.second),req.selectionB,req.repair,fixB);
        out.data=analyzeVector(op,a,pairOperation(op)?&b:nullptr,req.parameter,req.field);
    } else {
        if(!first.raster) problem("请选择栅格图层。");
        RasterJob job=req.raster;job.op=op;
        if(op=="rclip") job.op="clip";
        if(op=="rproject") job.op="reproject";
        if(usesMask(op)) job.mask=input(requireLayer(p,req.second),req.selectionB,req.repair,fixB);
        if((bandPair(op)||op=="align"||op=="quality")&&!req.second.isNull()) {
            const auto& other=requireLayer(p,req.second);
            if(!other.raster)problem("请选择有效的参考影像。");
            job.otherCrs=other.crs();job.otherPath=other.image.path;
        }
        if(op=="zonal") out.data=zonalStatistics(first.image,job.band,job.mask);
        else if(op=="sample") out.data=samplePoints(first.image,job.band,job.mask);
        else if(op=="polygonize")out.data=polygonize(first.image,job.band,req.eightConnected,std::max(1,int(req.parameter)),&out.symbol);
        else if(op=="contours") out.data=contours(first.image,job.band,req.parameter);
        else {
            if (op=="rasterize") rasterize(job.mask,first.image,job.output,int(req.parameter));
            else runRaster(first.image,job);
            out=openLayer(job.output,true);
            if (!req.resultName.isEmpty()) out.name=req.resultName;
            if (twoBands.contains(op) || op=="slope" || op=="reclass" || (op=="pca"&&out.image.bands<3)) out.rasterStyle.mode="pseudo";
            if(op=="aspect"){
                auto& style=out.rasterStyle;style.mode="pseudo";style.stretch="manual";
                style.minimum=0;style.maximum=360;style.ramp="cyclic";
            }
            if(op=="slope")out.rasterStyle.ramp="thermal";
            if(op=="ndvi"||op=="savi")out.rasterStyle.ramp="forest";
            if(op=="ndwi")out.rasterStyle.ramp="water";
        }
    }
    if(!out.raster) {
        out.data.geometryType=inferredGeometry(out.data);
        out.symbol.color=QColor("#df6a35");
        out.symbol.fill=.33;
        out.symbol.outline=1.65;
        if(op=="polygonize"){out.symbol.fill=.8;out.symbol.outline=.45;}
        if(out.name.isEmpty()) out.name="分析结果";
    }
    result.details=layerSummary(out);
    if((op=="ndvi"||op=="ndwi"||op=="ndbi")&&out.image.analysis.value("outside").toInteger()>0)
        result.details+=QString(" · %1 个像元超出 −1 至 1，见图层详情").arg(out.image.analysis.value("outside").toInteger());
    if(out.raster&&out.image.analysis["terrain"].toBool())
        result.details+=" · "+crsId(out.image.crs)+(out.image.analysis["regridded"].toBool()?"（已自动转为米制网格）":"");
    if(pointSurface(op)) {
        const auto& r=out.image.analysis;
        result.details+=QString(" · %1 个样本，%2 个位置").arg(r["points"].toInteger()).arg(r["sites"].toInteger());
        if(r["skipped"].toInteger()>0)result.details+=QString("，跳过 %1 条空记录").arg(r["skipped"].toInteger());
    }
    if(op=="merge"&&!out.data.warnings.isEmpty())result.details+=" · "+out.data.warnings.first();
    if(op=="quality")result.details+=QString(" · 质量筛选通过 %1 个像元").arg(out.image.analysis.value("kept").toInteger());
    if(op=="pca"||op=="kmeans")result.details+=" · 详情中可查看分析报告";
    if(fixA+fixB) result.details+=QString(" · 已修复 %1 个无效几何副本").arg(fixA+fixB);
    return result;
}
}
