#include "analysis/raster_internal.h"
#include "analysis/vector.h"
#include "core/geo.h"
#include <gdal_utils.h>
#include <QFileInfo>
#include <QMap>
#include <numbers>
#include <QTemporaryDir>
#include <QJsonDocument>

namespace mygis {
double heightToMetres(const QString& unit,const QString& choice) {
    const auto value=(choice=="auto"?unit:choice).trimmed().toLower();
    if(value.isEmpty()||QStringList{"m","metre","meter","metres","meters","米"}.contains(value))return 1;
    if(QStringList{"ft","foot","feet","international foot","英尺"}.contains(value))return .3048;
    if(QStringList{"us-ft","ftus","us survey foot","ft_us","foot_us","us_survey_foot"}.contains(value))
        return 1200./3937.;
    if(value=="cm")return .01;
    if(value=="mm")return .001;
    if(value=="km")return 1000.;
    problem("无法识别高程单位「"+unit+"」。请核对数据并指定高度单位。");
}

namespace raster_detail {
// Some GDAL algorithms only inspect a band's NoData marker. Give them a
// calibrated single-band image with a finite marker for every kind of gap.
Dataset numericCopy(GDALDataset& ds,int id,const QString& path,bool calibrate,double multiplier) {
    auto& band=getBand(ds,id);
    if(band.GetColorInterpretation()==GCI_AlphaBand)fail("无法用透明通道计算连续数据。");
    if(band.GetRasterDataType()==GDT_Int64||band.GetRasterDataType()==GDT_UInt64)
        fail("64 位整数像元有丢失精度的风险，请先确认数值范围并转换类型。");
    const auto scale=calibrate?band.GetScale():1.;
    const auto offset=calibrate?band.GetOffset():0.;
    if(!std::isfinite(scale)||!std::isfinite(offset)||!std::isfinite(multiplier)||scale==0||multiplier<=0)
        fail("高程定标或单位换算参数无效。");
    auto opts=arguments({"TILED=YES","COMPRESS=DEFLATE","PREDICTOR=3","BIGTIFF=IF_SAFER"});
    auto* driver=GetGDALDriverManager()->GetDriverByName("GTiff");
    Dataset dst(driver->Create(path.toUtf8(),ds.GetRasterXSize(),ds.GetRasterYSize(),1,GDT_Float64,opts.List()));
    if(!dst)fail("无法生成用于计算的临时副本，请检查磁盘余量。",true);
    Grid grid(ds);
    if(grid.hasTransform)check(dst->SetGeoTransform(grid.gt),"保存临时定位失败。");
    if(ds.GetSpatialRef())check(dst->SetSpatialRef(ds.GetSpatialRef()),"保存临时投影失败。");
    auto& out=getBand(*dst,1);
    check(out.SetNoDataValue(emptySample),"记录临时空白值失败。");
    qint64 count=0;
    double done=0;
    forTiles(ds,[&](Tile tile){
        auto raw=values(band,tile);
        for(auto& v:raw) {
            if(!std::isfinite(v)){v=emptySample;continue;}
            v=(v*scale+offset)*multiplier;
            if(!std::isfinite(v)||v==emptySample)fail("无法表示换算后的数值，请核对源数据及定标参数。");
            ++count;
        }
        check(out.RasterIO(GF_Write,tile.x,tile.y,tile.w,tile.h,raw.data(),tile.w,tile.h,GDT_Float64,0,0),
              "写入临时计算数据失败。");
        done+=raw.size();
        progress(done/(double(ds.GetRasterXSize())*ds.GetRasterYSize()),"核对有效区和定标参数");
    });
    if(!count)fail("所选波段没有有效像元。");
    check(dst->FlushCache(),"临时数据写入失败。");
    return dst;
}

namespace {
OGRSpatialReference workingReference(GDALDataset& src,const Grid& grid) {
    if(!src.GetSpatialRef()||!grid.hasTransform)fail("地形分析需要带坐标系且已定位的高程影像。");
    auto source=parseCrs(asWkt(*src.GetSpatialRef()));
    const char* code=source.GetAuthorityCode(nullptr);
    if(source.IsProjected()&&(!code||QByteArray(code)!="3857")&&std::abs(source.GetLinearUnits()-1.)<1e-8)
        return source;
    // Geographic, Web Mercator and non-metric files use a local grid.
    auto footprint=Transform(source,parseCrs("4326"))(grid.bounds(src.GetRasterXSize(),src.GetRasterYSize()));
    VectorData corners;
    corners.crs="4326";
    for(auto xy:{footprint.topLeft(),footprint.bottomRight()})
        corners.features.append({owned(new OGRPoint(xy.x(),xy.y())),{},-1});
    return metricCrs(corners);
}

// Horn's 3 x 3 derivative, computed in double precision after calibration.
// For an edge use the surviving one-sided derivative. Never cross a missing
// central sample. A flat cell has zero slope and no defined aspect.
Dataset gradient(GDALDataset& src,const QString& path,const RasterJob& job) {
    const int width=src.GetRasterXSize(),height=src.GetRasterYSize();
    if(width<2||height<2)fail("坡度和坡向需要至少两行两列高程。");
    auto opts=arguments({"TILED=YES","COMPRESS=DEFLATE","PREDICTOR=3","BIGTIFF=IF_SAFER"});
    Dataset dst(GetGDALDriverManager()->GetDriverByName("GTiff")->Create(path.toUtf8(),width,height,1,GDT_Float32,opts.List()));
    if(!dst)fail("无法创建地形输出。",true);
    Grid grid(src);
    check(dst->SetGeoTransform(grid.gt),"地形定位写入失败。");
    check(dst->SetSpatialRef(src.GetSpatialRef()),"地形坐标写入失败。");
    auto& out=getBand(*dst,1);
    check(out.SetNoDataValue(-9999),"标记地形无效像元失败。");
    const bool aspect=job.op=="aspect";
    const double radiansToDegrees=180/std::numbers::pi;
    double done=0;
    forTiles(src,[&](Tile t) {
        const int x0=std::max(t.x-1,0),y0=std::max(t.y-1,0);
        const int x1=std::min(t.x+t.w+1,width),y1=std::min(t.y+t.h+1,height);
        const auto data=values(getBand(src,1),{x0,y0,x1-x0,y1-y0});
        std::vector<float> result(size_t(t.w)*t.h,-9999.f);
        auto z=[&](int x,int y){
            return x>=x0&&x<x1&&y>=y0&&y<y1?data[size_t(y-y0)*(x1-x0)+x-x0]:missing;
        };
        for(int y=t.y;y<t.y+t.h;++y)for(int x=t.x;x<t.x+t.w;++x) {
            if(!std::isfinite(z(x,y)))continue;
            auto derivative=[&](int dx,int dy){
                double sum=0,weight=0;
                for(int k=-1;k<=1;++k) {
                    const int cx=x+k*dy,cy=y+k*dx;
                    const auto centre=z(cx,cy);
                    if(!std::isfinite(centre))continue;
                    const auto a=z(cx-dx,cy-dy),b=z(cx+dx,cy+dy);
                    if(!std::isfinite(a)&&!std::isfinite(b))continue;
                    const int w=k==0?2:1;
                    sum+=w*(!std::isfinite(a)?b-centre:!std::isfinite(b)?centre-a:(b-a)*.5);
                    weight+=w;
                }
                return weight?sum/weight:missing;
            };
            const double dx=derivative(1,0)/grid.gt[1],south=derivative(0,1)/-grid.gt[5];
            if(!std::isfinite(dx)||!std::isfinite(south))continue;
            double value;
            if(aspect){
                if(dx==0&&south==0)continue;
                value=std::atan2(-dx,south)*radiansToDegrees;
                if(value<0)value+=360;
                if(float(value)>=360)value=0;
            } else {
                double grade=std::hypot(dx,south);
                value=job.percentSlope?grade*100:std::atan(grade)*radiansToDegrees;
            }
            if(!std::isfinite(float(value)))fail("地形结果无法表示，请核对高程和像元单位。");
            result[size_t(y-t.y)*t.w+x-t.x]=float(value);
        }
        check(out.RasterIO(GF_Write,t.x,t.y,t.w,t.h,result.data(),t.w,t.h,GDT_Float32,0,0),"地形结果写入失败。");
        done+=result.size();
        progress(done/(double(width)*height),aspect?"计算坡向":"计算坡度");
    });
    return dst;
}
}

Dataset terrain(GDALDataset& ds,const QString& path,const RasterJob& job) {
    const Grid sourceGrid(ds);
    auto target=workingReference(ds,sourceGrid);
    const bool rectify=sourceGrid.gt[2]!=0||sourceGrid.gt[4]!=0||sourceGrid.gt[1]<=0||sourceGrid.gt[5]>=0||
                       !sameCrs(asWkt(*ds.GetSpatialRef()),asWkt(target));
    auto& band=getBand(ds,job.band);
    auto unit=QString::fromUtf8(band.GetUnitType());
    const double factor=heightToMetres(unit,job.heightUnit);
    if(band.GetColorTable()||band.GetCategoryNames())fail("请选择连续高程影像，分类编号不能代表高度。");
    if(job.op=="hillshade"&&(!(job.azimuth>=0&&job.azimuth<=360&&job.altitude>0&&job.altitude<90)
                             ||!(job.exaggeration>0&&job.exaggeration<=1000)))
        fail("请核对光源方位角、高度角及垂直夸张倍数。");
    QTemporaryDir temp(QFileInfo(path).absolutePath()+"/terrain-XXXXXX");
    if(!temp.isValid())fail("无法创建地形分析临时目录。");
    auto calibrated=numericCopy(ds,job.band,temp.filePath("height.tif"),true,factor);
    check(getBand(*calibrated,1).SetUnitType("m"),"保存高度单位失败。");
    Dataset flat;
    if(rectify) {
        progress(0,"将高程转换到 "+crsId(asWkt(target))+" 米制网格");
        flat=warp(*calibrated,{},{"-of","VRT","-r","bilinear","-t_srs",asWkt(target),"-et","0",
                                  "-dstnodata",number(emptySample),"-novshift"});
    }
    auto* src=flat?flat.get():calibrated.get();
    Dataset out;
    if(job.op=="slope"||job.op=="aspect") out=gradient(*src,path,job);
    else {
    QStringList args{"-of","GTiff","-b","1","-compute_edges","-co","TILED=YES","-co","COMPRESS=DEFLATE",
                     "-co","BIGTIFF=IF_SAFER"};
    if(job.op=="hillshade")args<<"-s"<<"1";
    if(job.op=="hillshade")args<<"-az"<<number(job.azimuth)<<"-alt"<<number(job.altitude)<<"-z"<<number(job.exaggeration);
    auto options=arguments(args);
    std::unique_ptr<GDALDEMProcessingOptions,decltype(&GDALDEMProcessingOptionsFree)> opt(
        GDALDEMProcessingOptionsNew(options.List(),nullptr),GDALDEMProcessingOptionsFree);
    if(!opt)fail("地形参数无效。",true);
    progress(0,"计算地形");
    GDALDEMProcessingOptionsSetProgress(opt.get(),reportGdal,nullptr);
    out.reset(GDALDataset::FromHandle(GDALDEMProcessing(path.toUtf8(),src,job.op.toUtf8(),nullptr,opt.get(),nullptr)));
    if(!out)fail("地形分析失败，请确认 DEM 单位和有效范围。",true);
    }
    const QString resultUnit=job.op=="slope"?(job.percentSlope?"%":"degree"):
        job.op=="aspect"?"degree":job.op=="hillshade"?"":"m";
    auto& result=getBand(*out,1);
    if(!resultUnit.isEmpty())check(result.SetUnitType(resultUnit.toUtf8()),"保存地形单位失败。");
    const QMap<QString,QString> labels{{"slope","坡度"},{"aspect","坡向"},{"hillshade","山体阴影"},
        {"TRI","崎岖度"},{"TPI","地形位置指数"},{"roughness","粗糙度"}};
    result.SetDescription(labels.value(job.op).toUtf8());
    QJsonObject info{{"method",job.op},{"terrain",true},{"regridded",rectify},
        {"scale",band.GetScale()},{"offset",band.GetOffset()},{"heightFactor",factor},
        {"units",resultUnit},{"label",labels.value(job.op)}};
    if(job.op=="hillshade"){
        info.insert("azimuth",job.azimuth);info.insert("altitude",job.altitude);info.insert("exaggeration",job.exaggeration);
    }
    check(out->SetMetadataItem("MYGIS_ANALYSIS",QJsonDocument(info).toJson(QJsonDocument::Compact)),
          "写入地形计算参数失败。");
    return out;
}
} // namespace raster_detail
} // namespace mygis
