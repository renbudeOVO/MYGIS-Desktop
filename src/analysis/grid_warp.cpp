#include "analysis/raster_internal.h"
#include "core/geo.h"
#include <gdal_alg.h>
#include <gdal_utils.h>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QStorageInfo>
#include <optional>

namespace mygis::raster_detail {
namespace {
const QStringList tiled{"-co","TILED=YES","-co","COMPRESS=DEFLATE","-co","BIGTIFF=IF_SAFER"};

bool sameNoData(Band& ref,Band& band) {
    int a=0,b=0;
    const double x=ref.GetNoDataValue(&a),y=band.GetNoDataValue(&b);
    return a==b && (!a || x==y || (std::isnan(x)&&std::isnan(y)));
}

bool sameNames(char** a,char** b) {
    const int n=CSLCount(a);
    if(n!=CSLCount(b))return false;
    for(int i=0;i<n;++i)if(QByteArray(a[i])!=b[i])return false;
    return true;
}

void checkInputs(GDALDataset& source,GDALDataset& part,const RasterJob& job,int index) {
    if(!part.GetSpatialRef() || !Grid(part).hasTransform)
        fail("影像缺少像元定位或坐标系，请先进行影像配准。");
    const int n=source.GetRasterCount();
    if(n!=part.GetRasterCount()) fail("镶嵌前请统一各影像的波段数量和顺序。");
    for(int i=1;i<=n;++i) {
        auto& ref=getBand(source,i);
        auto& band=getBand(part,i);
        const auto role=band.GetColorInterpretation();
        if(role==GCI_AlphaBand && (i!=n||n==1))
            fail("请将透明通道放在所有数据波段之后，再进行变换。");
        auto type=band.GetRasterDataType();
        if(type!=getBand(source,1).GetRasterDataType())fail("请先通过格式转换统一各波段的数据类型。");
        if(type==GDT_UInt64||type==GDT_Int64)
            fail("空间变换可能使 64 位整数丢失精度。请先检查数值范围并另存为适合的类型。");
        if(role!=GCI_AlphaBand&&!sameNoData(getBand(source,1),band))
            fail("各波段的无效值不同。请先用格式转换统一 NoData，以免把真实数据误判为空白。");
        auto* palette=band.GetColorTable();
        if((palette||band.GetCategoryNames()||band.GetDefaultRAT())&&job.resampling!="near"&&job.resampling!="mode")
            fail("分类影像只适合用最近邻或众数重采样。");
        if(index==0)continue;
        QString where=QString("第 %1 幅影像的第 %2 波段").arg(index).arg(i);
        if(band.GetScale()!=ref.GetScale() || band.GetOffset()!=ref.GetOffset() ||
           QByteArray(band.GetUnitType())!=ref.GetUnitType())
            fail(where+"与第一幅的定标参数或单位不同，请先进行波段定标并统一单位。");
        if(role!=ref.GetColorInterpretation() ||
           (!!palette!=!!ref.GetColorTable()) || (palette&&!palette->IsSame(ref.GetColorTable())) ||
           !sameNames(band.GetCategoryNames(),ref.GetCategoryNames()))
            fail(where+"与第一幅的通道含义、颜色表或分类名称不同，请先统一。");
    }
}

// Reject implausible grids before GDAL allocates a tile index or creates a TIFF.
// The disk estimate is intentionally loose as the output is compressed.
void checkGrid(double width,double height,GDALDataset& first,const QString& path) {
    const auto bytes=double(first.GetRasterCount())*GDALGetDataTypeSizeBytes(getBand(first,1).GetRasterDataType());
    if(!(width>0&&height>0&&width<INT_MAX&&height<INT_MAX) ||
       width*height*bytes>double(std::numeric_limits<qint64>::max()))
        fail("目标网格过大，请增大像元大小，并确认所填值使用的是度还是米。");
    const QStorageInfo disk(QFileInfo(path).absolutePath());
    if(disk.isValid()&&disk.bytesAvailable()>0&&width*height*bytes>disk.bytesAvailable()*16.)
        fail(QString("未压缩时约需 %1 GB，远超目标磁盘余量。请先裁剪或增大像元大小。")
             .arg(width*height*bytes/1e9,0,'g',5));
}

void describe(GDALDataset& source,GDALDataset& out) {
    if(out.GetRasterCount()!=source.GetRasterCount())fail("空间变换使波段数量发生变化。");
    // MYGIS_ANALYSIS describes the exact source pixels, not the new grid.
    if(out.GetMetadataItem("MYGIS_ANALYSIS"))out.SetMetadataItem("MYGIS_ANALYSIS",nullptr);
    for(int i=1;i<=source.GetRasterCount();++i) {
        auto& from=getBand(source,i);auto& to=getBand(out,i);
        to.SetDescription(from.GetDescription());
        int present=0;double v=from.GetScale(&present);
        if(present)check(to.SetScale(v),"保存波段比例失败。");
        v=from.GetOffset(&present);
        if(present)check(to.SetOffset(v),"保存波段偏移失败。");
        if(*from.GetUnitType())check(to.SetUnitType(from.GetUnitType()),"保存波段单位失败。");
        if(auto* types=from.GetCategoryNames())check(to.SetCategoryNames(types),"保存分类名称失败。");
        if(auto* table=from.GetColorTable();table&&!to.GetColorTable())
            check(to.SetColorTable(table),"保存分类颜色表失败。");
    }
}

// Carry coverage through the warp separately from the pixel samples. A synthetic
// alpha band is converted into a GeoTIFF mask, so it never becomes a data band.
Dataset warpGrid(GDALDataset& source,std::vector<GDALDatasetH> handles,const QString& path,QStringList args) {
    const int count=source.GetRasterCount();
    int hasND=0;getBand(source,1).GetNoDataValue(&hasND);
    const bool alpha=getBand(source,count).GetColorInterpretation()==GCI_AlphaBand;
    const bool synthetic=!alpha&&!hasND;
    if(alpha)args<<"-srcalpha";
    if(alpha||synthetic)args<<"-dstalpha";
    args<<"-wo"<<"UNIFIED_SRC_NODATA=PARTIAL"<<"-et"<<"0"<<"-ovr"<<"NONE"<<"-setci";
    QTemporaryDir scratch(QFileInfo(path).absolutePath()+"/grid-XXXXXX");
    if(!scratch.isValid())fail("无法创建临时栅格目录。");
    // GDALWarp gives NoData priority over an explicit dataset mask. When
    // both exist, encode masked samples as the existing per-band sentinel
    // before interpolation. The originals remain open read-only.
    std::vector<Dataset> normalized;
    for(auto& handle:handles) {
        auto& part=*GDALDataset::FromHandle(handle);
        auto& band=getBand(part,1);
        const int flags=band.GetMaskFlags();
        if(flags&(GMF_ALL_VALID|GMF_NODATA|GMF_ALPHA))continue;
        if(!(flags&GMF_PER_DATASET)&&!hasND)
            fail("各波段有独立掩膜。请先使用格式转换把空白区替换为共同的 NoData。");
        if(!hasND&&!alpha)continue;
        const auto temp=scratch.filePath(QString("masked%1.tif").arg(normalized.size()));
        auto fixed=translate(part,temp,QStringList{"-of","GTiff","-mask","none"}+tiled);
        forTiles(part,[&](Tile t) {
            for(int k=1;k<=count;++k) {
                auto& b=getBand(part,k);
                auto raw=values(b,t);
                int has=0;
                double fill=b.GetNoDataValue(&has);
                if(!has||b.GetColorInterpretation()==GCI_AlphaBand)fill=0.;
                for(auto& v:raw)if(!std::isfinite(v))v=fill;
                check(getBand(*fixed,k).RasterIO(GF_Write,t.x,t.y,t.w,t.h,raw.data(),t.w,t.h,GDT_Float64,0,0),
                      "合并有效区和 NoData 失败。");
            }
        });
        handle=fixed.get();
        normalized.push_back(std::move(fixed));
    }
    const QString dest=synthetic?scratch.filePath("coverage.tif"):path;
    auto options=arguments(args+tiled);
    std::unique_ptr<GDALWarpAppOptions,decltype(&GDALWarpAppOptionsFree)> opt(
        GDALWarpAppOptionsNew(options.List(),nullptr),GDALWarpAppOptionsFree);
    if(!opt)fail("网格变换参数有误。",true);
    GDALWarpAppOptionsSetProgress(opt.get(),reportGdal,nullptr);
    Dataset out(GDALDataset::FromHandle(GDALWarp(dest.toUtf8(),nullptr,int(handles.size()),handles.data(),opt.get(),nullptr)));
    if(!out)fail("网格变换失败，请检查坐标系、影像范围和磁盘余量。",true);
    if(synthetic) {
        if(out->GetRasterCount()!=count+1)fail("缺少用于区分有效像元的覆盖信息。");
        QStringList save{"-of","GTiff","-mask",QString::number(count+1)};
        for(int i=1;i<=count;++i)save<<"-b"<<QString::number(i);
        progress(0,"写入有效区掩膜");
        auto image=translate(*out,path,save+tiled);
        check(out->Close(),"关闭覆盖栅格失败。");
        out=std::move(image);
        if(!(getBand(*out,1).GetMaskFlags()&GMF_PER_DATASET))fail("无法保留有效区掩膜。");
    }
    describe(source,*out);
    return out;
}
} // namespace


Dataset mosaic(GDALDataset& first,const QString& path,const RasterJob& job) {
    if(job.paths.size()<2)fail("镶嵌需要至少两幅影像。");
    checkInputs(first,first,job,0);
    std::vector<RasterInput> inputs;
    std::vector<GDALDatasetH> handles;
    const auto goal=asWkt(*first.GetSpatialRef());
    const Grid grid(first);
    const double dx=job.resolution>0?job.resolution:std::hypot(grid.gt[1],grid.gt[4]);
    const double dy=job.resolution>0?job.resolution:std::hypot(grid.gt[2],grid.gt[5]);
    QRectF extent;
    for (int j=0;j<job.paths.size();++j) {
        progress();
        RasterInput ds(job.paths.at(j),job.inputCrs.value(j));
        checkInputs(first,*ds,job,j+1);
        const QRectF area=Grid(*ds).bounds(ds->GetRasterXSize(),ds->GetRasterYSize());
        extent=extent.united(Transform(asWkt(*ds->GetSpatialRef()),goal)(area));
        handles.push_back(ds.get());
        inputs.push_back(std::move(ds));
    }
    // Extend the reference grid by whole rows and columns on all sides.
    const double x0=std::floor((extent.left()-grid.gt[0])/dx+1e-8);
    const double x1=std::ceil((extent.right()-grid.gt[0])/dx-1e-8);
    const double y0=std::floor((extent.top()-grid.gt[3])/dy+1e-8);
    const double y1=std::ceil((extent.bottom()-grid.gt[3])/dy-1e-8);
    checkGrid(x1-x0,y1-y0,first,path);
    QStringList args{"-of","GTiff","-r",job.resampling,"-t_srs",goal};
    args+=extentArgs({grid.gt[0]+x0*dx,grid.gt[3]+y0*dy,(x1-x0)*dx,(y1-y0)*dy});
    args<<"-ts"<<QString::number(int(x1-x0))<<QString::number(int(y1-y0));
    return warpGrid(first,std::move(handles),path,args);
}
namespace {
struct PixelWindow { int x,y,w,h; };
PixelWindow snapped(GDALDataset& src,const QRectF& region) {
    const auto grid=Grid(src);
    const auto area=region.intersected(grid.bounds(src.GetRasterXSize(),src.GetRasterYSize()));
    if(!validRect(area))fail("裁剪范围与栅格没有交集。");
    double left=src.GetRasterXSize(),top=src.GetRasterYSize(),right=0,bottom=0;
    for(auto x:{area.left(),area.right()})for(auto y:{area.top(),area.bottom()}) {
        double c=0,r=0;
        GDALApplyGeoTransform(grid.inverse,x,y,&c,&r);
        left=std::min(left,c);top=std::min(top,r);
        right=std::max(right,c);bottom=std::max(bottom,r);
    }
    int x0=int(std::floor(std::max(0.,left)+1e-8)),y0=int(std::floor(std::max(0.,top)+1e-8));
    int x1=int(std::ceil(std::min(double(src.GetRasterXSize()),right)-1e-8));
    int y1=int(std::ceil(std::min(double(src.GetRasterYSize()),bottom)-1e-8));
    if(x1<=x0||y1<=y0)fail("裁剪范围未覆盖栅格。");
    return {x0,y0,x1-x0,y1-y0};
}

// Rasterize the cutline in the exact pixel grid. Supplying a cutline to a
// warp can hide the source dataset mask and resurrect invalid observations.
Dataset crop(GDALDataset& src,const QString& path,const RasterJob& job) {
    VectorData cut;
    const auto& sr=*src.GetSpatialRef();
    QRectF area;
    if(job.op=="mask") {
        if(job.mask.features.isEmpty()||job.mask.crs.isEmpty())fail("请选择带坐标系的面图层。");
        cut=project(job.mask,sr);
        area=extentOf(cut);
    }else {
        area=job.extent;
        if(!job.extentCrs.isEmpty())area=Transform(job.extentCrs,asWkt(sr))(area);
        Grid original(src);
        if(original.gt[2]!=0||original.gt[4]!=0) {
            OGRLinearRing ring;
            for(auto p:{area.topLeft(),area.topRight(),area.bottomRight(),area.bottomLeft(),area.topLeft()})
                ring.addPoint(p.x(),p.y());
            auto shape=std::make_unique<OGRPolygon>();shape->addRing(&ring);
            cut.features.append({owned(shape.release()),{},0});
        }
    }
    const auto w=snapped(src,area);
    QStringList args{"-of","GTiff","-srcwin",QString::number(w.x),QString::number(w.y),
        QString::number(w.w),QString::number(w.h)};
    if(cut.features.isEmpty()) {
        auto out=translate(src,path,args+tiled);
        describe(src,*out);
        return out;
    }
    std::vector<OGRGeometryH> shapes;
    for(const auto& f:cut.features) {
        progress();
        if(!present(f.geom)||f.geom->getDimension()!=2||!f.geom->IsValid())
            fail("遮罩必须为有效的面，请先检查或修复几何。");
        shapes.push_back(OGRGeometry::ToHandle(f.geom.get()));
    }
    QTemporaryDir scratch(QFileInfo(path).absolutePath()+"/cut-XXXXXX");
    if(!scratch.isValid())fail("无法创建裁剪临时目录。");
    auto out=translate(src,path,args+QStringList{"-mask","none"}+tiled);
    describe(src,*out);
    Grid grid(*out);
    auto opts=arguments({"TILED=YES","COMPRESS=DEFLATE","BIGTIFF=IF_SAFER","SPARSE_OK=YES"});
    Dataset covered(out->GetDriver()->Create(scratch.filePath("area.tif").toUtf8(),w.w,w.h,1,GDT_Byte,opts.List()));
    if(!covered)fail("创建临时裁剪掩膜失败。",true);
    check(covered->SetGeoTransform(grid.gt),"保存裁剪范围失败。");
    check(covered->SetSpatialRef(&sr),"保存遮罩投影失败。");
    std::vector<double> ones(shapes.size(),255.);
    int index=1;
    check(GDALRasterizeGeometries(covered.get(),1,&index,int(shapes.size()),shapes.data(),nullptr,nullptr,
        ones.data(),nullptr,reportGdal,nullptr),"生成边界掩膜失败。");
    auto& first=getBand(src,1);
    int nd=0;first.GetNoDataValue(&nd);
    auto flags=first.GetMaskFlags();
    const bool explicitMask=(flags&(GMF_ALL_VALID|GMF_NODATA|GMF_ALPHA))==0;
    const bool hasAlpha=getBand(src,src.GetRasterCount()).GetColorInterpretation()==GCI_AlphaBand;
    const bool writeMask=explicitMask||(!nd&&!hasAlpha);
    if(writeMask)check(out->CreateMaskBand(GMF_PER_DATASET),"写入有效区失败。");
    double visited=0;
    bool overlap=false;
    forTiles(*out,[&](Tile t){
        std::vector<GByte> valid(size_t(t.w)*t.h);
        check(getBand(*covered,1).RasterIO(GF_Read,t.x,t.y,t.w,t.h,valid.data(),t.w,t.h,GDT_Byte,0,0),"读取遮罩失败。");
        if(!overlap)overlap=std::any_of(valid.begin(),valid.end(),[](GByte v){return v!=0;});
        if(explicitMask) {
            std::vector<GByte> input(valid.size());
            auto* mask=first.GetMaskBand();
            if(!mask)fail("影像的有效区掩膜缺失。");
            check(mask->RasterIO(GF_Read,t.x+w.x,t.y+w.y,t.w,t.h,input.data(),t.w,t.h,GDT_Byte,0,0),
                  "读取原始有效区失败。");
            for(size_t k=0;k<input.size();++k)if(!input[k])valid[k]=0;
        }
        if(writeMask) {
            auto* mask=getBand(*out,1).GetMaskBand();
            if(!mask)fail("无法创建有效区。");
            check(mask->RasterIO(GF_Write,t.x,t.y,t.w,t.h,valid.data(),t.w,t.h,GDT_Byte,0,0),"写入裁剪掩膜失败。");
        }
        // Blank excluded samples too, including in software that ignores the mask.
        if(std::find(valid.begin(),valid.end(),GByte(0))!=valid.end()) {
            std::vector<double> values(valid.size());
            for(int i=1;i<=out->GetRasterCount();++i) {
                auto& band=getBand(*out,i);
                int hasND=0;double fill=band.GetNoDataValue(&hasND);
                if(!hasND||band.GetColorInterpretation()==GCI_AlphaBand)fill=0;
                check(band.RasterIO(GF_Read,t.x,t.y,t.w,t.h,values.data(),t.w,t.h,GDT_Float64,0,0),"读取裁剪像元失败。");
                for(size_t k=0;k<valid.size();++k)if(!valid[k])values[k]=fill;
                check(band.RasterIO(GF_Write,t.x,t.y,t.w,t.h,values.data(),t.w,t.h,GDT_Float64,0,0),"写入裁剪像元失败。");
            }
        }
        visited+=valid.size();
        progress(visited/(double(w.w)*w.h),"保留裁剪面内的原始有效像元");
    });
    if(!overlap)fail("裁剪面没有覆盖任何像元中心。请检查范围、投影或分辨率。");
    return out;
}
} // namespace

Dataset spatial(GDALDataset& src,const QString& path, const RasterJob& job) {
    checkInputs(src,src,job,0);
    if(job.op=="clip"||job.op=="mask")return crop(src,path,job);
    QStringList args{"-of","GTiff","-r",job.resampling};
    if(job.op=="align") {
        RasterInput ref(job.otherPath,job.otherCrs);
        auto grid=Grid(*ref);
        if (!ref->GetSpatialRef() || grid.gt[2]!=0 || grid.gt[4]!=0 || grid.gt[1]<=0 || grid.gt[5]>=0)
            fail("参考栅格应具有投影信息且正北朝上。");
        checkGrid(ref->GetRasterXSize(),ref->GetRasterYSize(),src,path);
        args<<"-t_srs";
        args<<asWkt(*ref->GetSpatialRef());
        args+=extentArgs(grid.bounds(ref->GetRasterXSize(),ref->GetRasterYSize()));
        args<<"-ts"<<QString::number(ref->GetRasterXSize())<<QString::number(ref->GetRasterYSize());
    } else if (job.op=="reproject") {
        args<<"-t_srs"<<asWkt(parseCrs(job.targetCrs));
    } else if (job.op=="resample") {
        if (!(job.resolution>0 && std::isfinite(job.resolution))) fail("像元大小必须大于 0。");
        auto bounds=Grid(src).bounds(src.GetRasterXSize(),src.GetRasterYSize());
        checkGrid(std::ceil(bounds.width()/job.resolution),std::ceil(bounds.height()/job.resolution),src,path);
        args<<"-tr"<<number(job.resolution)<<number(job.resolution);
    } else fail("未知的空间变换。");
    return warpGrid(src,{&src},path,args);
}

} // namespace mygis::raster_detail
