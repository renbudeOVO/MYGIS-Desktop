#pragma once
#include "map/layout.h"
class QWidget;
namespace mygis {
QString exportBook(QWidget* parent,const Project& p,const Layout& page);
}
