#include "analysis/raster_internal.h"
#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <optional>

namespace mygis::raster_detail {
namespace {
using Null=std::optional<double>;
Null sourceNull(Band& b) {
    int found=0;
    double n=b.GetNoDataValue(&found);
    if(found)return n;
    return {};
}
bool sameNull(Null a,Null b) {
    return a==b || (a && b && std::isnan(*a) && std::isnan(*b));
}
void validateNull(Null nd,GDALDataType type) {
    if(!nd || (std::isnan(*nd)&&GDALDataTypeIsFloating(type)))return;
    if(!std::isfinite(*nd)||!GDALIsValueInRangeOf(*nd,type)||
        (GDALDataTypeIsInteger(type)&&*nd!=std::trunc(*nd)))
        fail(QString("无效值 %1 超出 %2 可表示的范围。请改用合适的像元类型或替换无效值。")
             .arg(number(*nd),GDALGetDataTypeName(type)));
}
void copyBandMetadata(Band& from,Band& to,bool display) {
    to.SetDescription(from.GetDescription());
    auto role=from.GetColorInterpretation();
    if(role!=GCI_PaletteIndex && role!=GCI_Undefined)to.SetColorInterpretation(role);
    if(display)return;
    int set=0;
    auto scale=from.GetScale(&set);
    if(set)check(to.SetScale(scale),"无法写入波段比例。");
    auto offset=from.GetOffset(&set);
    if(set)check(to.SetOffset(offset),"无法写入波段偏移。");
    if(*from.GetUnitType())to.SetUnitType(from.GetUnitType());
    if(auto* table=from.GetColorTable();table && (to.GetRasterDataType()==GDT_Byte||
                                                to.GetRasterDataType()==GDT_UInt16))
        check(to.SetColorTable(table),"无法保留颜色表，请改用原始像元类型。");
}

// Materialize only when the sample values must change. GDAL's -a_nodata alone
// changes the tag, leaving the old sentinel behind as apparently valid data.
Dataset recode(GDALDataset& src,const QString& sourcePath,const QString& path,
               const QVector<int>& ids,GDALDataType type,Null nd,bool display) {
    auto opts=arguments({"TILED=YES","BIGTIFF=IF_SAFER","INTERLEAVE=BAND","COMPRESS=DEFLATE"});
    auto driver=GetGDALDriverManager()->GetDriverByName("GTiff");
    Dataset out(driver->Create(path.toUtf8(),src.GetRasterXSize(),src.GetRasterYSize(),int(ids.size()),type,opts.List()));
    if(!out)fail("无法创建临时栅格。请检查剩余磁盘空间。",true);
    Grid grid(src);
    if(grid.hasTransform)check(out->SetGeoTransform(grid.gt),"写入像元定位失败。");
    if(src.GetSpatialRef())check(out->SetSpatialRef(src.GetSpatialRef()),"写入空间参考失败。");
    double done=0,total=double(src.GetRasterXSize())*src.GetRasterYSize()*ids.size();
    int bytes=GDALGetDataTypeSizeBytes(type);
    for(int i=0;i<ids.size();++i) {
        auto& from=getBand(src,ids[i]);
        auto& to=getBand(*out,i+1);
        if(!display && (from.GetRasterDataType()==GDT_UInt64 || from.GetRasterDataType()==GDT_Int64))
            fail("原数据为 64 位整数。替换无效值或转换精度可能改变大整数，请保留原始类型。");
        copyBandMetadata(from,to,display);
        if(nd)check(to.SetNoDataValue(*nd),"写入无效值失败。");
        Stretch stretch;
        if(display) {
            RasterStyle style;style.stretch="percent";
            stretch=displayStretch(sourcePath,from,false,style);
        }
        forTiles(src,[&](Tile t) {
            auto data=values(from,t);
            auto n=int(data.size());
            if(display) {
                QVector<GByte> scaled(n);
                for(int j=0;j<n;++j) {
                    const auto v=data[j];
                    if(!std::isfinite(v))scaled[j]=0;
                    else if(stretch.low==stretch.high)scaled[j]=128;
                    else scaled[j]=GByte(1+std::round(254.*std::clamp((v-stretch.low)/(stretch.high-stretch.low),0.,1.)));
                }
                check(to.RasterIO(GF_Write,t.x,t.y,t.w,t.h,scaled.data(),t.w,t.h,GDT_Byte,0,0),"写入拉伸影像失败。");
            }else {
                QByteArray converted(n*bytes,Qt::Uninitialized);
                QVector<double> decoded(n);
                for(double& x:data) {
                    if(std::isfinite(x) && !GDALIsValueInRangeOf(x,type))
                        fail(QString("第 %1 波段的有效像元 %2 超出 %3 范围。请提高输出精度，或使用 8 位展示拉伸。")
                             .arg(ids[i]).arg(number(x),GDALGetDataTypeName(type)));
                    if(!std::isfinite(x)&&!nd&&!GDALDataTypeIsFloating(type))
                        fail("原图有空值。请先指定可用的 NoData 再输出为整数。");
                }
                GDALCopyWords(data.data(),GDT_Float64,sizeof(double),converted.data(),type,bytes,n);
                GDALCopyWords(converted.data(),type,bytes,decoded.data(),GDT_Float64,sizeof(double),n);
                if(nd) {
                    int clamped=0,rounded=0;
                    double stored=GDALAdjustValueToDataType(type,*nd,&clamped,&rounded);
                    for(int j=0;j<n;++j) {
                        if(!std::isfinite(data[j]))data[j]=*nd;
                        else if(decoded[j]==stored)
                            fail(QString("第 %1 波段有有效像元会与 NoData %2 重合。请换一个无效值。").arg(ids[i]).arg(number(*nd)));
                    }
                }
                check(to.RasterIO(GF_Write,t.x,t.y,t.w,t.h,data.data(),t.w,t.h,GDT_Float64,0,0),"写入转换结果失败。");
            }
            done+=n;progress(0.7*done/total,display?"拉伸显示亮度并保留无效区":"检查像元范围并转换无效值");
        });
    }
    check(out->FlushCache(),"临时栅格未完整写入。");
    return out;
}
}


Dataset conversion(GDALDataset& src,const QString& sourcePath,const QString& path,const QString& fmt,const RasterJob& job) {
    QVector<int> ids=job.bandOrder;
    if(job.op=="extract")ids={job.band};
    if(fmt=="AAIGrid") {
        if(ids.size()>1)fail("ASCII Grid 只能保存单个波段。");
        if(ids.isEmpty())ids={job.band};
    }
    if(ids.isEmpty())for(int i=1;i<=src.GetRasterCount();++i)ids<<i;
    if((fmt=="JPEG" || fmt=="PNG") && ids.size()!=1 && ids.size()!=3 && !(fmt=="PNG" && ids.size()==4))
        fail("此格式需要单波段或 RGB 三个波段，PNG 也可保存 RGBA。");
    auto& first=getBand(src,ids.front());
    auto type=first.GetRasterDataType();
    const auto nativeNull=sourceNull(first);
    Null nd=nativeNull;
    if(job.scaleToByte) {
        if(job.assignNoData)fail("拉伸展示图会自动将 0 留给无效区，请取消自定义 NoData。");
        type=GDT_Byte;nd=0;
    }else {
        if(!job.dataType.isEmpty()) {
            if(!QStringList{"Byte","UInt16","Int16","UInt32","Int32","Float32","Float64"}.contains(job.dataType))
                fail("请选择有效的输出像元类型。");
            type=GDALGetDataTypeByName(job.dataType.toLatin1());
        }
        if(job.assignNoData) {
            if(!std::isfinite(job.noData))fail("请输入有限的 NoData 值。");
            nd=job.noData;
        }
        validateNull(nd,type);
    }
    bool rewrite=job.scaleToByte || (job.assignNoData && !job.tagNoDataOnly);
    for(int id:ids) {
        auto& band=getBand(src,id);
        if(!job.scaleToByte && type!=band.GetRasterDataType()) {
            if(job.dataType.isEmpty())fail("波段类型不一致。请先指定统一的输出类型。");
            rewrite=true;
        }
        if(!job.scaleToByte && !job.assignNoData && !sameNull(nd,sourceNull(band)))
            fail("波段的 NoData 不同。请勾选替换无效值并指定统一的值。");
        if(!job.scaleToByte && !job.assignNoData &&
           !(band.GetMaskFlags()&(GMF_ALL_VALID|GMF_NODATA)) &&
           (fmt=="AAIGrid"||fmt=="ENVI"||fmt=="HFA"||fmt=="JP2OpenJPEG"))
            fail("原图包含额外的有效区掩膜。请使用「替换无效值」写入统一 NoData，或保留为 GeoTIFF。");
    }
    if(job.tagNoDataOnly && job.assignNoData && rewrite)
        fail("仅指定标记时请保留原始像元类型。更改类型时请使用替换无效值。");
    QStringList args{"-of",fmt};
    if(fmt=="GTiff")args<<"-co"<<"TILED=YES"<<"-co"<<"COMPRESS=DEFLATE"<<"-co"<<"BIGTIFF=IF_SAFER";
    else if(fmt=="COG")args<<"-co"<<"COMPRESS=DEFLATE"<<"-co"<<"BIGTIFF=IF_SAFER";
    else if(fmt=="ENVI") {
        if(!QStringList{"BSQ","BIL","BIP"}.contains(job.interleave))fail("波段排列方式无效。");
        args<<"-co"<<("INTERLEAVE="+job.interleave);
    }else if(fmt=="PNG"||fmt=="JPEG") {
        if(type!=GDT_Byte && !(fmt=="PNG"&&type==GDT_UInt16))
            fail("JPEG 需要 8 位数据，PNG 支持 8 位或无符号 16 位数据。可勾选「拉伸至 8 位」或改用 GeoTIFF。");
        if(Grid(src).hasTransform)args<<"-co"<<"WORLDFILE=YES";
    }else if(fmt=="JP2OpenJPEG") {
        if(type!=GDT_Byte && type!=GDT_UInt16 && type!=GDT_Int16)
            fail("无损 JPEG 2000 导出支持 Byte、UInt16 或 Int16，请更换像元类型或改用 GeoTIFF。");
        args<<"-co"<<"REVERSIBLE=YES"<<"-co"<<"QUALITY=100"<<"-co"<<"YCC=NO";
    }else if(fmt=="AAIGrid") {
        Grid grid(src);
        if(grid.gt[2]!=0||grid.gt[4]!=0||grid.gt[1]<=0||grid.gt[5]>=0)
            fail("ASCII Grid 要求栅格正北朝上，请先重投影。");
        if(type==GDT_Float64||type==GDT_UInt32||GDALGetDataTypeSizeBytes(type)>4)
            fail("ASCII Grid 回读可能损失精度。请显式选择 Float32 或 Int32，或改用 GeoTIFF。");
    }
    if(job.assignNoData && job.tagNoDataOnly)args<<"-a_nodata"<<number(job.noData);
    std::optional<QTemporaryDir> temp;
    Dataset prepared;
    if(rewrite) {
        temp.emplace(QFileInfo(path).absolutePath()+"/recode-XXXXXX");
        if(!temp->isValid())fail("无法创建临时工作目录。");
        prepared=recode(src,sourcePath,temp->filePath("values.tif"),ids,type,nd,job.scaleToByte);
    }else for(int id:ids)args<<"-b"<<QString::number(id);
    auto result=translate(prepared?*prepared:src,path,args);
    if(result->GetRasterCount()!=ids.size() || result->GetRasterXSize()!=src.GetRasterXSize() ||
       result->GetRasterYSize()!=src.GetRasterYSize())fail("输出波段数或宽高与选择不一致，已取消。");
    if(fmt!="AAIGrid" && getBand(*result,1).GetRasterDataType()!=type)
        fail("输出格式不支持选定的像元类型，请使用 GeoTIFF。");
    return result;
}
} // namespace mygis::raster_detail
