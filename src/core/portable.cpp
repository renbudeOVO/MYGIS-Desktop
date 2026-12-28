#include "core/portable.h"
#include "core/geo.h"
#include "core/project.h"
#include "core/sources.h"
#include "core/context.h"
#include "analysis/raster.h"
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
            if(!sameGrid(saved.image,layer.image)||saved.image.bands!=layer.image.bands||saved.image.type!=layer.image.type)
                problem("影像「"+layer.name+"」重新打开后的空间位置或波段不一致，已取消打包。");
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
