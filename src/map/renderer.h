#pragma once
#include "map/label_edit.h"
#include "core/model.h"
#include "core/spatial_index.h"
#include <QHash>
#include <optional>
#include <QImage>
#include <QTransform>

namespace mygis {
struct DisplayLayer {
    VectorData source;
    QString mapCrs;
    VectorData map;
    std::shared_ptr<SpatialIndex> index;
};
using DisplayCache = QHash<QUuid,std::shared_ptr<const DisplayLayer>>;
struct Frame {
    QImage image;
    QRectF view;
    QStringList errors;
    DisplayCache cache;
    double metersPerPixel=0;
    std::optional<double> trueNorth;
    int labelCount=0;
    LabelReport annotation;
};
struct RenderOptions {
    QSize size;
    double scale=1;
    QColor background=QColor("#f3f4ee");
    bool selections=true;
    bool labels=true;
    QVector<QRectF> reserved; // layout overlays in output pixels
    bool grayRaster=false;
    double paperWidthMM=0; // physical width of the map frame for scale-dependent labels
    bool keepLabelLocations=false;
    LabelEdits edits;
};
QRectF fitBounds(const QRectF& bounds,const QSize& size,double padding=0);
QRectF allBounds(const Project& p);
QTransform toScreen(const QRectF& view,const QSize& size);
int symbolClass(const Symbol& symbol,const Feature& feature);
QColor symbolColor(const Symbol& symbol,const Feature& feature);
Frame render(const Project& project,const RenderOptions& options,const DisplayCache& old={});
Frame paintMap(QPainter& target,const Project& project,const RenderOptions& options);
QVector<int> pick(const DisplayLayer& layer,QPointF p,double radius);
QVector<int> selectBox(const DisplayLayer& layer,const QRectF& area);
QString readableDistance(double meters);
QString readableArea(double squareMeters);
QString legendCaption(const Layer& l,int i);
}
