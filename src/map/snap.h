#pragma once
#include "map/renderer.h"

namespace mygis {
enum class Snap { Off, ActiveVertices, VisibleVertices, VisibleEdges };
struct Candidate {
    QPointF position;
    QString layer;
    bool edge=false;
};
std::optional<Candidate> snapTo(const Project& scene,const DisplayCache& cache,QPointF position,
                                double tolerance,Snap mode,bool movingVertex);
}
