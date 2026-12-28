#pragma once
#include "core/model.h"
#include <QMap>
#include <stdexcept>
#include <QJsonObject>

namespace mygis {
struct MissingSource : public std::runtime_error {
    QString path;
    explicit MissingSource(const QString& file)
        : std::runtime_error("找不到工程引用的数据。"),path(file) {}
};
using PathMap = QMap<QString,QString>;
// Source paths in a project are relative where possible. Edited and derived vectors
// are embedded; saving never overwrites a data source.
void saveProject(const Project& project,const QString& filename);
Project readProject(const QString& filename,const PathMap& replacements={});
Layer openLayer(const QString& path,bool raster,const QString& sublayer={},const QString& encoding={},
                const QString& assignCrs={});
bool isVectorFile(const QString& path);
QStringList rasterExtensions();
QStringList vectorExtensions();
QString layerSummary(const Layer& layer);
QJsonObject styleJson(const Layer& layer);
void applyStyle(Layer& layer,const QJsonObject& style);
void checkCompatible(const Project& project,const Layer& proposed);
}
