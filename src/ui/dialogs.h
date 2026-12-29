#pragma once
#include "core/model.h"
#include <optional>
#include <functional>
class QWidget;
class QToolButton;
namespace mygis {
Layer registrationDialog(QWidget* parent,const Project& map,const Layer& image,QString& record);
Layer importTable(QWidget* host,const Project& project,const QString& file,bool* matchInfer=nullptr);
bool editStyle(QWidget* host,Layer& layer,const Project* context=nullptr);
bool reliefDialog(QWidget* parent,Project& scene);
bool mapPaletteDialog(QWidget* parent,Project& scene);
void layerInfo(QWidget* host,const Layer& layer);
void statistics(QWidget* host,const Layer& layer);
std::optional<Layer> profileDialog(QWidget* parent,const Project& project);
QString vectorExportDialog(QWidget* host,const Project& scene,const Layer* active);
void compareLayers(QWidget* parent,const Project& scene);
std::optional<QJsonObject> exportLayout(QWidget* host,const Project& project,const QString& name,
                                        QString* exported=nullptr);
QString guide(QWidget* host,const QString& topic={});
QToolButton* contextHelp(QWidget* dialog,const QString& topic);
QToolButton* contextHelp(QWidget* dialog,std::function<QString()> topic);
}
