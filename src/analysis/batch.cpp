#include "analysis/batch.h"
#include "analysis/raster.h"
#include "core/context.h"
#include "core/project.h"
#include "core/vector_io.h"
#include <QFileInfo>
#include <QDir>
#include <QMap>
#include <QRegularExpression>

namespace mygis {
namespace {
QString destination(const QDir& folder,const QString& input,const QString& ext) {
    if(ext.isEmpty() || !QRegularExpression("^[a-z0-9]+$").match(ext).hasMatch())problem("无效输出格式。");
    QString stem=input;
    stem.replace(QRegularExpression("[<>:\"/\\\\|?*]"),"_");
    stem=stem.trimmed().left(120);
    if(stem.isEmpty())stem="MYGIS";
    for(int i=1;i<100000;++i) {
        QString name=stem+(i==1?QString{}:"_"+QString::number(i));
        if(folder.exists(name+"."+ext))continue;
        if(ext=="dat" && folder.exists(name+".hdr"))continue;
        if(ext=="shp" && (folder.exists(name+".dbf")||folder.exists(name+".prj")||folder.exists(name+".shx")))continue;
        if(ext=="csv" && folder.exists(name+".csvt"))continue;
        return folder.filePath(name+"."+ext);
    }
    problem("同名文件太多，请使用新的文件夹。");
}
}
QString rasterExtension(const QString& format) {
    static const QMap<QString,QString> formats{{"GTiff","tif"},{"COG","tif"},{"ENVI","dat"},{"HFA","img"},
          {"AAIGrid","asc"},{"JPEG","jpg"},{"PNG","png"},{"JP2OpenJPEG","jp2"}};
    return formats.value(format);
}
BatchReport convertBatch(const BatchOptions& opt) {
    BatchReport report;
    QDir dir(opt.folder);
    if(opt.folder.trimmed().isEmpty()||!dir.isAbsolute()||!dir.mkpath("."))problem("请选择可写的输出文件夹。");
    for(int i=0;i<opt.files.size();++i) {
        auto path=opt.files.at(i);
        BatchItem item;item.source=path;
        try {
            QFileInfo file(path);
            progress(double(i)/opt.files.size(),QString("第 %1 / %2 个   ·   %3").arg(i+1).arg(opt.files.size()).arg(file.fileName()));
            if(isVectorFile(path)) {
                const auto ext=file.suffix().toLower();
                if(QStringList{"gdb","gpkg","gpx","kml","kmz","gml","dxf","sqlite"}.contains(ext)
                        && vectorLayers(path).size()>1)
                    problem("含多个子图层，请用「添加数据」选择图层后分别导出。");
                auto input=readVector(path);
                item.destination=destination(dir,file.completeBaseName(),opt.vectorExtension);
                item.notes=exportWarnings(input,opt.vectorExtension);
                item.notes<<input.warnings;
                exportVector(input,item.destination);
            } else {
                auto actual=resolveRasterPath(path);
                auto subsets=subdatasets(actual);
                if(subsets.size()>1)problem("含多个子数据集，请先添加到地图再逐一转换。");
                auto src=readRaster(subsets.isEmpty()?actual:subsets.first());
                RasterJob job;job.op="convert";job.format=opt.rasterFormat;job.interleave=opt.interleave;
                job.output=destination(dir,QFileInfo(actual).completeBaseName(),rasterExtension(job.format));
                job.addOverviews=opt.overviews && job.format=="GTiff";
                if(job.format=="PNG" || job.format=="JPEG") {
                    job.scaleToByte=true;
                    job.bandOrder=src.bands>=3?QVector<int>{1,2,3}:QVector<int>{1};
                    item.notes<<"显示用 8 位图像，保留前 3 个波段或首波段。";
                }
                if(job.format=="AAIGrid" && src.bands>1)item.notes<<"仅保留首波段。";
                item.destination=job.output;
                runRaster(src,job);
            }
            item.success=true;
        }catch(const Cancelled&){report.cancelled=true;break;}
        catch(const std::exception& e){item.notes<<QString::fromUtf8(e.what());}
        report.items.append(std::move(item));
    }
    return report;
}
}
