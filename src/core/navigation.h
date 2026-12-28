#pragma once
#include "core/model.h"
#include <optional>

namespace mygis {
class ViewTrail {
    QVector<QRectF> views;
    int index=-1;
public:
    void reset(QRectF bounds={});
    void visit(QRectF bounds,bool merge=false);
    std::optional<QRectF> move(int offset);
};

enum class SearchScope {Visible,All,Active};
struct Place {
    QUuid layer;
    int row=-1;
    int bookmark=-1;
    QString title,source,details;
};
struct PlaceList {
    QVector<Place> results;
    bool more=false;
    QString error;
};
PlaceList findPlaces(const Project& project,const QString& query,SearchScope scope,int limit=200);
}
