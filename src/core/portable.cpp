#include "core/portable.h"
#include "core/geo.h"
#include "core/project.h"
#include "core/sources.h"
#include "core/context.h"
#include "analysis/raster.h"
#include "analysis/raster_internal.h"
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QMap>

namespace mygis {
namespace {
void verifyRasterCopy(const RasterInfo& before,const RasterInfo& after) {
    using namespace raster_detail;
    RasterInput a(before),b(after);
    if(!gridEqual(*a,*b)||before.bands!=after.bands||before.type!=after.type)
        problem("工程包中影像网格或波段发生变化。");
    auto pixelIsPoint=[](GDALDataset& ds) {
        const char* value=ds.GetMetadataItem(GDALMD_AREA_OR_POINT);
        return value&&EQUAL(value,GDALMD_AOP_POINT);
    };
    if(pixelIsPoint(*a)!=pixelIsPoint(*b))problem("工程包中影像像元基准发生变化。");
    auto equal=[](double x,double y){return x==y||(std::isnan(x)&&std::isnan(y));};
    auto sameBlock=[](Band& x,Band& y,Tile t,GDALDataType type) {
        QByteArray left(t.w*t.h*GDALGetDataTypeSizeBytes(type),Qt::Uninitialized);
        QByteArray right(left.size(),Qt::Uninitialized);
        auto read=[&](Band& band,QByteArray& values) {
            check(band.RasterIO(GF_Read,t.x,t.y,t.w,t.h,values.data(),t.w,t.h,type,0,0),
                "无法读取待核验的影像。");
        };
        read(x,left);read(y,right);return left==right;
    };
    for(int i=0;i<before.bands;++i) {
        auto& from=getBand(*a,i+1);
        auto& to=getBand(*b,i+1);
        int srcND=0,dstND=0;
        auto x=from.GetNoDataValue(&srcND);auto y=to.GetNoDataValue(&dstND);
        if(srcND!=dstND||(srcND&&!equal(x,y))||!equal(before.scales[i],after.scales[i])||
           !equal(before.offsets[i],after.offsets[i])||QString::fromUtf8(from.GetUnitType())!=QString::fromUtf8(to.GetUnitType()))
            problem(QString("工程包中第 %1 波段的定标参数、单位或无效值变化。").arg(i+1));
        bool masks=!(from.GetMaskFlags()&GMF_ALL_VALID) || !(to.GetMaskFlags()&GMF_ALL_VALID);
        Band* mask1=masks?from.GetMaskBand():nullptr;
        Band* mask2=masks?to.GetMaskBand():nullptr;
        if(masks&&(!mask1||!mask2))problem("工程包中影像掩膜不可读。");
        progress(-1,QString("逐块核验原始像元与掩膜   %1 / %2").arg(i+1).arg(before.bands));
        forTiles(*a,[&](Tile t) {
            if(!sameBlock(from,to,t,from.GetRasterDataType())||(masks&&!sameBlock(*mask1,*mask2,t,GDT_Byte)))
                problem(QString("第 %1 波段的像元或掩膜不一致，已取消打包。").arg(i+1));
        });
    }
}
}
QString packProject(const Project& source,const QString& destination,const PackOptions& options) {
    if(destination.trimmed().isEmpty())problem("请选择工程包的位置。");
    QFileInfo info(destination);
    if(info.exists() || info.fileName().isEmpty() || !info.absoluteDir().exists()||info.fileName().endsWith("."))
        problem("请选择现有目录下的新文件夹名称。为保留旧版本，不会覆盖同名文件夹。");
    QTemporaryDir work(info.absoluteDir().absoluteFilePath(".mygis-package-XXXXXX"));
    if(!work.isValid()||!QDir(work.path()).mkdir("project"))problem("无法创建临时工程包，请检查写入权限。");
    QDir folder(work.filePath("project"));
    Project copy=source;copy.sourceWarnings.clear();
    if(!options.includeHidden)copy.layers.removeIf([](const Layer& layer){return !layer.visible;});
    if(copy.layers.isEmpty())problem("没有可打包的图层。请添加数据或选择包含隐藏图层。");
    if(!options.includeHistory)copy.history.clear();
    if(std::none_of(copy.layers.cbegin(),copy.layers.cend(),[&](const Layer& l){return l.id==copy.active;}))
        copy.active=copy.layers.first().id;
    QMap<QString,Layer> images;
    int number=0;
    for(auto& layer:copy.layers) {
        progress(double(number++)/copy.layers.size(),"打包 "+layer.name);
        if(!layer.raster) {
            layer.source.clear();layer.sublayer.clear();layer.sourceState={};layer.encoding.clear();
            layer.embedded=true;layer.data.warnings.clear();
            continue;
        }
        if(!layer.sourceState.isEmpty()&&!changedSource(layer,describeSource(layer)).isEmpty())
            problem("影像「"+layer.name+"」的源文件已在外部修改。请重新加载并确认后再打包。");
        auto key=layer.image.path+'\n'+layer.crs();
        if(!images.contains(key)) {
            if(!folder.mkpath("rasters"))problem("无法创建栅格文件夹。");
            auto path=folder.filePath(QString("rasters/raster_%1.tif").arg(images.size()+1,3,10,QChar('0')));
            RasterJob job;job.op="convert";job.format="GTiff";job.output=path;job.addOverviews=true;
            runRaster(layer.image,job);
            auto saved=openLayer(path,true);
            verifyRasterCopy(layer.image,saved.image);
            images.insert(key,saved);
        }
        const auto& image=images[key];
        layer.image=image.image;layer.source=image.source;
        layer.sourceState=image.sourceState;layer.sublayer.clear();layer.encoding.clear();layer.embedded=false;
    }
    auto filename=info.fileName()+".mygis";
    auto project=folder.filePath(filename);
    progress(.96,"写入工程及样式");
    saveProject(copy,project);
    auto check=readProject(project);
    if(check.layers.size()!=copy.layers.size() || !check.sourceWarnings.isEmpty())
        problem("回读工程时发现数据不完整，请检查硬盘剩余空间。");
    for(int i=0;i<copy.layers.size();++i) {
        const auto& a=copy.layers[i];const auto& b=check.layers[i];
        if(a.id!=b.id||a.raster!=b.raster||(!b.raster&&a.data.features.size()!=b.data.features.size()))
            problem("打包图层完整性检查失败。");
    }
    QFile readme(folder.filePath("打开说明.txt"));
    const auto note=QString("MYGIS 2.0 工程包\r\n\r\n用 MYGIS 打开「%1」。\r\n"
        "请复制整个文件夹。矢量数据与样式存放在工程中，栅格按相对路径读取。\r\n"
        "图层 %2 个，独立栅格文件 %3 个。\r\n分享前请检查属性、图层内容和数据授权。\r\n")
        .arg(filename).arg(copy.layers.size()).arg(images.size()).toUtf8();
    if(!readme.open(QIODevice::WriteOnly)||readme.write(note)!=note.size()||!readme.flush())
        problem("无法写入打开说明。");
    readme.close();
    progress(1,"工程包已校验");
    if(!QDir().rename(folder.absolutePath(),info.absoluteFilePath()))problem("保存工程包失败，请检查同名目录和权限。");
    return QDir(info.absoluteFilePath()).filePath(filename);
}
} // namespace mygis
