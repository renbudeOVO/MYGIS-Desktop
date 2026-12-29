#pragma once
#include "map/layout.h"
namespace mygis {
// Use drawn text bounds rather than the whole, often much wider, edit frame.
QVector<LayoutCheck> inspectPaper(const Layout&,const QVector<LegendRow>& entries,
                                const QMap<QString,QRectF>& textBounds,QColor paper,
                                QColor ink,QColor accent,QColor legend);
}
