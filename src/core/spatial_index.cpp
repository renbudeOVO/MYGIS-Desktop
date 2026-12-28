#include "core/spatial_index.h"
#include "core/context.h"
#include "core/geo.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace mygis {
SpatialIndex::SpatialIndex(const VectorData& layer) {
    entries.reserve(layer.features.size());
    for (int i=0;i<layer.features.size();++i) {
        const auto& g=layer.features.at(i).geom;
        if (present(g)) entries.push_back({boundsOf(g),i});
    }
    if (!entries.empty()) build(0,int(entries.size()));
}
SpatialIndex::SpatialIndex(const std::vector<OGREnvelope>& boxes) {
    entries.reserve(boxes.size());
    for(int i=0;i<int(boxes.size());++i)entries.push_back({boxes[i],i});
    if(!entries.empty())build(0,int(entries.size()));
}
int SpatialIndex::build(int first,int last) {
    progress();
    Node n{{},first,last};
    for (int i=first;i<last;++i) n.box.Merge(entries[i].box);
    int k=int(nodes.size());
    nodes.push_back(n);
    if (last-first>10) {
        const int mid=first+(last-first)/2;
        bool splitX=n.box.MaxX-n.box.MinX>=n.box.MaxY-n.box.MinY;
        std::nth_element(entries.begin()+first,entries.begin()+mid,entries.begin()+last,
            [splitX](const Entry& a,const Entry& b) {
                if (splitX) return a.box.MinX+a.box.MaxX<b.box.MinX+b.box.MaxX;
                return a.box.MinY+a.box.MaxY<b.box.MinY+b.box.MaxY;
            });
        int left=build(first,mid),right=build(mid,last);
        nodes[k].left=left; nodes[k].right=right;
    }
    return k;
}

QVector<int> SpatialIndex::query(const OGREnvelope& box) const {
    QVector<int> hits;
    if (nodes.empty()) return hits;
    auto search=[&](auto&& recurse,int index)->void {
        const auto& n=nodes[index];
        if (!n.box.Intersects(box)) return;
        if (n.left<0) {
            for (int j=n.first;j<n.last;++j)
                if (entries[j].box.Intersects(box)) hits.append(entries[j].row);
        } else {
            recurse(recurse,n.left); recurse(recurse,n.right);
        }
    };
    search(search,0);
    std::sort(hits.begin(),hits.end());
    return hits;
}

void SpatialIndex::pointNeighbors(double x,double y,double radius,int maximum,std::vector<Neighbor>& out) const {
    out.clear();
    if(nodes.empty()||maximum<1||!(radius>0))return;
    const auto k=size_t(maximum);
    double limit=radius*radius;
    auto distance=[&](const OGREnvelope& e){
        const double dx=std::max({0.,e.MinX-x,x-e.MaxX}),dy=std::max({0.,e.MinY-y,y-e.MaxY});
        return dx*dx+dy*dy;
    };
    auto visit=[&](auto&& recurse,int index)->void{
        const auto& n=nodes[index];
        if(n.left<0){
            for(int j=n.first;j<n.last;++j) {
                const auto& p=entries[j];
                const double dx=p.box.MinX-x,dy=p.box.MinY-y;
                Neighbor candidate{dx*dx+dy*dy,p.row};
                if(candidate.first>limit)continue;
                if(out.size()==k) {
                    if(candidate>=out.front())continue;
                    std::pop_heap(out.begin(),out.end());
                    out.pop_back();
                }
                out.push_back(candidate);
                std::push_heap(out.begin(),out.end());
                if(out.size()==k)limit=out.front().first;
            }
            return;
        }
        int a=n.left,b=n.right;
        double da=distance(nodes[a].box),db=distance(nodes[b].box);
        if(da>db){std::swap(da,db);std::swap(a,b);}
        if(da<=limit)recurse(recurse,a);
        if(db<=limit)recurse(recurse,b);
    };
    visit(visit,0);
    std::sort_heap(out.begin(),out.end());
}

std::pair<int,double> SpatialIndex::nearest(const Geometry& geom, const VectorData& indexed) const {
    int best=-1;
    double d=std::numeric_limits<double>::infinity();
    if (nodes.empty() || !present(geom)) return {best,d};
    const auto box=boundsOf(geom);
    auto lowerBound=[&](const OGREnvelope& e) {
        return std::hypot(std::max({0.,e.MinX-box.MaxX,box.MinX-e.MaxX}),
                          std::max({0.,e.MinY-box.MaxY,box.MinY-e.MaxY}));
    };
    using Item=std::pair<double,int>;
    std::priority_queue<Item,std::vector<Item>,std::greater<Item>> queue;
    queue.emplace(0,0);
    while (!queue.empty()) {
        progress();
        auto [lower,index]=queue.top();queue.pop();
        if (lower>d) break;
        const auto& n=nodes[index];
        if (n.left<0) {
            for (int j=n.first;j<n.last;++j) {
                const auto& entry=entries[j];
                if (lowerBound(entry.box)>d) continue;
                const double distance=geom->Distance(indexed.features.at(entry.row).geom.get());
                if (distance<0 || !std::isfinite(distance)) problem("距离计算失败，请检查几何。",true);
                if (distance<d || (distance==d && entry.row<best)) { best=entry.row; d=distance; }
            }
        } else for (int child:{n.left,n.right}) {
            auto lb=lowerBound(nodes[child].box);
            if (lb<=d) queue.emplace(lb,child);
        }
    }
    return {best,d};
}
}
