#pragma once
#include "core/model.h"
#include <ogr_spatialref.h>
#include <optional>
namespace mygis {
Geometry owned(OGRGeometry* raw);
bool present(const Geometry& g);
OGREnvelope boundsOf(const Geometry& g);
QString uniqueField(const QVector<Field>& fields, const QString& base);
OGRSpatialReference parseCrs(QString crs, bool epsgOnly = false);
QString asWkt(const OGRSpatialReference& sr);
QString crsName(const QString& crs);
QString crsId(const QString& crs);
bool sameCrs(const QString& a, const QString& b);
class Transform {
    using CT = OGRCoordinateTransformation;
    std::unique_ptr<CT, decltype(&CT::DestroyCT)> ct{nullptr, CT::DestroyCT};
public:
    Transform(const OGRSpatialReference& from, const OGRSpatialReference& to);
    Transform(const QString& from, const QString& to);
    Geometry operator()(const Geometry& g) const;
    QPointF operator()(const QPointF& p) const;
    QRectF operator()(const QRectF& r) const;
    bool identity() const { return !ct; }
};
VectorData project(const VectorData& in, const OGRSpatialReference& to);
QRectF extentOf(const VectorData& data, const QSet<int>& selected = {});
QRectF layerExtent(const Layer& layer, const QString& mapCrs);
VectorData subset(const VectorData& data, const QSet<int>& selected);
// Clockwise rotation in screen degrees. North is undefined at either pole.
std::optional<double> northAngle(const QString& crs,QPointF center);
double metersPerUnit(const QString& crs, QPointF origin);
}
