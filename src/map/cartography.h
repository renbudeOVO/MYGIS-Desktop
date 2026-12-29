#pragma once
#include "core/model.h"
#include <QMap>
namespace mygis {
struct MapTheme {
    QString id,title,summary;
    QColor paper,water,park,street,building,land,ink,accent;
    QVector<QColor> lines;
    QString relief;
};
const QVector<MapTheme>& mapThemes();
QString guessRole(const Layer& layer);
QColor roleColor(const MapTheme& theme,const QString& role);
struct ThemeOptions {
    bool visibleOnly=true,keepCategories=false,legibility=true;
    QMap<QUuid,QString> role;
};
void applyTheme(MapState& map,const MapTheme& theme,const ThemeOptions& options);
}
