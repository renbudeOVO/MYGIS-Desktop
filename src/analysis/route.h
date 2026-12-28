#pragma once
#include "core/model.h"

namespace mygis {
struct RouteOptions {
    // Field indices in the input data; -1 means the restriction is disabled.
    int direction=-1,level=-1,speed=-1,reverseSpeed=-1; // reverse inherits speed if omitted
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

struct NetworkStats {
    QVector<double> offsets; // projection distance to the snapped road in metres, -1 for unsnapped
    int nodes=0,segments=0,unknown=0,fallback=0;
};
struct RouteResult : NetworkStats {
    VectorData path;
    QVector<int> traversed; // source row numbers, adjacent runs coalesced
    double meters=0,minutes=0;
};

// Stops may lie anywhere along a link. A route visits them in the order given.
// Snapping and topology use local projected coordinates. Arc costs use WGS 84
// ellipsoid lengths. Access distances from a click to a street are not included.
RouteResult shortestPath(const VectorData& lines,const QVector<QPointF>& stops,
                         const QString& stopCrs,const RouteOptions& options={});

struct ServiceResult : NetworkStats {
    VectorData streets,facilities,locations;
    int attached=0,within=0,reached=0;
    double streetMeters=0;
};

// Reachable portions of road segments. Opposite directions on one segment
// never count the same distance twice. The budget is in metres, or minutes
// in time mode. Inbound means travel toward the nearest facility. Optional
// query points receive the least cost even when the budget is exceeded.
ServiceResult serviceNetwork(const VectorData& roads,const VectorData& facilities,
                             double limit,bool inbound,const RouteOptions& options={},
                             const VectorData* locations=nullptr);
} // namespace mygis
