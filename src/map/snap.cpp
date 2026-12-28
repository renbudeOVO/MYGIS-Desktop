#include "map/snap.h"
#include "core/edit.h"
#include <cmath>
#include <stdexcept>

namespace mygis {
std::optional<Candidate> snapTo(const Project& scene,const DisplayCache& cache,QPointF position,
                               double tolerance,Snap mode,bool movingVertex){
    if(mode==Snap::Off||tolerance<=0)return std::nullopt;
    OGREnvelope window;
    window.MinX=position.x()-tolerance;window.MaxX=position.x()+tolerance;
    window.MinY=position.y()-tolerance;window.MaxY=position.y()+tolerance;
    std::optional<Candidate> best;
    auto find=[&](bool edge){
        double distance=tolerance;
        for(auto& layer:scene.layers){
            if(!layer.visible||layer.raster||layer.opacity<=0)continue;
            if(layer.id!=scene.active&&(mode==Snap::ActiveVertices||scene.crs.isEmpty()))continue;
            auto draw=cache.value(layer.id);
            // A pending redraw may contain an older snapshot of this feature.
            if(!draw||!draw->index||draw->mapCrs!=scene.crs||draw->source.crs!=layer.data.crs||
               draw->source.features.constData()!=layer.data.features.constData())continue;
            for(auto row:draw->index->query(window)){
                if(movingVertex&&layer.id==scene.active&&layer.selected.contains(row))continue;
                try{
                    auto point=nearestLocation(draw->map.features.at(row).geom,position,distance,edge);
                    if(!point)continue;
                    auto delta=*point-position;double d=std::hypot(delta.x(),delta.y());
                    if(best&&d>=distance)continue;
                    best=Candidate{*point,layer.name,edge};distance=d;
                    if(!distance)return;
                }catch(const std::runtime_error&){
                    // Circular strings and other unsupported edit types are skipped.
                }
            }
        }
    };
    find(false);
    if(!best&&mode==Snap::VisibleEdges)find(true);
    return best;
}
}
