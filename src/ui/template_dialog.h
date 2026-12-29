#pragma once
#include "map/layout.h"
#include <optional>
class QWidget;
namespace mygis {
std::optional<Layout> templateDialog(QWidget* parent,const Project& scene,const Layout& current,bool saving);
}
