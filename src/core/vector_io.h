#pragma once
#include "core/model.h"

namespace mygis {
struct ReadOptions {
    QString layer;
    QString encoding; // empty means sidecar / UTF-8 detection
    QString crs;
    QString x, y; // optionally specify XY columns in a delimited table
};
QString detectEncoding(const QString& path);
QStringList vectorLayers(const QString& path);
VectorData readVector(const QString& path, const ReadOptions& options = {});
void exportVector(const VectorData& data, const QString& path);
QStringList exportWarnings(const VectorData& data, const QString& extension);
OGRwkbGeometryType inferredGeometry(const VectorData& data);
}

