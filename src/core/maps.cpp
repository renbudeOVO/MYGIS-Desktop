#include "core/maps.h"
#include "core/project.h"
#include "core/geo.h"
#include "core/context.h"
#include <QHash>
#include <algorithm>

namespace mygis {
namespace {
void requireIndex(const Project& p,int index){
    if(index<0||index>=p.mapCount())problem("找不到要操作的地图。");
}
QString cleanName(const QString& input) {
    auto name=input.simplified();
    if(name.isEmpty()||name.size()>64)problem("请填写 1 到 64 个字符的名称。");
    return name;
}
void verifyMapName(const Project& p,const QString& value,int except=-1){
    for(int i=0;i<p.mapCount();++i)
        if(i!=except && mapAt(p,i).mapName.compare(value,Qt::CaseInsensitive)==0)
            problem("工程中已有同名地图，请换一个名称。");
}
auto groupById(MapState& map,QUuid id) {
    auto it=std::find_if(map.groups.begin(),map.groups.end(),[&](const auto& g){return g.id==id;});
    if(it==map.groups.end())problem("图层组已不存在。");
    return it;
}
void verifyGroupName(const MapState& map,const QString& name,QUuid except={}) {
    for(const auto& g:map.groups)if(g.id!=except&&g.name.compare(name,Qt::CaseInsensitive)==0)
        problem("请为图层组选择一个未使用的名称。");
}
QString family(const Layer& l){
    if(l.raster)return l.image.bands==1?"单波段栅格":"多波段影像";
    switch(wkbFlatten(l.data.geometryType)){
    case wkbPoint:case wkbMultiPoint:return l.symbol.pointSize==0?"文字标注":"点图层";
    case wkbLineString:case wkbMultiLineString:return "线图层";
    case wkbPolygon:case wkbMultiPolygon:return "面图层";
    default:return "其他矢量";
    }
}
}

const MapState& mapAt(const Project& p,int i) {
    requireIndex(p,i);
    return i==p.mapIndex?static_cast<const MapState&>(p):p.otherMaps.at(i-(i>p.mapIndex));
}
MapState& mapAt(Project& p,int i) {
    requireIndex(p,i);
    return i==p.mapIndex?static_cast<MapState&>(p):p.otherMaps[i-(i>p.mapIndex)];
}
void switchMap(Project& p,int i) {
    requireIndex(p,i);
    if(p.mapIndex==i)return;
    auto& active=static_cast<MapState&>(p);
    p.otherMaps.insert(p.mapIndex,std::move(active));
    active=p.otherMaps.takeAt(i);
    p.mapIndex=i;
}
QString availableMapName(const Project& p,QString base) {
    if(base.trimmed().isEmpty())base="地图";
    base=base.left(56);
    for(int n=1;;++n){
        QString name=base+" "+QString::number(n);
        bool found=false;
        for(int j=0;j<p.mapCount();++j)
            if(!mapAt(p,j).mapName.compare(name,Qt::CaseInsensitive)){found=true;break;}
        if(!found)return name;
    }
}
void renameMap(Project& p,int i,const QString& value) {
    requireIndex(p,i);QString name=cleanName(value);verifyMapName(p,name,i);
    mapAt(p,i).mapName=name;
}
void appendMap(Project& p,const QString& value,bool duplicate) {
    if(p.mapCount()>=MaxMaps)problem("一个工程最多可存放 32 张地图。请新建工程或整理地图。");
    const auto title=cleanName(value);verifyMapName(p,title);
    // Map-scoped IDs preserve layout and legend references on a copy. Qt
    // detaches vector values on edit. Geometry editing always clones first.
    MapState next=duplicate?static_cast<const MapState&>(p):MapState{};
    next.mapId=QUuid::createUuid();next.mapName=title;
    if(duplicate)for(auto& l:next.layers)l.selected.clear();
    p.otherMaps.append(std::move(next));
    switchMap(p,p.mapCount()-1);
}
void eraseMap(Project& p,int i){
    requireIndex(p,i);
    if(p.mapCount()==1)problem("工程至少保留一张地图。");
    if(p.mapIndex==i)switchMap(p,i?i-1:1);
    p.otherMaps.removeAt(i-(i>p.mapIndex));
    if(i<p.mapIndex)--p.mapIndex;
}
void moveMap(Project& p,int from,int to) {
    requireIndex(p,from);requireIndex(p,to);
    if(from==to)return;
    auto& active=static_cast<MapState&>(p);
    const auto id=active.mapId;
    p.otherMaps.insert(p.mapIndex,std::move(active));
    p.otherMaps.move(from,to);
    for(int i=0;i<p.otherMaps.size();++i)if(p.otherMaps.at(i).mapId==id){
        active=p.otherMaps.takeAt(i);p.mapIndex=i;return;
    }
}
void copyLayersToMap(Project& p,int index,const QVector<QUuid>& ids){
    if(index==p.mapIndex)problem("请选择另一张地图。");
    MapState dest=mapAt(std::as_const(p),index);
    QSet<QUuid> wants(ids.begin(),ids.end());
    if(wants.isEmpty())problem("请先选择一个或多个图层。");
    Layers add;
    for(const auto& l:std::as_const(p.layers))if(wants.remove(l.id)){
        if(dest.layers.isEmpty()&&add.isEmpty()&&dest.crs.isEmpty())dest.crs=l.crs();
        if(dest.crs.isEmpty()!=l.crs().isEmpty())problem("两张地图的坐标参考信息不兼容，请先指定源坐标系。");
        checkCompatible(dest,l);
        Layer copy=l;copy.id=QUuid::createUuid();copy.groupId={};copy.groupEnabled=true;
        copy.selected.clear();add.push_back(std::move(copy));
    }
    if(!wants.isEmpty())problem("部分图层已不存在。");
    dest.active=add.first().id;dest.layers=add+dest.layers;
    mapAt(p,index)=std::move(dest);
}

// Project.layers is the one authoritative drawing stack. All group members are
// contiguous and ordered exactly as painted, including when a group is closed.
LayerTree layerTree(const MapState& map) {
    QSet<QUuid> ids,used,groups;
    for(const auto& g:map.groups){
        if(g.id.isNull()||groups.contains(g.id))problem("图层组编号重复或无效。");
        groups.insert(g.id);
    }
    LayerTree tree;
    for(const auto& layer:map.layers){
        if(layer.id.isNull()||ids.contains(layer.id)||groups.contains(layer.id))
            problem("地图内的图层编号无效。");
        ids.insert(layer.id);
        const auto id=layer.groupId;
        if(id.isNull()){tree<<LayerBranch{{},{layer.id}};continue;}
        if(!groups.contains(id))problem("图层所引用的分组不存在。");
        if(tree.isEmpty()||tree.last().group!=id){
            if(used.contains(id))problem("同组图层必须相邻，图层顺序存在冲突。");
            used.insert(id);tree<<LayerBranch{id,{}};
        }
        tree.last().children<<layer.id;
    }
    QVector<LayerGroup> empty;
    for(const auto& g:map.groups)if(!used.contains(g.id))empty<<g;
    std::stable_sort(empty.begin(),empty.end(),[](auto& a,auto& b){return a.slot<b.slot;});
    for(const auto& g:empty)tree.insert(std::clamp(g.slot,0,int(tree.size())),LayerBranch{g.id,{}});
    return tree;
}
void syncGroups(MapState& map) {
    if(!map.priorLayers.isEmpty()){
        QSet<QUuid> present;
        for(const auto& l:std::as_const(map.layers))present.insert(l.id);
        map.priorLayers.removeIf([&](const auto& it){return !present.contains(it.key());});
        if(map.priorLayers.isEmpty())map.priorGroups.clear();
    }
    QHash<QUuid,bool> enabled;
    for(const auto& g:std::as_const(map.groups))enabled.insert(g.id,g.visible);
    for(int i=0;i<map.layers.size();++i) {
        const auto& layer=map.layers.at(i);
        const bool on=layer.groupId.isNull()||enabled.value(layer.groupId,true);
        if(layer.groupEnabled!=on)map.layers[i].groupEnabled=on;
    }
}
void applyTree(MapState& map,const LayerTree& tree) {
    QHash<QUuid,int> layers,groups;
    for(int i=0;i<map.layers.size();++i)layers.insert(map.layers.at(i).id,i);
    for(int i=0;i<map.groups.size();++i)groups.insert(map.groups.at(i).id,i);
    QVector<LayerGroup> nextGroups;
    Layers ordered;
    for(int row=0;row<tree.size();++row){
        const auto& node=tree.at(row);
        if(!node.group.isNull()) {
            if(!groups.contains(node.group))problem("图层组不能重复或嵌套。");
            auto g=map.groups.at(groups.take(node.group));g.slot=row;nextGroups<<g;
        }else if(node.children.size()!=1)problem("请将未分组的图层逐项放在根目录中。");
        for(auto id:node.children){
            if(!layers.contains(id))problem("图层已改变，请重新拖动。");
            Layer l=map.layers.at(layers.take(id));l.groupId=node.group;
            ordered.append(std::move(l));
        }
    }
    if(!layers.isEmpty()||!groups.isEmpty())problem("重新排列后图层或分组不完整。");
    map.layers=std::move(ordered);map.groups=std::move(nextGroups);
    syncGroups(map);
}

void assignGroup(MapState& map,const QVector<QUuid>& ids,QUuid target) {
    const QSet<QUuid> wanted(ids.cbegin(),ids.cend());
    if(wanted.isEmpty())return;
    auto tree=layerTree(map);
    QVector<QUuid> moving;
    for(auto& branch:tree){
        for(auto id:std::as_const(branch.children))if(wanted.contains(id))moving<<id;
        branch.children.removeIf([&](auto id){return wanted.contains(id);});
    }
    if(moving.size()!=wanted.size())problem("部分待移动的图层已不存在。");
    tree.removeIf([](const auto& b){return b.group.isNull()&&b.children.isEmpty();});
    if(target.isNull()){
        for(int i=int(moving.size())-1;i>=0;--i)tree.prepend(LayerBranch{{},{moving[i]}});
    }else{
        auto branch=std::find_if(tree.begin(),tree.end(),[&](auto& b){return b.group==target;});
        if(branch==tree.end())problem("未找到目标组。");
        branch->children+=moving;
        groupById(map,target)->folded=false;
    }
    applyTree(map,tree);
}
QUuid newGroup(MapState& map,const QString& value,const QVector<QUuid>& ids) {
    const auto title=cleanName(value);verifyGroupName(map,title);
    auto tree=layerTree(map);
    QSet<QUuid> members(ids.cbegin(),ids.cend());
    LayerGroup group;group.name=title;LayerBranch branch{group.id,{}};
    int at=-1;
    for(int i=0;i<tree.size();++i){
        for(auto id:std::as_const(tree[i].children))if(members.contains(id)){
            if(at<0)at=i;
            branch.children<<id;
        }
        tree[i].children.removeIf([&](auto id){return members.contains(id);});
    }
    if(branch.children.size()!=members.size())problem("部分图层已移除，请重新选择。");
    tree.insert(std::max(at,0),branch);
    tree.removeIf([](const auto& b){return b.group.isNull()&&b.children.isEmpty();});
    map.groups<<group;
    applyTree(map,tree);
    return group.id;
}
void renameGroup(MapState& map,QUuid id,const QString& title){
    const auto name=cleanName(title);verifyGroupName(map,name,id);
    groupById(map,id)->name=name;
}
void ungroup(MapState& map,QUuid id) {
    auto tree=layerTree(map);
    auto item=groupById(map,id);
    map.groups.erase(item);
    LayerTree result;
    for(const auto& branch:tree){
        if(branch.group!=id)result<<branch;
        else for(auto layer:branch.children)result<<LayerBranch{{},{layer}};
    }
    applyTree(map,result);
}
void setGroupEnabled(MapState& map,QUuid id,bool value) {
    groupById(map,id)->visible=value;syncGroups(map);
}
void revealLayer(MapState& map,QUuid id) {
    for(auto& layer:map.layers)if(layer.id==id){
        layer.visible=true;
        if(!layer.groupId.isNull())setGroupEnabled(map,layer.groupId,true);
        return;
    }
}
void isolateLayers(MapState& map,const QVector<QUuid>& layers){
    QSet<QUuid> selected(layers.cbegin(),layers.cend());
    if(selected.isEmpty())problem("请选择需要单独查看的图层。");
    auto pending=selected;
    for(const auto& l:std::as_const(map.layers))pending.remove(l.id);
    if(!pending.isEmpty())problem("目标图层已移除，请重新选择。");
    // Keep the first snapshot across repeated solo actions, including the
    // independent child switch of every layer in a currently hidden group.
    for(auto& group:map.groups){
        if(!map.priorGroups.contains(group.id))map.priorGroups.insert(group.id,group.visible);
        group.visible=true;
    }
    for(auto& l:map.layers){
        if(!map.priorLayers.contains(l.id))map.priorLayers.insert(l.id,l.visible);
        l.visible=selected.contains(l.id);
    }
    syncGroups(map);
}
void restoreVisibility(MapState& map){
    for(auto& g:map.groups)g.visible=map.priorGroups.value(g.id,g.visible);
    for(auto& l:map.layers)l.visible=map.priorLayers.value(l.id,l.visible);
    map.priorGroups.clear();map.priorLayers.clear();syncGroups(map);
}
void organizeLayers(MapState& map) {
    // Merge only neighbours. Sorting all vectors or rasters by type can change
    // masking and label priority even if none of the visibility flags changes.
    QHash<QString,int> counts;
    map.groups.clear();
    QString last;
    for(auto& layer:map.layers) {
        auto kind=family(layer);
        if(kind!=last){
            int n=++counts[kind];
            LayerGroup group;group.name=n>1?kind+" "+QString::number(n):kind;
            group.slot=int(map.groups.size());map.groups<<group;last=kind;
        }
        layer.visible=layer.shown();layer.groupEnabled=true;
        layer.groupId=map.groups.constLast().id;
    }
}
void moveLayer(MapState& map,QUuid id,const QString& command) {
    int index=-1;
    for(int i=0;i<map.layers.size();++i)if(map.layers.at(i).id==id){index=i;break;}
    if(index<0)return;
    int dest=index+(command=="up"?-1:1);
    if(command=="top")dest=0;
    if(command=="bottom")dest=int(map.layers.size())-1;
    if(dest==index||dest<0||dest>=map.layers.size())return;
    const auto original=map.layers.at(index).groupId;
    const auto other=map.layers.at(dest).groupId;
    if((command=="top"||command=="bottom")&&original!=other)map.layers[index].groupId={};
    else map.layers[index].groupId=other;
    map.layers.move(index,dest);syncGroups(map);
}
} // namespace mygis
