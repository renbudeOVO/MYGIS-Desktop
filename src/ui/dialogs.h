#pragma once
#include "core/model.h"
class QWidget;
namespace mygis {
Layer registrationDialog(QWidget* parent,const Project& map,const Layer& image,QString& record);
Layer importTable(QWidget* host,const Project& project,const QString& file,bool* matchInfer=nullptr);
bool editStyle(QWidget* host,Layer& layer);
void layerInfo(QWidget* host,const Layer& layer);
void statistics(QWidget* host,const Layer& layer);
void compareLayers(QWidget* parent,const Project& scene);
void exportLayout(QWidget* host,const Project& project,const QString& name);
void guide(QWidget* host);
}
