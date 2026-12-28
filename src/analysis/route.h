#pragma once
#include "core/model.h"

namespace mygis {
struct RouteOptions {
    // Field indices in the input data; -1 means the restriction is disabled.
    int direction=-1,level=-1,speed=-1;
    QStringList forward{"F","yes","1","true","FT","正向"};
    QStringList reverse{"T","-1","TF","反向"};
    QStringList both{"B","no","0","false","both","双向"};
    QStringList closed{"closed","禁止"};
    bool unknownAsBoth=false;
    bool connectCrossings=false;
    bool fastest=false;
    double fallbackSpeed=30; // km/h
    double snapRadius=100;    // m
    double joinTolerance=.01;// m
};

struct RouteResult {
    VectorData path;
    QVector<int> traversed; // source row numbers, adjacent runs coalesced
    QVector<double> offsets;
    int nodes=0,segments=0,unknown=0,fallback=0;
    double meters=0,minutes=0;
};

// Stops may lie anywhere along a link. A route visits them in the order given.
// Snapping and topology use local projected coordinates. Arc costs use WGS 84
// ellipsoid lengths. Access distances from a click to a street are not included.
RouteResult shortestPath(const VectorData& lines,const QVector<QPointF>& stops,
                         const QString& stopCrs,const RouteOptions& options={});
}
