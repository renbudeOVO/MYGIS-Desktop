#pragma once
#include "core/geo.h"

namespace mygis {
QVector<QPointF> vertices(const Geometry& geom);
// The mouse hit and tolerance are in map coordinates, the geometry stays in the source CRS.
Geometry shiftedVertex(const Geometry& geom,const QString& source,const QString& map,
                       QPointF start,QPointF end,double tolerance);
Geometry insertedVertex(const Geometry& geom,const QString& source,const QString& map,
                        QPointF position,double tolerance);
Geometry removedVertex(const Geometry& geom,const QString& source,const QString& map,
                       QPointF position,double tolerance);
// Search a displayed geometry in map coordinates. Optional edges use the
// orthogonal projection on each finite segment, never its extension.
std::optional<QPointF> nearestLocation(const Geometry& geom,QPointF position,double radius,bool edge);
void addAttribute(VectorData& records,Field field,const QVariant& initial={});
void appendGeometry(Layer& layer,const Geometry& draw,const QString& mapCrs);
void removeSelected(Layer& layer);
}
