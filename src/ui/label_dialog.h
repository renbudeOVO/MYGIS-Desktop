#pragma once
#include "map/label_edit.h"
#include <optional>
class QWidget;
namespace mygis {
LabelEdit currentLabel(const LabelSpot& spot,const LabelEdits& edits);
std::optional<LabelEdit> editPrintLabel(QWidget* host,const LabelSpot& spot,const LabelEdits& edits);
std::optional<LabelEdits> reviewLabels(QWidget* host,const Project& scene,LabelEdits edits);
}
