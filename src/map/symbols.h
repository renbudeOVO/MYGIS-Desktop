#pragma once
#include "core/model.h"
#include <QPolygonF>
class QPainter;
class QPainterPath;
namespace mygis {
void paintPoint(QPainter& p,QPointF center,const Symbol& s,QColor color,double scale);
void paintLine(QPainter& p,const QPolygonF& line,const Symbol& s,QColor color,double scale);
void paintArea(QPainter& p,const QPainterPath& path,const Symbol& s,QColor color,double scale);
// The same symbols are used for the layout legend and layer list.
void paintKey(QPainter& painter,const QRectF& rect,int kind,const Symbol& s,QColor color);
}
