#pragma once
#include "map/layout.h"
class QWidget;
namespace mygis {
QString exportBook(QWidget* parent,const Project& p,const Layout& page);
QString exportAreas(QWidget* parent,const Project& scene,const Layout& page);
QString reviewAreaBook(QWidget* parent,const Project& p,const Layout& page,const QVector<BookPage>& plans);
}
