#pragma once
#include "core/model.h"
class QWidget;
namespace mygis {
Layer importTable(QWidget* host,const Project& project,const QString& file,bool* matchInfer=nullptr);
bool editStyle(QWidget* host,Layer& layer);
void layerInfo(QWidget* host,const Layer& layer);
void statistics(QWidget* host,const Layer& layer);
void exportLayout(QWidget* host,const Project& project,const QString& name);
void guide(QWidget* host);
}
