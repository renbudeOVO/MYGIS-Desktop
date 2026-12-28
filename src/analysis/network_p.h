#pragma once
#include "analysis/route.h"
#include "core/geo.h"
#include <geodesic.h>
#include <QHash>
#include <vector>

namespace mygis::network {
constexpr int forward=1,backward=2,both=3;
struct Edge {int to,source;double meters,seconds;};
struct Node {
    QPointF xy,lonlat;
    std::vector<Edge> edges;
    QString level;
    QPointF extension;
};
struct Section {
    int start,end,source,allowed;
    double meters,seconds,reverseSeconds;
};

struct Network {
    OGRSpatialReference crs;
    Transform toWgs;
    geod_geodesic earth{};
    double tolerance,exact;
    std::vector<Node> nodes;
    std::vector<Section> sections;
    QVector<int> ids;
    QHash<std::pair<qint64,qint64>,QVector<int>> bins;

    Network(const OGRSpatialReference& sr,double radius);
    int node(QPointF xy,bool merge,const QString& level,QPointF extension);
    void connect(int a,int b,int source,int allowed,double speed,double reverseSpeed,bool keep);
    void travel(int a,int b,bool fastest,RouteResult& result,OGRLineString& output)const;
};
Network prepare(const VectorData& lines,const QVector<QPointF>& stops,const QString& stopCrs,
                const RouteOptions& options,NetworkStats& stats,bool service=false,bool reverse=false);
}
