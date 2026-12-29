#pragma once
#include "map/layout.h"
namespace mygis {
struct AreaOptions {
    QUuid layer;
    int field=-1;
    QVector<int> rows;
    QString title="{名称}  ·  {图名}";
    double margin=.10;
    bool uniform=false,emphasize=true;
};
bool isAreaIndex(const Layer& layer);
QString areaName(const Layer& layer,int field,int row);
QString areaTitle(const QString& pattern,const QString& area,const QString& map,int row);
QVector<BookPage> areaPages(const Project& scene,const Layout& page,const AreaOptions& series);
}
