#include "core/maps.h"
#include "core/sources.h"
#include "analysis/raster.h"
#include "core/context.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

namespace mygis {
namespace {
QJsonObject describeFile(const QString& path) {
    QFileInfo file(path);
    QJsonObject record;
    if(!file.exists())return record;
    record["bytes"]=file.size();
    record["time"]=file.lastModified().toMSecsSinceEpoch();
    // This is a change detector, not a checksum of an entire large raster.
    // Read bounded samples so reopening a project stays fast on large datasets.
    if(file.isFile()) {
        QFile stream(path);
        if(stream.open(QIODevice::ReadOnly)) {
            QCryptographicHash hash(QCryptographicHash::Sha256);
            constexpr qint64 block=32768;
            if(file.size()<3*block)hash.addData(stream.readAll());
            else for(qint64 offset:{0LL,file.size()/2-block/2,file.size()-block}) {
                if(stream.seek(offset))hash.addData(stream.read(block));
            }
            record["sample"]=QString::fromLatin1(hash.result().toHex());
        }
    }
    return record;
}

QJsonObject fileState(const Layer& l) {
    if(l.source.isEmpty() || (l.embedded&&!l.raster))return {};
    QFileInfo src(l.source);
    QJsonObject files{{"main",describeFile(l.source)}};
    QStringList extras;
    auto ext=src.suffix().toLower();
    if(ext=="shp")extras={"shx","dbf","cpg","prj","qpj"};
    else if(ext=="csv"||ext=="tsv")extras={"csvt","prj"};
    else if(ext=="tab")extras={"dat","map","id"};
    else if(ext=="mif")extras={"mid"};
    else if(l.raster) {
        if(ext=="hdr")extras={"dat","img","bil","bip","bsq","raw","bin"};
        else if(QStringList{"dat","img","bsq","bil","bip","raw","bin"}.contains(ext))extras={"hdr"};
        extras<<"wld"<<"prj";
        if(ext=="png")extras<<"pgw";
        if(ext=="tif"||ext=="tiff")extras<<"tfw";
        if(ext=="jpg"||ext=="jpeg")extras<<"jgw";
        for(QString tail:{".aux.xml",".msk","w"}) {
            auto info=describeFile(l.source+tail);
            if(!info.isEmpty())files["main"+tail]=info;
        }
    }
    for(const auto& suffix:extras) {
        auto info=describeFile(src.absoluteDir().filePath(src.completeBaseName()+"."+suffix));
        if(!info.isEmpty())files[suffix]=info;
    }
    return files;
}
bool matches(QJsonObject files,QJsonObject prior) {
    if(files.keys()!=prior.keys())return false;
    for(const auto& key:files.keys()) {
        auto a=files[key].toObject(),b=prior[key].toObject();
        qint64 timeA=a.take("time").toInteger(),timeB=b.take("time").toInteger();
        if(a!=b||std::abs(double(timeA)-double(timeB))>2100)return false;
    }
    return true;
}
}

QString describedSubset(QString name,const QString& source) {
    // The containing file can be moved without changing the subdataset.
    name.replace(QDir::toNativeSeparators(source),"{dataset}",Qt::CaseInsensitive);
    name.replace(QDir::fromNativeSeparators(source),"{dataset}",Qt::CaseInsensitive);
    return name;
}

QJsonObject describeSource(const Layer& layer) {
    if(layer.source.isEmpty()||(layer.embedded&&!layer.raster))return {};
    QJsonObject state{{"files",fileState(layer)}};
    if(layer.raster) {
        const auto& info=layer.image;
        QJsonArray grid{info.width,info.height,info.georeferenced};
        for(double v:info.transform)grid<<v;
        state["grid"]=grid;
        state["bands"]=QJsonArray::fromStringList(info.bandNames);
        state["type"]=info.type;
        if(!layer.sublayer.isEmpty())state["subset"]=describedSubset(info.path,layer.source);
    }else {
        QJsonArray fields;
        for(const auto& field:layer.data.fields)fields.append(QJsonArray{field.name,int(field.type)});
        state["fields"]=fields;
        state["count"]=layer.data.features.size();
        state["kind"]=int(layer.data.geometryType);
    }
    return state;
}

QStringList changedSource(const Layer& layer,const QJsonObject& saved) {
    if(saved.isEmpty())return {};
    const auto& actual=layer.sourceState;
    QStringList details;
    if(layer.raster) {
        if(actual["grid"]!=saved["grid"])details<<"网格或定位变化";
        if(actual["bands"]!=saved["bands"]||actual["type"]!=saved["type"])details<<"波段或类型变化";
    }else {
        if(actual["fields"]!=saved["fields"])details<<"属性字段变化";
        if(actual["count"]!=saved["count"])details<<"要素数量变化";
        if(actual["kind"]!=saved["kind"])details<<"几何类型变化";
    }
    if(!matches(saved["files"].toObject(),actual["files"].toObject()))details<<"源文件或配套文件有更新";
    return details;
}

QStringList changedFiles(const Project& project) {
    QStringList result;
    for(int i=0;i<project.mapCount();++i)for(const auto& l:mapAt(project,i).layers) {
        if(l.sourceState.isEmpty() || (l.embedded&&!l.raster))continue;
        if(!matches(l.sourceState["files"].toObject(),fileState(l)))result<<(project.mapCount()>1?mapAt(project,i).mapName+" / "+l.name:l.name);
    }
    return result;
}
} // namespace mygis

