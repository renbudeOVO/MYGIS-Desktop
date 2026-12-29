#pragma once
#include "core/model.h"
#include <QMap>
#include <stdexcept>
#include <optional>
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
struct ProjectConflict : public std::runtime_error {
    ProjectConflict():std::runtime_error("工程文件在其他窗口或程序中已修改、移动或删除。"){}
};
QByteArray projectRevision(const QString& filename);
// An empty expected revision means create only. A supplied revision is checked
// under a short write lock immediately before replacing the file.
QByteArray saveProject(const Project& project,const QString& filename,
                       std::optional<QByteArray> expected=std::nullopt);
Project readProject(const QString& filename,const PathMap& replacements={},QByteArray* revision=nullptr);
Layer openLayer(const QString& path,bool raster,const QString& sublayer={},const QString& encoding={},
                const QString& assignCrs={});
bool isVectorFile(const QString& path);
QStringList rasterExtensions();
QStringList vectorExtensions();
QString layerSummary(const Layer& layer);
QJsonObject styleJson(const Layer& layer);
void applyStyle(Layer& layer,const QJsonObject& style);
void checkCompatible(const MapState& project,const Layer& proposed);
}
