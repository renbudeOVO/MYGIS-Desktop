#pragma once
#include "core/model.h"
#include <optional>

namespace mygis {
constexpr int MaxMaps = 32;
const MapState& mapAt(const Project& p,int index);
MapState& mapAt(Project& p,int index);
void switchMap(Project& project,int index);
QString availableMapName(const Project& project,QString base={});
void appendMap(Project& project,const QString& name,bool duplicate);
void renameMap(Project& project,int index,const QString& name);
void eraseMap(Project& project,int index);
void moveMap(Project& project,int from,int to);
void copyLayersToMap(Project& project,int index,const QVector<QUuid>& layerIds);

struct LayerBranch {
    QUuid group; // null means a single loose layer
    QVector<QUuid> children;
    bool operator==(const LayerBranch&) const = default;
};
using LayerTree=QVector<LayerBranch>;
LayerTree layerTree(const MapState& map);
void applyTree(MapState& map,const LayerTree& order);
void syncGroups(MapState& map);
QUuid newGroup(MapState& map,const QString& name,const QVector<QUuid>& members={});
void ungroup(MapState& map,QUuid id);
void assignGroup(MapState& map,const QVector<QUuid>& ids,QUuid target);
void setGroupEnabled(MapState& map,QUuid id,bool enabled);
void renameGroup(MapState& map,QUuid id,const QString& name);
void organizeLayers(MapState& map);
void isolateLayers(MapState& map,const QVector<QUuid>& layers);
void restoreVisibility(MapState& map);
void moveLayer(MapState& map,QUuid id,const QString& command);
void revealLayer(MapState& map,QUuid id);
} // namespace mygis
