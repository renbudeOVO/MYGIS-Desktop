#pragma once
#include "map/layout.h"
class QWidget;
namespace mygis {
QString reviewSheet(QWidget*,const Layout&,const QVector<LayoutCheck>& checks,const QImage& thumbnail);
}
