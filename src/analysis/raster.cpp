#include <QJsonDocument>
#include <QJsonArray>
#include "analysis/raster_internal.h"
#include "core/context.h"
#include "core/geo.h"
#include "core/output.h"
#include "core/vector_io.h"
#include <gdal_alg.h>
#include <gdal_pam.h>
#include <ogrsf_frmts.h>
#include <QFileInfo>
#include <QRegularExpression>
#include <numeric>
#include <numbers>
#include <geodesic.h>

#include <cpl_string.h>
#include <gdal_priv.h>
#include <gdal_utils.h>
#include <ogr_spatialref.h>

#include <QCache>
#include <QMap>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QTemporaryDir>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>

namespace mygis {
namespace raster_detail {
[[noreturn]] void fail(QString reason, bool includeGdal) {
    if (stopped()) throw Cancelled();
    if (includeGdal && CPLGetLastErrorType() >= CE_Failure)
        reason += "\n" + QString::fromUtf8(CPLGetLastErrorMsg());
    throw std::runtime_error(reason.toUtf8().constData());
}

void check(CPLErr error, const char* what) {
    if (error != CE_None) fail(QString::fromUtf8(what), true);
}

Dataset openRaster(const QString& path) {
    CPLErrorReset();
    Dataset ds(GDALDataset::Open(path.toUtf8(), GDAL_OF_RASTER | GDAL_OF_READONLY | GDAL_OF_VERBOSE_ERROR));
    if (!ds || ds->GetRasterCount() < 1)
        fail("无法读取栅格波段，请确认文件和格式。\n" + path, true);
    if (auto* pam=dynamic_cast<GDALPamDataset*>(ds.get()))
        pam->SetPamFlags(pam->GetPamFlags() | GPF_NOSAVE);
    return ds;
}

RasterInput::RasterInput(const QString& path,const QString& expected):native(openRaster(path)) {
    double affine[6]{};
    if(native->GetGeoTransform(affine)!=CE_None &&
       native->GetMetadataItem("X_DATASET","GEOLOCATION") && native->GetMetadataItem("Y_DATASET","GEOLOCATION")) {
        // A curvilinear grid cannot be placed on a map with an affine transform.
        // Use an in-memory nearest-neighbour grid and retain the original handle.
        QStringList options{"-of","VRT","-geoloc","-r","near","-t_srs","EPSG:4326","-et","0"};
        int nd=0;
        auto& band=getBand(*native,1);band.GetNoDataValue(&nd);
        if(!nd)options<<"-dstalpha";
        view=warp(*native,{},options);
        geolocated=true;
    }
    if(expected.isEmpty())return;
    const auto* original=get()->GetSpatialRef();
    auto sr=parseCrs(expected);
    if(original && (original->IsProjected()||original->IsGeographic())) {
        if(!sr.IsSame(original))
            fail("影像的源坐标系已更改。请重新加载图层后再分析。");
        return;
    }
    if(!Grid(*native).hasTransform)
        fail("缺少像元定位信息。请先配准影像，再指定坐标系。");
    view=translate(*native,{},{"-of","VRT","-a_srs",asWkt(sr)});
}
RasterInput::RasterInput(const RasterInfo& info):RasterInput(info.path,info.crs) {
    if(info.width!=get()->GetRasterXSize() || info.height!=get()->GetRasterYSize()
            ||info.bands!=get()->GetRasterCount())
        fail("影像尺寸或波段数量已改变。请重新添加图层。");
    const auto grid=Grid(*get());
    if(grid.hasTransform!=info.georeferenced || grid.bounds(info.width,info.height)!=info.bounds ||
       (info.transform.size()==6&&!std::equal(info.transform.cbegin(),info.transform.cend(),grid.gt)))
        fail("影像的空间范围已改变。请重新添加图层。");
}

Band& getBand(GDALDataset& ds, int id) {
    if (id < 1 || id > ds.GetRasterCount())
        fail(QString("波段 %1 不存在。该文件仅有 %2 个波段。").arg(id).arg(ds.GetRasterCount()));
    Band* band = ds.GetRasterBand(id);
    if (!band || GDALDataTypeIsComplex(band->GetRasterDataType()))
        fail("请选择实数栅格波段，复数数据请先提取振幅或相位。");
    return *band;
}

// 统一通过 GDAL 完成数据类型与步长转换，避免 UInt16、浮点数被截断为单字节。
std::vector<double> values(Band& band, Tile tile, int outW, int outH,bool smooth) {
    if (!outW) outW = tile.w;
    if (!outH) outH = tile.h;
    std::vector<double> result(size_t(outW) * outH);
    GDALRasterIOExtraArg extra;
    INIT_RASTERIO_EXTRA_ARG(extra);
    if(smooth)extra.eResampleAlg=GRIORA_Bilinear;
    check(band.RasterIO(GF_Read, tile.x, tile.y, tile.w, tile.h, result.data(),
                        outW, outH, GDT_Float64, 0, 0,&extra), "读取像元失败。");
    int hasNoData = 0;
    double nodata = band.GetNoDataValue(&hasNoData);
    if(hasNoData && band.GetRasterDataType()==GDT_Float32)
        nodata=static_cast<double>(static_cast<float>(nodata));
    const int flags = band.GetMaskFlags();
    std::vector<GByte> mask;
    if (!(flags & GMF_ALL_VALID) && flags != GMF_NODATA) {
        mask.resize(result.size());
        auto* maskBand = band.GetMaskBand();
        if (!maskBand) fail("栅格掩膜不可用。");
        check(maskBand->RasterIO(GF_Read, tile.x, tile.y, tile.w, tile.h, mask.data(),
                                 outW, outH, GDT_Byte, 0, 0), "读取有效区掩膜失败。");
    }
    for (size_t i = 0; i < result.size(); ++i) {
        if (!std::isfinite(result[i]) || (hasNoData && result[i] == nodata)
            || (!mask.empty() && !mask[i])) result[i] = missing;
    }
    return result;
}

QString number(double x) { return QString::number(x, 'g', 17); }

CPLStringList arguments(const QStringList& args) {
    CPLStringList list;
    for (const auto& arg : args) list.AddString(arg.toUtf8().constData());
    return list;
}

Dataset translate(GDALDataset& ds, const QString& output, const QStringList& args) {
    auto list = arguments(args);
    std::unique_ptr<GDALTranslateOptions, decltype(&GDALTranslateOptionsFree)> options(
        GDALTranslateOptionsNew(list.List(), nullptr), GDALTranslateOptionsFree);
    if (!options) fail("栅格转换参数有误。", true);
    GDALTranslateOptionsSetProgress(options.get(),reportGdal,nullptr);
    Dataset result(GDALDataset::FromHandle(GDALTranslate(output.toUtf8(), &ds, options.get(), nullptr)));
    if (!result) fail("栅格转换失败。", true);
    return result;
}

Dataset warp(GDALDataset& ds, const QString& output, const QStringList& args) {
    auto list = arguments(args);
    std::unique_ptr<GDALWarpAppOptions, decltype(&GDALWarpAppOptionsFree)> options(
        GDALWarpAppOptionsNew(list.List(), nullptr), GDALWarpAppOptionsFree);
    if (!options) fail("栅格变换参数有误，请检查坐标系和范围。", true);
    GDALWarpAppOptionsSetProgress(options.get(),reportGdal,nullptr);
    GDALDatasetH source = &ds;
    Dataset result(GDALDataset::FromHandle(
        GDALWarp(output.toUtf8(), nullptr, 1, &source, options.get(), nullptr)));
    if (!result) fail("栅格变换失败，请检查坐标系和范围。", true);
    return result;
}

Dataset localGrid(GDALDataset& ds) {
    // 临时 VRT 为普通图像补充像素坐标，仅在内存中使用。
    return translate(ds, {}, {"-of", "VRT", "-a_ullr", "0", QString::number(ds.GetRasterYSize()),
                              QString::number(ds.GetRasterXSize()), "0"});
}

int bucket(double v, double lo, double hi) {
    if (hi <= lo || v <= lo) return 0;
    if (v >= hi) return 255;
    return std::clamp(int((v - lo) / (hi - lo) * 256.), 0, 255);
}

// 利用全图缩略样本估计 2% 到 98% 的拉伸范围，缩放平移时保持颜色一致。
// 缓存的是小型查找表，不持有数据集、锁文件或整幅波段。
Stretch displayStretch(const QString& path, Band& band, bool equalize, const RasterStyle& style) {
    if (style.stretch=="manual" && !equalize) {
        if (!(style.maximum>style.minimum)) fail("拉伸上限应大于下限。");
        return {style.minimum,style.maximum,{}};
    }
    if (!equalize && style.stretch=="auto" && band.GetRasterDataType() == GDT_Byte) return {};
    static QCache<QString, Stretch> cache(64);
    static QMutex mutex;
    QFileInfo file(path);
    QString key = file.absoluteFilePath() + "|" + QString::number(file.lastModified().toMSecsSinceEpoch())
                + "|" + QString::number(file.size()) + "|" + QString::number(band.GetBand())
                + (equalize ? "|eq" : "|lin")+style.stretch;
    {
        QMutexLocker lock(&mutex);
        if (auto* found = cache.object(key)) return *found;
    }
    int w = band.GetXSize(), h = band.GetYSize();
    auto v = values(band, {0, 0, w, h}, std::min(w, 384), std::min(h, 384));
    v.erase(std::remove_if(v.begin(), v.end(), [](double n) { return !std::isfinite(n); }), v.end());
    Stretch s;
    if (!v.empty()) {
        std::sort(v.begin(), v.end());
        size_t tail = (equalize || style.stretch=="range") ? 0 : v.size() / 50;
        s.low = v[tail];
        s.high = v[v.size() - tail - 1];
        if (s.low == s.high) { s.low = v.front(); s.high = v.back(); }
        if (equalize) {
            for (double n : v) ++s.lut[bucket(n, s.low, s.high)];
            const int first = s.lut.front();
            int sum = 0;
            for (int& n : s.lut) {
                sum += n;
                n = (sum - first) * 255 / std::max(1, int(v.size()) - first);
            }
        }
    }
    QMutexLocker lock(&mutex);
    cache.insert(key, new Stretch(s));
    return s;
}



bool gridEqual(GDALDataset& a,GDALDataset& b) {
    if (a.GetRasterXSize()!=b.GetRasterXSize() || a.GetRasterYSize()!=b.GetRasterYSize()) return false;
    Grid ga(a),gb(b);
    if(ga.hasTransform!=gb.hasTransform) return false;
    double resolution=std::max(std::hypot(ga.gt[1],ga.gt[4]),std::hypot(ga.gt[2],ga.gt[5]));
    for (int i=0;i<6;++i) if (std::abs(ga.gt[i]-gb.gt[i])>resolution*1e-8) return false;
    auto* s=a.GetSpatialRef();auto* t=b.GetSpatialRef();
    return (!s && !t) || (s && t && s->IsSame(t));
}

QStringList extentArgs(const QRectF& bounds) {
    if (!validRect(bounds)) fail("范围无效，请重新选择地图范围。");
    return {"-te",number(bounds.left()),number(bounds.top()),number(bounds.right()),number(bounds.bottom())};
}

QRgb tableColor(GDALColorTable* table,double v,int alpha) {
    GDALColorEntry color{};
    if (!table || v<0 || v>=table->GetColorEntryCount() || !table->GetColorEntryAsRGB(int(v),&color))
        return 0;
    return qRgba(color.c1,color.c2,color.c3,color.c4*alpha/255);
}

QVector<double> atPoint(GDALDataset& ds,const Grid& grid,const QPointF& p,int only) {
    double x=grid.inverse[0]+p.x()*grid.inverse[1]+p.y()*grid.inverse[2];
    double y=grid.inverse[3]+p.x()*grid.inverse[4]+p.y()*grid.inverse[5];
    if (!(x>=0 && y>=0 && x<ds.GetRasterXSize() && y<ds.GetRasterYSize())) return {};
    QVector<double> result;
    Tile tile{int(x),int(y),1,1};
    if (only>0) return {values(getBand(ds,only),tile).front()};
    for (int i=1;i<=ds.GetRasterCount();++i)
        result.append(values(getBand(ds,i),tile).front());
    return result;
}
} // namespace raster_detail
using namespace raster_detail;

QString resolveRasterPath(const QString& path) {
    const QFileInfo fi(path);
    if (fi.suffix().toLower()!="hdr") return path;
    auto stem=fi.dir().absoluteFilePath(fi.completeBaseName());
    for (const QString& suffix: {"",".dat",".img",".bil",".bsq",".bip",".raw",".bin"}) {
        if (QFileInfo(stem+suffix).isFile()) return stem+suffix;
    }
    fail("找到 ENVI 头文件，但没有对应的像元文件。请把 .hdr 和同名 .dat、.img 或无后缀数据放在一起。");
}

QStringList subdatasets(const QString& path) {
    Dataset ds(GDALDataset::Open(path.toUtf8(),GDAL_OF_RASTER|GDAL_OF_READONLY));
    QStringList result;
    if (!ds) return result;
    const auto entries=ds->GetMetadata("SUBDATASETS");
    for (int i=0;entries && entries[i];++i) {
        const auto line=QString::fromUtf8(entries[i]);
        if (line.section('=',0,0).endsWith("_NAME")) result<<line.mid(line.indexOf('=')+1);
    }
    return result;
}

namespace {
struct RasterWarnings {
    explicit RasterWarnings(QStringList& sink) {
        CPLPushErrorHandlerEx(&RasterWarnings::record,&sink);
    }
    static void CPL_STDCALL record(CPLErr severity,CPLErrorNum code,const char* message) {
        if(severity!=CE_Warning) {CPLDefaultErrorHandler(severity,code,message);return;}
        auto* sink=static_cast<QStringList*>(CPLGetErrorHandlerUserData());
        auto text=QString::fromUtf8(message).left(450);
        if(text.contains("axis order",Qt::CaseInsensitive))
            text="地理定位可能异常，文件中的坐标轴顺序与坐标系定义不一致。请核对已知点位置，再叠加或测量。";
        else text="GDAL 提示  "+text;
        if(sink && sink->size()<8&&!sink->contains(text))sink->append(text);
    }
    ~RasterWarnings(){CPLPopErrorHandler();}
};
}

RasterInfo readRaster(const QString& path) {
    RasterInfo info;
    RasterWarnings warnings(info.warnings);
    info.path=resolveRasterPath(path);
    RasterInput ds(info.path);
    info.locationArray=ds.usesLocationArray();
    info.width=ds->GetRasterXSize();info.height=ds->GetRasterYSize();
    info.bands=ds->GetRasterCount();
    info.driver=QString::fromUtf8(ds.source()->GetDriverName());
    if(const char* record=ds.source()->GetMetadataItem("MYGIS_ANALYSIS")) {
        if(std::char_traits<char>::length(record)<=262144)
            info.analysis=QJsonDocument::fromJson(QByteArray(record)).object();
    }
    if(info.analysis.value("outside").toInteger()>0)info.warnings<<QString(
        "原始指数运算有 %1 个结果超出 −1 至 1，已原样保留。请检查负的反射率、无效像元和定标参数。")
        .arg(info.analysis.value("outside").toInteger());
    if (info.width<=0 || info.height<=0) fail("栅格尺寸无效。");
    auto grid=Grid(*ds);
    info.georeferenced=grid.hasTransform;
    for(double value:grid.gt)info.transform<<value;
    info.bounds=grid.bounds(info.width,info.height);
    if (!validRect(info.bounds)) fail("栅格范围无效，请检查地理配准。");
    info.pixelWidth=std::hypot(grid.gt[1],grid.gt[4]);
    info.pixelHeight=std::hypot(grid.gt[2],grid.gt[5]);
    if (const auto* sr=ds->GetSpatialRef();sr && !sr->IsEmpty() && (sr->IsGeographic()||sr->IsProjected()) && grid.hasTransform)
        info.crs=asWkt(*sr);
    for(int i=1;i<=info.bands;++i) {
        auto& band=getBand(*ds,i);
        QString desc=QString::fromUtf8(band.GetDescription());
        info.units<<QString::fromUtf8(band.GetUnitType());
        info.bandNames << (desc.isEmpty()?QString("波段 %1").arg(i):desc);
        int ok=0;
        const auto nodata=band.GetNoDataValue(&ok);
        info.noData << (ok?nodata:missing);
        const double scale=band.GetScale(&ok);
        info.scales << (ok?scale:1.);
        const double offset=band.GetOffset(&ok);
        info.offsets << (ok?offset:0.);
        if (band.GetColorTable() || band.GetCategoryNames() || band.GetDefaultRAT()) info.categorical=true;
        QString type=QString::fromUtf8(GDALGetDataTypeName(band.GetRasterDataType()));
        if (i==1) info.type=type;
        else if(info.type!=type) info.type="混合";
    }
    return info;
}

bool sameGrid(const RasterInfo& a, const RasterInfo& b) {
    return gridEqual(*RasterInput(a),*RasterInput(b));
}

QVector<double> sampleRaster(const RasterInfo& info,const QPointF& p) {
    RasterInput ds(info);
    return atPoint(*ds,Grid(*ds),p);
}

QVector<QPair<QString,QString>> rasterRamps(){
    return {{"marine","深海到浅滩"},{"land","分层设色 · 高程"},{"alpine","山野 · 松林雪线"},
            {"clay","暖砂 · 峡谷"},{"mist","雾蓝 · 冰川"},{"stone","石墨 · 素色"},{"forest","植被 · 棕到绿"},
            {"thermal","热力 · 橙红"},{"ink","蓝白红 · 差异"},{"cyclic","坡向 · 环形"},{"water","水深 · 蓝"}};
}

QVector<QRgb> colorTable(const QString& name,bool reverse){
    static const QMap<QString,QVector<QRgb>> stops{
        {"alpine",{0xff275a54,0xff447865,0xff79a17c,0xffadbe85,0xffd6ca96,0xffc7a07b,0xff9e7966,0xffc3b3a1,0xfffaf9f2}},
        {"clay",{0xff59322d,0xff9c4e3a,0xffce784d,0xffebb579,0xfff4d8a6,0xfffbf2d9}},
        {"mist",{0xff163a55,0xff2d6584,0xff528ca4,0xff81b5c7,0xffc3dce0,0xfff6f9fa}},
        {"stone",{0xff9da9a5,0xffb7bfb9,0xffd3d6cd,0xffece9df,0xfffaf9f6}},
        {"marine",{0xff332288,0xff236ab0,0xff1fa588,0xffa8d768,0xffffe86c}},
        {"land",{0xff194935,0xff538458,0xffa4b476,0xffead99b,0xffbe8653,0xff91654c,0xffb3a6a1,0xfff9fafb}},
        {"forest",{0xff78431d,0xffcca36f,0xfff4ebcf,0xffc1dc8c,0xff529351,0xff004d34}},
        {"thermal",{0xfffff5bd,0xffffd076,0xffff8a3a,0xfff4492d,0xffc71740,0xff650f47}},
        {"ink",{0xff264574,0xff4298c1,0xffbadde5,0xfffaf8ee,0xfff4c196,0xffe16a49,0xffa21d36}},
        {"cyclic",{0xffbf3848,0xffea9040,0xfff6db73,0xff7fbe5b,0xff1d9d9c,0xff3979c4,0xff6d55a6,0xffad568e,0xffbf3848}},
        {"water",{0xffe4f8f6,0xff86d9e5,0xff3da5d0,0xff316cb0,0xff1b376f,0xff191542}}
    };
    const auto ramp=stops.value(name,stops.value("marine"));
    QVector<QRgb> colors(256);
    const int intervals=int(ramp.size())-1;
    for(int v=0;v<256;++v) {
        const int index=std::min(intervals-1,v*intervals/255);
        const auto a=ramp[index],b=ramp[index+1];
        const int pos=v*intervals-index*255;
        auto blend=[pos](int x,int y){return (x*(255-pos)+y*pos+127)/255;};
        colors[reverse?255-v:v]=qRgb(blend(qRed(a),qRed(b)),blend(qGreen(a),qGreen(b)),blend(qBlue(a),qBlue(b)));
    }
    return colors;
}

RasterLegend rasterLegend(const RasterInfo& info,const RasterStyle& style) {
    RasterLegend key;
    bool rgb=style.mode=="rgb"||((style.mode.isEmpty()||style.mode=="auto")&&info.bands>=3);
    if(rgb) {
        key.caption=QString("RGB   %1 / %2 / %3").arg(style.red).arg(style.green).arg(style.blue);
        key.ramp={QColor("#ce5e3b"),QColor("#268862"),QColor("#3079bf")};
        return key;
    }
    RasterInput ds(info);
    auto& channel=getBand(*ds,style.red);
    if(style.mode=="auto"&&channel.GetColorTable()) {
        auto* palette=channel.GetColorTable();
        int first=0,end=palette->GetColorEntryCount();
        int valid=0;const double ignored=channel.GetNoDataValue(&valid);
        if(info.analysis.value("method")=="kmeans"){
            first=1;end=std::min(end,1+int(info.analysis.value("counts").toArray().size()));
        }
        auto names=channel.GetCategoryNames();int count=CSLCount(names);
        for(int i=first;i<end&&key.items.size()<32;++i) {
            if(valid&&ignored==i)continue;
            auto pixel=tableColor(palette,i,255);
            if(!qAlpha(pixel))continue;
            key.items.append({i<count&&*names[i]?QString::fromUtf8(names[i]):QString("类别 %1").arg(i),QColor::fromRgba(pixel)});
        }
        if(end-first>32)key.caption=QString("色表含 %1 项，仅列前 32 项").arg(end-first);
        return key;
    }
    bool eq=style.mode=="equalize";
    auto stretch=displayStretch(info.path,channel,eq,style);
    auto fmt=[](double x){return QString::number(x,'g',5);};
    const auto unit=info.units.value(style.red-1);
    key.lowLabel=fmt(stretch.low);key.highLabel=fmt(stretch.high);
    if(style.mode=="relief"){
        const double factor=heightToMetres(unit,style.heightUnit);
        auto height=[&](double v){return fmt((v*channel.GetScale()+channel.GetOffset())*factor);};
        key.lowLabel=height(stretch.low);key.highLabel=height(stretch.high)+" m";
        key.caption="设色 ";
    }else if(!unit.isEmpty()&&info.scales.value(style.red-1,1)==1&&info.offsets.value(style.red-1)==0){
        key.highLabel+=unit=="degree"?QString("°"):" "+unit;
    }
    key.caption+=key.lowLabel+"  –  "+key.highLabel;
    // The concise endpoint labels cannot convey an equalized stretch or a
    // zero-value mask. Keep the complete description in those cases.
    if(eq||style.hideZero){key.lowLabel.clear();key.highLabel.clear();}
    if(eq)key.caption+="  均衡";
    if(style.hideZero)key.caption+="  零值透明";
    const auto ramp=colorTable(style.ramp,style.reversed);
    for(int i=0;i<=16;++i) {
        int c=int(255*std::pow(i/16.,1/style.gamma)+.5);
        key.ramp<<QColor::fromRgb((style.mode=="pseudo"||style.mode=="relief")?ramp[c]:qRgb(c,c,c));
    }
    return key;
}

namespace {
// The two screen pixel vectors are measured in the local east/north plane.
// This also handles geographic maps and grids whose north is rotated.
struct ReliefLight {
    static constexpr double rad=std::numbers::pi/180.;
    geod_geodesic earth{};
    Transform wgs;
    const QRectF area;
    double dx,dy,lightEast,lightNorth,up,factor;
    double a=0,b=0,c=0,d=0;
    ReliefLight(const QString& crs,QRectF view,QSize size,const RasterStyle& style,
                const QString& unit,GDALRasterBand& band):
        wgs(crs,"4326"),area(view),dx(view.width()/size.width()),dy(view.height()/size.height()){
        geod_init(&earth,6378137,1./298.257223563);
        lightEast=std::sin(style.sunAzimuth*rad)*std::cos(style.sunAltitude*rad);
        lightNorth=std::cos(style.sunAzimuth*rad)*std::cos(style.sunAltitude*rad);
        up=std::sin(style.sunAltitude*rad);
        factor=heightToMetres(unit,style.heightUnit)*style.exaggeration*band.GetScale();
        if(!std::isfinite(factor)||factor==0)fail("高程波段的定标系数无效。");
    }
    void row(int x,int y){
        QPointF center(area.left()+(x+.5)*dx,area.bottom()-(y+.5)*dy);
        auto u=wgs(center);
        auto basis=[&](QPointF delta){
            auto v=wgs(center+delta);double length,azimuth;
            geod_inverse(&earth,u.y(),u.x(),v.y(),v.x(),&length,&azimuth,nullptr);
            return QPointF(length*std::sin(azimuth*rad),length*std::cos(azimuth*rad));
        };
        const auto right=basis({dx,0}),down=basis({0,-dy});
        const double det=right.x()*down.y()-right.y()*down.x();
        if(!std::isfinite(det)||std::abs(det)<1.e-16){a=b=c=d=0;return;}
        a=down.y()*factor/det;b=-right.y()*factor/det;
        c=-down.x()*factor/det;d=right.x()*factor/det;
    }
    QRgb shade(QRgb base,int alpha,double horizontal,double vertical) const{
        const double east=a*horizontal+b*vertical,north=c*horizontal+d*vertical;
        const double diffuse=(up-east*lightEast-north*lightNorth)/std::sqrt(1.+east*east+north*north);
        const double t=.50+.68*std::max(0.,diffuse)+.11*std::min(0.,diffuse);
        auto mix=[&](double channel){return std::clamp(int(channel*t+.5),0,255);};
        return qRgba(mix(qRed(base)),mix(qGreen(base)),mix(qBlue(base)),alpha);
    }
};
}

QImage renderRaster(const RasterInfo& info, const RasterStyle& style, const QString& mapCrs,
                    const QRectF& view, const QSize& size) {
    if (!validRect(view) || size.isEmpty() || qint64(size.width())*size.height()>65000000)
        fail("显示范围或尺寸无效。请减小输出图像的大小。");
    if (!std::isfinite(style.gamma)||style.gamma<=0) fail("伽马值必须大于 0。");
    QImage image(size,QImage::Format_ARGB32);
    if (image.isNull()) fail("没有足够的内存绘制栅格。");
    image.fill(Qt::transparent);
    if (info.crs.isEmpty()!=mapCrs.isEmpty()) fail("图层缺少坐标系，无法准确叠加。请先指定坐标系。");
    if (sameCrs(info.crs,mapCrs) && !view.intersects(info.bounds)) return image;
    RasterInput original(info);
    const bool rgb=style.mode=="rgb" || ((style.mode.isEmpty()||style.mode=="auto") && info.bands>=3);
    const bool equalize=style.mode=="equalize";
    const int channelCount=rgb?3:1;
    std::array<int,3> ids{style.red,style.green,style.blue};
    std::array<Stretch,3> stretches;
    QStringList request{"-of","VRT"};
    for (int i=0;i<channelCount;++i) {
        auto& band=getBand(*original,ids[i]);
        stretches[i]=displayStretch(info.path,band,equalize,style);
        request << "-b" << QString::number(ids[i]);
    }
    auto* table=(style.mode=="auto" && !rgb)?getBand(*original,ids[0]).GetColorTable():nullptr;
    Dataset local;
    if (!Grid(*original).hasTransform) local=localGrid(*original);
    auto& src=local?*local:*original;
    int alphaBand=0;
    for (int i=1;i<=info.bands;++i)
        if (getBand(src,i).GetColorInterpretation()==GCI_AlphaBand) alphaBand=i;
    if (alphaBand && std::find(ids.begin(),ids.begin()+channelCount,alphaBand)==ids.begin()+channelCount)
        request << "-b" << QString::number(alphaBand);
    const auto flags=getBand(src,ids[0]).GetMaskFlags();
    const bool maskAlpha=!alphaBand&&!(flags&(GMF_ALPHA|GMF_NODATA|GMF_ALL_VALID));
    if(maskAlpha)request<<"-b"<<QString("mask,%1").arg(ids[0])<<"-mask"<<"none";
    auto selected=translate(src,{},request);
    QStringList args{"-of","VRT","-ts",QString::number(size.width()),QString::number(size.height()),
                     "-ot","Float64","-r",style.smooth && !table && !info.categorical?"bilinear":"near",
                     "-dstalpha","-wo","DST_ALPHA_MAX=255","-wo","UNIFIED_SRC_NODATA=PARTIAL"};
    if(maskAlpha)args<<"-srcalpha"<<"-wo"<<"SRC_ALPHA_MAX=255";
    std::optional<ReliefLight> sun;
    if(style.mode=="relief"){
        if(mapCrs.isEmpty()||!info.georeferenced)fail("晕渲需要已定位、带坐标系的高程栅格。");
        sun.emplace(mapCrs,view,size,style,info.units.value(style.red-1),getBand(*original,style.red));
    }
    const auto palette=(style.mode=="pseudo"||sun)?colorTable(style.ramp,style.reversed):QVector<QRgb>{};
    args += extentArgs(view);
    if (!info.crs.isEmpty()) {
        args << "-s_srs" << asWkt(parseCrs(info.crs)) << "-t_srs" << asWkt(parseCrs(mapCrs));
    }
    auto warped=warp(*selected,{},args);
    const int w=size.width(),h=size.height();
    if (warped->GetRasterXSize()!=w || warped->GetRasterYSize()!=h ||
        warped->GetRasterCount()<channelCount+1) fail("生成栅格视图失败，请检查波段和坐标系。");
    for (int y=0;y<h;y+=128) {
        progress();
        int dy=std::min(h-y,128);
        // Overlap scan strips by one pixel to avoid seams at 128-row boundaries.
        const int padTop=sun&&y>0,padBottom=sun&&y+dy<h;
        auto t=Tile{0,y-padTop,w,dy+padTop+padBottom};
        std::array<std::vector<double>,3> v;
        for(int i=0;i<channelCount;++i) v[i]=values(getBand(*warped,i+1),t);
        auto alpha=values(getBand(*warped,warped->GetRasterCount()),t);
        for (int row=0;row<dy;++row) {
            auto* dst=reinterpret_cast<QRgb*>(image.scanLine(y+row));
            int nextLight=0;
            for (int x=0;x<w;++x) {
                int k=(row+padTop)*w+x;
                if (!(alpha[k]>0)) continue;
                int a=int(std::min(alpha[k],255.));
                if (!std::isfinite(v[0][k])||(!rgb&&style.hideZero&&v[0][k]==0)) continue;
                if(table) { dst[x]=tableColor(table,v[0][k],a);continue; }
                int colors[3]{};
                bool valid=true;
                for(int i=0;i<channelCount;++i) {
                    if (!std::isfinite(v[i][k])) {valid=false;break;}
                    int c=stretches[i].color(v[i][k],equalize);
                    colors[i]=style.gamma==1?c:int(255*std::pow(c/255.,1/style.gamma)+.5);
                }
                if(!valid) continue;
                if(rgb) dst[x]=qRgba(colors[0],colors[1],colors[2],a);
                else if(sun){
                    if(x>=nextLight){sun->row(x,y+row);nextLight=x+128;}
                    auto neighbor=[&](int i,bool inside){
                        return inside&&alpha[i]>0&&std::isfinite(v[0][i])&&(!style.hideZero||v[0][i]!=0);
                    };
                    auto delta=[&](int stride,bool before,bool after){
                        bool l=neighbor(k-stride,before),r=neighbor(k+stride,after);
                        return (v[0][r?k+stride:k]-v[0][l?k-stride:k])*(l&&r?.5:1.);
                    };
                    dst[x]=sun->shade(palette[colors[0]],a,delta(1,x>0,x+1<w),delta(w,y+row>0,y+row+1<h));
                }
                else if(style.mode=="pseudo") dst[x]=(palette[colors[0]]&0x00ffffffu)|(unsigned(a)<<24);
                else dst[x]=qRgba(colors[0],colors[0],colors[0],a);
            }
        }
    }
    return image;
}

RasterStats rasterStats(const RasterInfo& info,int band) {
    RasterInput ds(info);
    auto& b=getBand(*ds,band);
    RasterStats s;
    s.minimum=std::numeric_limits<double>::infinity();
    s.maximum=-s.minimum;
    long double m2=0,avg=0;
    double done=0;
    const double n=double(info.width)*info.height;
    forTiles(*ds,[&](Tile tile) {
        for(double x:values(b,tile)) {
            if (!std::isfinite(x)) continue;
            s.minimum=std::min(s.minimum,x);s.maximum=std::max(s.maximum,x);
            long double delta=x-avg;
            avg+=delta/(++s.count);
            m2+=delta*(x-avg);
        }
        done+=tile.w*tile.h;
        progress(done/(n*2),"统计有效像元");
    });
    if (!s.count) fail("该波段没有有效像元。请检查 NoData 设置。");
    s.mean=double(avg);s.stddev=std::sqrt(std::max(0.,double(m2/s.count)));
    s.histogram.fill(0,256);
    forTiles(*ds,[&](Tile tile) {
        for(double x:values(b,tile))
            if(std::isfinite(x)) ++s.histogram[bucket(x,s.minimum,s.maximum)];
        done+=tile.w*tile.h;
        progress(done/(n*2),"计算直方图");
    });
    return s;
}
} // namespace mygis
