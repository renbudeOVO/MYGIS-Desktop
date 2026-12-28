#pragma once
#include "core/model.h"
#include <vector>
#include <utility>

namespace mygis {
// Immutable packed binary tree. Store only rectangles and row numbers, never OGR handles.
// Used for visibility, picking, overlay candidates and branch-and-bound nearest queries.
class SpatialIndex {
    struct Entry { OGREnvelope box; int row; };
    struct Node { OGREnvelope box; int first, last; int left=-1, right=-1; };
    std::vector<Entry> entries;
    std::vector<Node> nodes;
    int build(int first,int last);
public:
    explicit SpatialIndex(const VectorData& layer);
    explicit SpatialIndex(const std::vector<OGREnvelope>& boxes);
    QVector<int> query(const OGREnvelope& box) const;
    std::pair<int,double> nearest(const Geometry& geom, const VectorData& indexed) const;
};
}
