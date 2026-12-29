#pragma once
#include <ogr_geometry.h>
#include <QColor>
#include <QHash>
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
    // 2D terrain tint. Only the display changes, never the elevation samples.
    QString heightUnit="auto";
    double sunAzimuth=315, sunAltitude=43, exaggeration=1.5;
};
struct Lettering {
    QString family="Microsoft YaHei UI";
    QColor ink=QColor("#33464e"),halo=QColor(255,255,255,232);
    double size=12.5, haloWidth=1.6;
    QString anchor="auto",prefix,suffix;
    double dx=0,dy=0,angle=0;
    int priority=5, decimals=-1;
    bool bold=true,italic=false,avoid=true;
    double minDenominator=0,maxDenominator=0;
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
    Lettering lettering;
    QColor stroke; // automatic when unset
    QString marker="circle";
    int dash=1;
    int hatch=0;
    double casing=0,lineOffset=0;
    QStringList captions;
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
    QUuid groupId;
    bool groupEnabled = true; // derived from the parent, not persisted
    bool shown() const {return visible && groupEnabled;}
    QString crs() const { return raster ? image.crs : data.crs; }
};
using Layers = QVector<Layer>;
struct Bookmark {
    QString name,crs;
    QRectF view;
};
struct LayerGroup {
    QUuid id = QUuid::createUuid();
    QString name;
    bool visible = true;
    bool folded = false;
    int slot = 0; // insertion position for a group while it has no children
    bool operator==(const LayerGroup&) const = default;
};
struct MapState {
    QString crs;
    QRectF view;
    Layers layers; // First row is topmost.
    QString description;
    QStringList history;
    QUuid active;
    QVector<Bookmark> bookmarks;
    QUuid mapId = QUuid::createUuid();
    QString mapName = "地图 1";
    QVector<LayerGroup> groups;
    QHash<QUuid,bool> priorLayers,priorGroups; // visibility before isolating one or more layers
    QJsonObject printLayout;
    QJsonObject relief;
    QJsonObject colorPlan;
    QColor background = QColor("#f0f5f3");
};
// The active map remains addressable by existing tools. The other maps are
// plain values, never references to a view or recursively nested projects.
struct Project : MapState {
    QVector<MapState> otherMaps;
    int mapIndex = 0;
    bool importedV2 = false;
    QStringList sourceWarnings; // transient notices for an opened project
    int mapCount() const {return int(otherMaps.size())+1;}
};
}
