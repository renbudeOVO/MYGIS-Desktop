#include "analysis/raster_internal.h"
#include "analysis/formula.h"
#include "core/geo.h"
#include "core/output.h"
#include "core/vector_io.h"

#include <gdal_utils.h>
#include <QDir>
#include <QFileInfo>
#include <QMap>
#include <optional>
#include <QSet>
#include <QTemporaryDir>

namespace mygis {
using namespace raster_detail;
namespace {
const QStringList tiled{"-co","TILED=YES","-co","COMPRESS=DEFLATE","-co","BIGTIFF=IF_SAFER"};
const QSet<QString> resamplers{"near","bilinear","cubic","cubicspline","lanczos","average","mode","min","max","med"};

QString formatFor(const RasterJob& job) {
    const QString ext=QFileInfo(job.output).suffix().toLower();
    static const QMap<QString,QStringList> formats{
        {"GTiff",{"tif","tiff"}},{"COG",{"tif","tiff"}},{"ENVI",{"dat","bil","bip","bsq"}},
        {"HFA",{"img"}},{"AAIGrid",{"asc"}},{"PNG",{"png"}},{"JPEG",{"jpg","jpeg"}},
        {"JP2OpenJPEG",{"jp2"}}};
    if (job.op!="convert" && !formats["GTiff"].contains(ext)) fail("请使用 .tif 或 .tiff 扩展名保存分析结果。");
    if (!job.format.isEmpty()) {
        if (!formats.value(job.format).contains(ext)) fail("所选输出格式与文件扩展名不符。");
        return job.format;
    }
    for(auto it=formats.cbegin();it!=formats.cend();++it)
        if (it.key()!="COG" && it.value().contains(ext)) return it.key();
    fail("请检查输出文件的扩展名。");
}

Dataset createFloat(GDALDataset& src,const QString& path) {
    auto options=arguments({"TILED=YES","COMPRESS=DEFLATE","PREDICTOR=3","BIGTIFF=IF_SAFER"});
    auto* driver=GetGDALDriverManager()->GetDriverByName("GTiff");
    if(!driver) fail("缺少 GeoTIFF 写入驱动。");
    Dataset out(driver->Create(path.toUtf8(),src.GetRasterXSize(),src.GetRasterYSize(),1,GDT_Float32,options.List()));
    if (!out) fail("无法创建输出栅格。",true);
    Grid grid(src);
    if (grid.hasTransform) check(out->SetGeoTransform(grid.gt),"无法保存像元定位。");
    if (src.GetSpatialRef()) check(out->SetSpatialRef(src.GetSpatialRef()),"无法保存栅格坐标系。");
    check(getBand(*out,1).SetNoDataValue(missing),"无法保存无效值标记。");
    return out;
}

Dataset calculate(GDALDataset& a,const RasterInfo& info,const QString& path, const RasterJob& job) {
    static const QMap<QString,QString> functions{
        {"ndvi","(A-B)/(A+B)"},{"ndwi","(A-B)/(A+B)"},{"ndbi","(A-B)/(A+B)"},
        {"savi","1.5*(A-B)/(A+B+0.5)"},{"add","A+B"},{"subtract","A-B"},
        {"multiply","A*B"},{"divide","A/B"},{"scale","A"},{"reclass","A"},{"equalize","A"}};
    const bool equalize=job.op=="equalize", reclass=job.op=="reclass";
    const Formula formula(job.op=="formula"?job.formula:functions.value(job.op));
    if (!std::isfinite(job.scale) || !std::isfinite(job.offset)) fail("缩放参数不是有效数字。");
    if (reclass && (job.breaks.isEmpty() || !std::is_sorted(job.breaks.begin(),job.breaks.end())
        || std::adjacent_find(job.breaks.begin(),job.breaks.end())!=job.breaks.end() ||
        std::any_of(job.breaks.cbegin(),job.breaks.cend(),[](double x){return !std::isfinite(x);})))
        fail("请按从小到大的顺序填写分界值，不能重复。");
    Band& first=getBand(a,job.band);
    std::optional<RasterInput> b;
    Band* second=nullptr;
    if (formula.needsB()) {
        if (!job.otherPath.isEmpty()) b.emplace(job.otherPath,job.otherCrs);
        if (b && !gridEqual(a,**b)) fail("两个波段的像元网格不同。请先运行「对齐到参考栅格」，再做逐像元运算。");
        second=&getBand(b?**b:a,job.otherBand);
    }
    auto out=createFloat(a,path);
    auto& dst=getBand(*out,1);
    dst.SetDescription(job.op.toUtf8());
    double done=0, total=double(a.GetRasterXSize())*a.GetRasterYSize();
    RasterStats stats;
    QVector<double> cdf;
    if (equalize) {
        stats=rasterStats(info,job.band);
        quint64 sum=0,firstNonzero=stats.histogram[0];
        for(auto n:stats.histogram) {
            sum+=n;
            cdf.append(stats.count>firstNonzero ? std::round(255.*(sum-firstNonzero)/(stats.count-firstNonzero)):128.);
        }
    }
    forTiles(a,[&](Tile tile) {
        auto va=values(first,tile);
        std::vector<double> vb;
        if (second) vb=values(*second,tile);
        std::vector<float> result(va.size(),std::numeric_limits<float>::quiet_NaN());
        for(size_t i=0;i<va.size();++i) {
            if (!std::isfinite(va[i]) || (second && !std::isfinite(vb[i]))) continue;
            double x=va[i]*job.scale+job.offset,y=second?vb[i]*job.scale+job.offset:0.;
            double value;
            if (reclass) value=1.+std::distance(job.breaks.cbegin(),std::upper_bound(job.breaks.cbegin(),job.breaks.cend(),x));
            else if (equalize) value=cdf.at(bucket(va[i],stats.minimum,stats.maximum));
            else if ((job.op=="ndvi"||job.op=="ndwi"||job.op=="ndbi") &&
                     std::abs(x+y)<=1e-12*std::max({1.,std::abs(x),std::abs(y)})) value=missing;
            else value=formula.evaluate(x,y);
            if (std::isfinite(value) && std::abs(value)<=std::numeric_limits<float>::max()) result[i]=float(value);
        }
        check(dst.RasterIO(GF_Write,tile.x,tile.y,tile.w,tile.h,result.data(),tile.w,tile.h,GDT_Float32,0,0),
              "写入运算结果失败。");
        done+=tile.w*tile.h;
        progress(done/total,"分块计算像元");
    });
    return out;
}

Dataset conversion(GDALDataset& src,const QString& sourcePath,const QString& path,const QString& fmt,const RasterJob& job) {
    QStringList args{"-of",fmt};
    QVector<int> ids=job.bandOrder;
    if (job.op=="extract" || fmt=="AAIGrid") ids={job.band};
    if (ids.isEmpty()) for (int i=1;i<=src.GetRasterCount();++i) ids << i;
    if ((fmt=="JPEG" || fmt=="PNG") && ids.size()!=1 && ids.size()!=3 && !(fmt=="PNG" && ids.size()==4))
        fail("此图像格式需要单波段或 RGB 三个波段。请在波段列表中选择。");
    bool requireByte=false;
    for (int i:ids) {
        auto& band=getBand(src,i);
        if (band.GetRasterDataType()!=GDT_Byte) requireByte=true;
        args<<"-b"<<QString::number(i);
    }
    if (fmt=="GTiff") args+=tiled;
    else if (fmt=="COG") args<<"-co"<<"COMPRESS=DEFLATE"<<"-co"<<"BIGTIFF=IF_SAFER";
    else if (fmt=="ENVI") {
        if (!QStringList{"BSQ","BIL","BIP"}.contains(job.interleave)) fail("波段排列方式无效。");
        args<<"-co"<<("INTERLEAVE="+job.interleave);
    } else if (fmt=="PNG" || fmt=="JPEG") {
        args<<"-co"<<"WORLDFILE=YES";
        if (requireByte && !job.scaleToByte) fail("导出为显示图像时，请勾选「按波段拉伸到 8 位」，或选 GeoTIFF 保留精度。");
    } else if (fmt=="JP2OpenJPEG") {
        args<<"-co"<<"REVERSIBLE=YES"<<"-co"<<"QUALITY=100";
    }
    if (job.assignNoData) {
        if (!std::isfinite(job.noData)) fail("NoData 必须是数值。");
        args<<"-a_nodata"<<number(job.noData);
    }
    if (job.scaleToByte) {
        args<<"-ot"<<"Byte";
        for(int i=0;i<ids.size();++i) {
            RasterStyle style;style.stretch="percent";
            auto range=displayStretch(sourcePath,getBand(src,ids.at(i)),false,style);
            if (range.high==range.low) range.high=range.low+1;
            args<<QString("-scale_%1").arg(i+1)<<number(range.low)<<number(range.high)<<"1"<<"255";
        }
        if (!job.assignNoData) args<<"-a_nodata"<<"0";
    } else if (!job.dataType.isEmpty()) {
        if (!QStringList{"Byte","UInt16","Int16","UInt32","Int32","Float32","Float64"}.contains(job.dataType))
            fail("请选择有效的输出像元类型。");
        args<<"-ot"<<job.dataType;
    }
    return translate(src,path,args);
}

Dataset terrain(GDALDataset& ds,const QString& path,const RasterJob& job) {
    const auto* sr=ds.GetSpatialRef();
    if (!sr || !sr->IsProjected()) fail("请先把 DEM 转换为以米为单位的投影坐标系。");
    if (std::abs(sr->GetLinearUnits()-1)>1e-8) fail("地形工具需要平面单位和高程单位均为米。");
    getBand(ds,job.band);
    QStringList args{"-of","GTiff","-b",QString::number(job.band),"-compute_edges"};
    if (job.op=="slope" || job.op=="hillshade") args<<"-s"<<"1";
    auto options=arguments(args+tiled);
    std::unique_ptr<GDALDEMProcessingOptions,decltype(&GDALDEMProcessingOptionsFree)> opt(
        GDALDEMProcessingOptionsNew(options.List(),nullptr),GDALDEMProcessingOptionsFree);
    if (!opt) fail("地形参数无效。",true);
    GDALDEMProcessingOptionsSetProgress(opt.get(),reportGdal,nullptr);
    Dataset out(GDALDataset::FromHandle(GDALDEMProcessing(path.toUtf8(),&ds,job.op.toUtf8(),nullptr,opt.get(),nullptr)));
    if (!out) fail("地形分析失败，请确认 DEM 单位和有效范围。",true);
    return out;
}


Dataset stack(GDALDataset& first,const QString& result,const RasterJob& job) {
    if (job.paths.size()<2) fail("至少需要两个文件才能合成波段。");
    if (!job.bandOrder.isEmpty() && job.bandOrder.size()!=job.paths.size()) fail("波段与文件数量不符。");
    std::vector<RasterInput> files;
    QVector<int> ids;
    GDALDataType type=GDT_Unknown;
    int hasND=0;
    double noData=missing;
    for(int i=0;i<job.paths.size();++i) {
        RasterInput ds(job.paths.at(i),job.inputCrs.value(i));
        if (!gridEqual(first,*ds)) fail("第 "+QString::number(i+1)+" 个文件与基准网格不同。请先对齐，再合成。");
        const int id=job.bandOrder.isEmpty()?1:job.bandOrder.at(i);
        auto& band=getBand(*ds,id);
        int ok=0;
        const double nd=band.GetNoDataValue(&ok);
        if(i==0) {type=band.GetRasterDataType();hasND=ok;noData=nd;}
        if (type!=band.GetRasterDataType()) fail("波段数据类型不同。请先用格式转换统一精度。");
        if (ok!=hasND || (ok && nd!=noData && !(std::isnan(nd)&&std::isnan(noData))))
            fail("波段的无效值不同，单个 GeoTIFF 不能安全合并。请先统一 NoData。");
        if (band.GetMaskFlags() & (GMF_ALPHA|GMF_PER_DATASET))
            fail("当前波段含外部或透明掩膜。请先转为带统一 NoData 的波段。");
        ids.append(id);files.push_back(std::move(ds));
    }
    auto opts=arguments({"COMPRESS=DEFLATE","TILED=YES","BIGTIFF=IF_SAFER","INTERLEAVE=BAND"});
    auto driver=GetGDALDriverManager()->GetDriverByName("GTiff");
    Dataset out(driver->Create(result.toUtf8(),first.GetRasterXSize(),first.GetRasterYSize(),int(ids.size()),type,opts.List()));
    if (!out) fail("创建多波段影像失败。",true);
    Grid grid(first);
    if (grid.hasTransform) check(out->SetGeoTransform(grid.gt),"无法写入定位。");
    if (first.GetSpatialRef()) check(out->SetSpatialRef(first.GetSpatialRef()),"无法写入坐标系。");
    int bytes=GDALGetDataTypeSizeBytes(type);
    const double total=double(first.GetRasterXSize())*first.GetRasterYSize()*ids.size();
    double done=0;
    for(int i=0;i<ids.size();++i) {
        auto& band=getBand(*files[i],ids[i]);
        auto& dst=getBand(*out,i+1);
        dst.SetDescription((QFileInfo(job.paths.at(i)).completeBaseName()+" · "+QString::number(ids[i])).toUtf8());
        if (hasND) check(dst.SetNoDataValue(noData),"无法写入无效值。");
        int hasScale=0;
        double v=band.GetScale(&hasScale);
        if (hasScale) dst.SetScale(v);
        v=band.GetOffset(&hasScale);
        if (hasScale) dst.SetOffset(v);
        if (*band.GetUnitType()) dst.SetUnitType(band.GetUnitType());
        forTiles(first,[&](Tile t) {
            QByteArray buf(t.w*t.h*bytes,Qt::Uninitialized);
            check(band.RasterIO(GF_Read,t.x,t.y,t.w,t.h,buf.data(),t.w,t.h,type,0,0),"读取合成波段失败。");
            check(dst.RasterIO(GF_Write,t.x,t.y,t.w,t.h,buf.data(),t.w,t.h,type,0,0),"写入合成波段失败。");
            done+=t.w*t.h;progress(done/total,QString("合成第 %1 个波段").arg(i+1));
        });
    }
    return out;
}

Dataset mosaic(GDALDataset& first,const QString& path,const RasterJob& job) {
    if (job.paths.size()<2) fail("镶嵌需要至少两幅影像。");
    if (!first.GetSpatialRef()) fail("镶嵌前请指定影像坐标系。");
    std::vector<RasterInput> inputs;
    std::vector<GDALDatasetH> handles;
    for (int j=0;j<job.paths.size();++j) {
        RasterInput ds(job.paths.at(j),job.inputCrs.value(j));
        if (!ds->GetSpatialRef() || ds->GetRasterCount()!=first.GetRasterCount())
            fail("镶嵌需要各影像都带有坐标系且波段数量相同。");
        for(int i=1;i<=first.GetRasterCount();++i)
            if (getBand(*ds,i).GetRasterDataType()!=getBand(first,i).GetRasterDataType())
                fail("镶嵌前请先统一影像数据类型。");
        handles.push_back(ds.get());
        inputs.push_back(std::move(ds));
    }
    QStringList args{"-of","GTiff","-r",job.resampling,"-t_srs",asWkt(*first.GetSpatialRef())};
    if (job.resolution>0) args<<"-tr"<<number(job.resolution)<<number(job.resolution);
    int nd=0;getBand(first,1).GetNoDataValue(&nd);
    if(!nd) args<<"-dstalpha";
    auto options=arguments(args+tiled);
    std::unique_ptr<GDALWarpAppOptions,decltype(&GDALWarpAppOptionsFree)> opt(
        GDALWarpAppOptionsNew(options.List(),nullptr),GDALWarpAppOptionsFree);
    if (!opt) fail("镶嵌参数无效。",true);
    GDALWarpAppOptionsSetProgress(opt.get(),reportGdal,nullptr);
    Dataset out(GDALDataset::FromHandle(GDALWarp(path.toUtf8(),nullptr,int(handles.size()),handles.data(),opt.get(),nullptr)));
    if (!out) fail("镶嵌失败，请检查影像和输出空间。",true);
    return out;
}

Dataset spatial(GDALDataset& src,const QString& path, const RasterJob& job) {
    QStringList args{"-of","GTiff","-r",job.resampling};
    const auto* sr=src.GetSpatialRef();
    if (!sr) fail("该图层缺少坐标系，无法执行地理变换。请先指定源坐标系。");
    int hasND=0; getBand(src,1).GetNoDataValue(&hasND);
    QTemporaryDir maskDir;
    if (job.op=="clip") {
        auto area=job.extent;
        auto source=asWkt(*sr);
        if (!job.extentCrs.isEmpty()) area=Transform(job.extentCrs,source)(area);
        auto grid=Grid(src);
        auto intersect=area.intersected(grid.bounds(src.GetRasterXSize(),src.GetRasterYSize()));
        if (!validRect(intersect)) fail("裁剪框与栅格没有交集。");
        if (grid.gt[1]>0 && grid.gt[5]<0 && grid.gt[2]==0 && grid.gt[4]==0) {
            // Snap outwards to source pixel edges. A map clip must not resample raw samples.
            int x0=std::max(0,int(std::floor((intersect.left()-grid.gt[0])/grid.gt[1]+1e-8)));
            int y0=std::max(0,int(std::floor((intersect.bottom()-grid.gt[3])/grid.gt[5]+1e-8)));
            int x1=std::min(src.GetRasterXSize(),int(std::ceil((intersect.right()-grid.gt[0])/grid.gt[1]-1e-8)));
            int y1=std::min(src.GetRasterYSize(),int(std::ceil((intersect.top()-grid.gt[3])/grid.gt[5]-1e-8)));
            if(x1<=x0 || y1<=y0) fail("裁剪范围小于一个像元。");
            QStringList window{"-of","GTiff","-srcwin",QString::number(x0),QString::number(y0),
                QString::number(x1-x0),QString::number(y1-y0)};
            return translate(src,path,window+tiled);
        }
        args+=extentArgs(intersect);
    } else if (job.op=="mask") {
        if(job.mask.features.isEmpty() || job.mask.crs.isEmpty()) fail("请选择带坐标系的面图层。");
        if (!maskDir.isValid()) fail("无法创建临时遮罩。");
        auto cut=project(job.mask,*sr);
        for(const auto& f:cut.features)
            if(!present(f.geom) || f.geom->getDimension()!=2 || !f.geom->IsValid())
                fail("遮罩必须为有效的面，请先检查或修复几何。");
        auto mask=maskDir.filePath("mask.gpkg");
        exportVector(cut,mask);
        if (!extentOf(cut).intersects(Grid(src).bounds(src.GetRasterXSize(),src.GetRasterYSize())))
            fail("面图层与栅格没有交集。");
        args<<"-cutline"<<mask<<"-crop_to_cutline";
    } else if (job.op=="align") {
        RasterInput ref(job.otherPath,job.otherCrs);
        auto grid=Grid(*ref);
        if (!ref->GetSpatialRef() || grid.gt[2]!=0 || grid.gt[4]!=0 || grid.gt[1]<=0 || grid.gt[5]>=0)
            fail("参考栅格应具有投影信息且正北朝上。");
        args<<"-t_srs";
        args<<asWkt(*ref->GetSpatialRef());
        args+=extentArgs(grid.bounds(ref->GetRasterXSize(),ref->GetRasterYSize()));
        args<<"-ts"<<QString::number(ref->GetRasterXSize())<<QString::number(ref->GetRasterYSize());
    } else if (job.op=="reproject") {
        args<<"-t_srs"<<asWkt(parseCrs(job.targetCrs));
    } else if (job.op=="resample") {
        if (!(job.resolution>0 && std::isfinite(job.resolution))) fail("像元大小必须大于 0。");
        args<<"-tr"<<number(job.resolution)<<number(job.resolution);
    } else fail("未知的空间变换。");
    if (!hasND && job.op!="resample") args<<"-dstalpha";
    return warp(src,path,args+tiled);
}

void verifyAndPublish(Dataset& out,NewDataset& target,const RasterJob& job) {
    if (!out) fail("未生成有效栅格。");
    int expected=out->GetRasterCount();
    if (job.addOverviews && QString::fromUtf8(out->GetDriverName())=="GTiff" && job.format!="COG") {
        QVector<int> levels;
        for(int r=2; std::max(out->GetRasterXSize(),out->GetRasterYSize())/r>=128;r*=2) levels<<r;
        if (!levels.isEmpty())
            check(out->BuildOverviews("NEAREST",int(levels.size()),levels.constData(),0,nullptr,reportGdal,nullptr),
                  "写入影像金字塔失败。");
    }
    check(out->Close(),"栅格未完整写入，请检查磁盘空间。");
    out.reset();
    auto result=readRaster(target.path());
    if (result.bands!=expected) fail("回读检查发现波段数量发生变化，请换用 GeoTIFF。");
    target.commit();
}
} // namespace

void runRaster(const RasterInfo& info,const RasterJob& job) {
    progress(0,"检查栅格参数");
    if (!resamplers.contains(job.resampling)) fail("不支持的重采样方法。");
    if (info.categorical && job.resampling!="near" && job.resampling!="mode")
        fail("分类栅格应选择最近邻或众数，避免插值产生新的类别。");
    const auto fmt=formatFor(job);
    NewDataset target(job.output);
    RasterInput src(info);
    const QString path=target.path();
    Dataset out;
    if(job.op=="stack") out=stack(*src,path,job);
    else if(job.op=="mosaic") out=mosaic(*src,path,job);
    else if(job.op=="convert" || job.op=="extract" || job.op=="reorder")
        out=conversion(*src,info.path,path,fmt,job);
    else if (QStringList{"clip","mask","align","reproject","resample"}.contains(job.op))
        out=spatial(*src,path,job);
    else if (QStringList{"slope","aspect","hillshade","TRI","TPI","roughness"}.contains(job.op))
        out=terrain(*src,path,job);
    else out=calculate(*src,info,path,job);
    verifyAndPublish(out,target,job);
}
} // namespace mygis
