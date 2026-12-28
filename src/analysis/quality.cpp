#include "analysis/raster_internal.h"
#include "core/geo.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QTemporaryDir>
#include <QFileInfo>
#include <optional>

namespace mygis::raster_detail {
namespace {
struct Policy {
    QString name;
    QSet<int> codes;
    explicit Policy(const RasterJob& job):name(job.qualityMode),
        codes(job.qualityValues.begin(),job.qualityValues.end()) {
        if(name=="scl"||name=="landsat89")return;
        if((name!="keep"&&name!="reject")||codes.isEmpty())fail("请选择质量筛选规则。");
        for(int i:codes)if(i<0||i>65535)fail("质量代码应在 0 至 65535 之间。");
    }
    bool accept(double x) const {
        if(!std::isfinite(x))return false;
        if(x!=std::floor(x)||x<0||x>65535)fail("质量波段应为 0 至 65535 的整数，请检查波段和规则。");
        int code=int(x);
        if(name=="scl") {
            if(code>11)fail("SCL 代码超出 0 至 11，请核对是否选择 Sentinel-2 场景分类波段。");
            return code==4||code==5||code==6;
        }
        if(name=="landsat89")return (code&0x3f)==0;
        return codes.contains(code)==(name=="keep");
    }
};
}
Dataset qualityFilter(GDALDataset& src,const QString& path,const RasterJob& job) {
    if(job.otherPath.isEmpty())fail("请指定质量标记影像。");
    Policy policy(job);
    RasterInput qa(job.otherPath,job.otherCrs);
    auto* flag=&getBand(*qa,job.otherBand);
    if(flag->GetColorInterpretation()==GCI_AlphaBand)fail("请选择场景分类或质量标志波段。");
    std::optional<QTemporaryDir> scratch;
    Dataset numeric;
    Dataset aligned;
    Grid grid(src);
    if(!gridEqual(src,*qa)) {
        if(!job.alignQuality)fail("质量影像与原图的网格不同，请允许按最近邻对齐。");
        if(!src.GetSpatialRef()||!qa->GetSpatialRef()||!grid.hasTransform||!Grid(*qa).hasTransform)
            fail("自动对齐需要两幅影像均有坐标系和像元定位。");
        if(grid.gt[2]!=0||grid.gt[4]!=0||grid.gt[1]<=0||grid.gt[5]>=0)
            fail("原图有旋转或轴向翻转。请先将它重投影为正北朝上。");
        if(!(flag->GetMaskFlags()&(GMF_ALL_VALID|GMF_NODATA))) {
            scratch.emplace(QFileInfo(path).absolutePath()+"/quality-XXXXXX");
            if(!scratch->isValid())fail("无法创建质量掩膜的临时目录。");
            numeric=numericCopy(*qa,job.otherBand,scratch->filePath("qa.tif"),false);
        }
        QStringList args{"-of","VRT","-r","near","-t_srs",asWkt(*src.GetSpatialRef()),"-ot","Float64",
                         "-srcband",QString::number(numeric?1:job.otherBand),"-dstnodata","nan","-et","0"};
        args+=extentArgs(grid.bounds(src.GetRasterXSize(),src.GetRasterYSize()));
        args<<"-ts"<<QString::number(src.GetRasterXSize())<<QString::number(src.GetRasterYSize());
        aligned=warp(numeric?*numeric:*qa,{},args);
        if(!gridEqual(src,*aligned))fail("对齐后的质量影像网格仍有差异。");
        flag=&getBand(*aligned,1);
    }
    QVector<int> bands=job.bandOrder;
    if(bands.isEmpty())for(int i=1;i<=src.GetRasterCount();++i)
        if(getBand(src,i).GetColorInterpretation()!=GCI_AlphaBand)bands<<i;
    if(bands.isEmpty())fail("未选择参与筛选的光谱波段。");
    GDALDataType type=job.calibrate?GDT_Float64:GDT_Float32;
    for(int b:bands) {
        auto& channel=getBand(src,b);auto dt=channel.GetRasterDataType();
        if(channel.GetColorInterpretation()==GCI_AlphaBand||channel.GetColorTable())
            fail("请排除透明通道和带调色板的波段。");
        if(dt==GDT_UInt64||dt==GDT_Int64)fail("64 位整数不能安全写入浮点结果。");
        if(dt==GDT_Float64||dt==GDT_UInt32||dt==GDT_Int32)type=GDT_Float64;
    }
    auto* driver=GetGDALDriverManager()->GetDriverByName("GTiff");
    if(!driver)fail("缺少 GeoTIFF 写入驱动。");
    auto opts=arguments({"TILED=YES","COMPRESS=DEFLATE","PREDICTOR=3","BIGTIFF=IF_SAFER","INTERLEAVE=BAND"});
    Dataset out(driver->Create(path.toUtf8(),src.GetRasterXSize(),src.GetRasterYSize(),int(bands.size()),type,opts.List()));
    if(!out)fail("无法创建质量筛选结果。",true);
    if(grid.hasTransform)check(out->SetGeoTransform(grid.gt),"像元定位写入失败。");
    if(src.GetSpatialRef())check(out->SetSpatialRef(src.GetSpatialRef()),"无法写入坐标系。");
    if(auto* ap=src.GetMetadataItem(GDALMD_AREA_OR_POINT))
        check(out->SetMetadataItem(GDALMD_AREA_OR_POINT,ap),"无法保留像元定位约定。");
    QJsonArray scale,offset;
    QVector<double> multipliers,shifts;
    for(int i=0;i<bands.size();++i){
        auto& a=getBand(src,bands.at(i));auto& d=getBand(*out,i+1);
        d.SetDescription(a.GetDescription());
        check(d.SetNoDataValue(missing),"无法设置无效标记。");
        int hasScale=0,hasOffset=0;
        auto s=a.GetScale(&hasScale),t=a.GetOffset(&hasOffset);
        if(!hasScale)s=1;
        if(!hasOffset)t=0;
        if(!std::isfinite(s)||!std::isfinite(t))fail("影像记录的定标参数无效。");
        if(job.calibrate&&!(hasScale||hasOffset))fail("部分波段缺少定标参数。请关闭自动定标后再按产品说明处理。");
        if(!job.calibrate) {
            if(hasScale)check(d.SetScale(s),"保存波段乘数失败。");
            if(hasOffset)check(d.SetOffset(t),"保存波段偏移失败。");
        }
        if(auto* units=a.GetUnitType();units&&*units)check(d.SetUnitType(units),"保存单位失败。");
        if(auto color=a.GetColorInterpretation();color==GCI_RedBand||color==GCI_GreenBand||color==GCI_BlueBand)
            check(d.SetColorInterpretation(color),"保存颜色解释失败。");
        multipliers<<s;shifts<<t;scale.append(s);offset.append(t);
    }
    double done=0,total=double(src.GetRasterXSize())*src.GetRasterYSize();
    qint64 kept=0,common=0;
    forTiles(src,[&](Tile tile){
        auto q=values(*flag,tile);
        std::vector<GByte> mask(q.size());
        for(size_t i=0;i<q.size();++i) {mask[i]=policy.accept(q[i]);kept+=mask[i];}
        auto valid=mask;
        for(int j=0;j<bands.size();++j) {
            progress();
            auto data=values(getBand(src,bands[j]),tile);
            for(size_t i=0;i<data.size();++i){
                if(!mask[i]||!std::isfinite(data[i])){data[i]=missing;valid[i]=0;continue;}
                if(job.calibrate)data[i]=data[i]*multipliers[j]+shifts[j];
                if(!std::isfinite(data[i]))fail("定标结果超出数值范围。");
            }
            check(getBand(*out,j+1).RasterIO(GF_Write,tile.x,tile.y,tile.w,tile.h,data.data(),tile.w,tile.h,
                GDT_Float64,0,0),"写入质量筛选结果失败。");
        }
        common+=std::count(valid.begin(),valid.end(),GByte{1});
        done+=tile.w*tile.h;progress(done/total,"筛选质量波段并保留有效像元");
    });
    if(!common)fail("没有共同有效像元，请检查空间重叠范围、质量代码和波段选择。");
    QJsonArray codes;for(int code:job.qualityValues)codes.append(code);
    QJsonObject report{{"method","quality"},{"mode",job.qualityMode},{"codes",codes},{"band",job.otherBand},
        {"kept",kept},{"count",common},{"total",total},{"aligned",bool(aligned)},{"calibrated",job.calibrate},
        {"scales",scale},{"offsets",offset}};
    check(out->SetMetadataItem("MYGIS_ANALYSIS",QJsonDocument(report).toJson(QJsonDocument::Compact).constData()),
        "无法保存质量筛选记录。");
    return out;
}
}

