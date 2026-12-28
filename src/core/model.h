#pragma once
#include <ogr_geometry.h>
#include <QColor>
#include <QJsonObject>
#include <QRectF>
#include <QSet>
#include <QString>
#include <QUuid>
#include <QVariant>
#include <QVector>
#include <memory>

namespace mygis {

// Geometry objects own their coordinates. A layer never depends on an open OGRFeature.
// Features shared between a worker and the GUI are immutable. Edit a clone, then replace.
using Geometry = std::shared_ptr<OGRGeometry>;
struct Field {
    QString name;
    OGRFieldType type = OFTString;
    int width = 0;
    int precision = 0;
    OGRFieldSubType subtype = OFSTNone;
};
struct Feature {
    Geometry geom;
    QVector<QVariant> values;
    qint64 fid = -1;
};
struct VectorData {
    QString crs;
    QVector<Field> fields;
    QVector<Feature> features;
    OGRwkbGeometryType geometryType = wkbUnknown;
    QStringList warnings;
};
struct RasterInfo {
    QString path, crs;
    int width = 0, height = 0, bands = 0;
    QRectF bounds;
    QString type;
    QStringList bandNames,warnings,units;
    QString driver;
    double pixelWidth = 0, pixelHeight = 0;
    bool georeferenced = false;
    bool locationArray = false;
    QVector<double> noData;
    QVector<double> scales, offsets,transform;
    bool categorical = false;
    QJsonObject analysis; // method and original run statistics embedded in the raster
};
struct RasterStyle {
    int red = 1, green = 2, blue = 3;
    QString mode = "auto";
    QString stretch = "auto";
    double minimum = 0, maximum = 255;
    double gamma = 1;
    bool smooth = false;
    QString ramp="marine";
    bool reversed=false,hideZero=false;
};
struct Symbol {
    QColor color = QColor("#007e76");
    double outline = 1.35;
    double pointSize = 4.5;
    double fill = 0.42;
    int labelField = -1;
    int classifyField = -1;
    QString scheme;
    QVector<double> breaks;
    QStringList categories;
    QVector<QColor> palette;
};

// Both drawing order and selection are independent of names, paths and source FIDs.
struct Layer {
    QUuid id = QUuid::createUuid();
    QString name;
    QString source;
    QString sublayer;
    QString encoding;
    bool raster = false;
    bool visible = true;
    bool embedded = false;
    double opacity = 1;
    VectorData data;
    RasterInfo image;
    RasterStyle rasterStyle;
    Symbol symbol;
    QSet<int> selected;
    QJsonObject sourceState; // observed when loaded, never refreshed behind the user's back
    QString crs() const { return raster ? image.crs : data.crs; }
};
using Layers = QVector<Layer>;
struct Bookmark {
    QString name,crs;
    QRectF view;
};
struct Project {
    QString crs;
    QRectF view;
    Layers layers; // First row is topmost.
    QString description;
    QStringList history;
    QUuid active;
    QVector<Bookmark> bookmarks;
    QStringList sourceWarnings; // transient notices for an opened project
};
}
