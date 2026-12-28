#pragma once
#include "core/geo.h"

namespace mygis {
QVector<QPointF> vertices(const Geometry& geom);
// The mouse hit and tolerance are in map coordinates, the geometry stays in the source CRS.
Geometry shiftedVertex(const Geometry& geom,const QString& source,const QString& map,
                       QPointF start,QPointF end,double tolerance);
void addAttribute(VectorData& records,Field field,const QVariant& initial={});
void appendGeometry(Layer& layer,const Geometry& draw,const QString& mapCrs);
void removeSelected(Layer& layer);
}
