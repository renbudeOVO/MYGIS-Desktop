#include "core/maps.h"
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
QString packProject(const Project& source,const QString& destination,const PackOptions& options) {
    if(destination.trimmed().isEmpty())problem("请选择工程包的位置。");
    QFileInfo info(destination);
    if(info.exists() || info.fileName().isEmpty() || !info.absoluteDir().exists()||info.fileName().endsWith("."))
        problem("请选择现有目录下的新文件夹名称。为保留旧版本，不会覆盖同名文件夹。");
    QTemporaryDir work(info.absoluteDir().absoluteFilePath(".mygis-package-XXXXXX"));
    if(!work.isValid()||!QDir(work.path()).mkdir("project"))problem("无法创建临时工程包，请检查写入权限。");
    QDir folder(work.filePath("project"));
    Project copy=source;copy.sourceWarnings.clear();
    int total=0;
    for(int i=0;i<copy.mapCount();++i){
        auto& scene=mapAt(copy,i);
        if(!options.includeHidden)scene.layers.removeIf([](const Layer& layer){return !layer.shown();});
        if(!options.includeHistory)scene.history.clear();
        if(std::none_of(scene.layers.cbegin(),scene.layers.cend(),[&](const Layer& l){return l.id==scene.active;}))
            scene.active=scene.layers.isEmpty()?QUuid{}:scene.layers.first().id;
        total+=int(scene.layers.size());
    }
    if(!total)problem("没有可打包的图层。请添加数据或选择包含隐藏图层。");
    QMap<QString,Layer> images;
    int number=0;
    for(int i=0;i<copy.mapCount();++i)for(auto& layer:mapAt(copy,i).layers){
        progress(double(number++)/total,"打包 "+layer.name);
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
            if(!sameGrid(layer.image,saved.image))problem("工程包中影像网格发生变化。");
            raster_detail::verifySamples(layer.image,saved.image);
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
    if(check.mapCount()!=copy.mapCount() || !check.sourceWarnings.isEmpty())
        problem("回读工程时发现数据不完整，请检查硬盘剩余空间。");
    for(int index=0;index<copy.mapCount();++index) {
        const auto& original=mapAt(std::as_const(copy),index);
        const auto& reread=mapAt(std::as_const(check),index);
        if(original.mapId!=reread.mapId||original.layers.size()!=reread.layers.size()||
           original.groups!=reread.groups)problem("打包地图结构检查失败。");
        for(int i=0;i<original.layers.size();++i){
            const auto& a=original.layers.at(i);const auto& b=reread.layers.at(i);
            if(a.id!=b.id||a.raster!=b.raster||(!b.raster&&a.data.features.size()!=b.data.features.size()))
                problem("打包图层完整性检查失败。");
        }
    }
    QFile readme(folder.filePath("打开说明.txt"));
    const auto note=QString("MYGIS 2.1 工程包\r\n\r\n用 MYGIS 2.1 或更新版本打开「%1」。\r\n"
        "请复制整个文件夹。矢量数据与样式存放在工程中，栅格按相对路径读取。\r\n"
        "地图 %4 张，图层 %2 个，独立栅格文件 %3 个。\r\n分享前请检查属性、图层内容和数据授权。\r\n")
        .arg(filename).arg(total).arg(images.size()).arg(copy.mapCount()).toUtf8();
    if(!readme.open(QIODevice::WriteOnly)||readme.write(note)!=note.size()||!readme.flush())
        problem("无法写入打开说明。");
    readme.close();
    progress(1,"工程包已校验");
    if(!QDir().rename(folder.absolutePath(),info.absoluteFilePath()))problem("保存工程包失败，请检查同名目录和权限。");
    return QDir(info.absoluteFilePath()).filePath(filename);
}
} // namespace mygis
