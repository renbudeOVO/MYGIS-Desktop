#include "raster_fixture.h"
#include "core/maps.h"
#include "core/portable.h"
#include "core/project.h"
#include "core/sources.h"
#include "map/legend.h"
#include <QJsonArray>
#include <QJsonDocument>

using namespace mygis;
using namespace fixture;

void run(){
    QTemporaryDir tmp;CHECK(tmp.isValid());
    QDir d(tmp.path());CHECK(d.mkdir("原始数据"));
    auto raster=grid(d.filePath("原始数据/高程.tif"));
    Layer point;point.embedded=true;point.name="学校";point.data=points();point.data.geometryType=wkbPoint;
    auto areas=point;areas.id=QUuid::createUuid();areas.name="各区";areas.data=parcels();
    areas.visible=false;areas.data.geometryType=wkbMultiPolygon;
    auto height=openLayer(raster.path,true);
    Project p;p.layers={point,areas,height};p.active=point.id;p.crs=point.crs();
    p.view={113,29,2,2};p.mapName="城市";p.history<<"仅内部";
    p.bookmarks<<Bookmark{"学校",point.crs(),p.view};
    p.printLayout={{"title","公共服务"}};p.relief={{"vertical",2.5}};
    auto group=newGroup(p,"公共设施",{point.id,areas.id});
    auto empty=newGroup(p,"预留组");
    CHECK(layerTree(p).size()==3);
    FAILS(newGroup(p,"公共设施"));FAILS(renameGroup(p,empty,"  "));
    auto original=layerTree(p);auto broken=original;broken.removeLast();
    FAILS(applyTree(p,broken));CHECK(layerTree(p)==original);
    setGroupEnabled(p,group,false);
    CHECK(!p.layers[0].shown()&&p.layers[0].visible&&!p.layers[1].visible);
    CHECK(layerLegend(p.layers[0]).isEmpty());
    assignGroup(p,{height.id},group);CHECK(!p.layers.last().shown());
    assignGroup(p,{height.id},{});CHECK(p.layers.first().id==height.id&&p.layers.first().shown());
    setGroupEnabled(p,group,true);CHECK(p.layers[1].shown()&&!p.layers[2].shown());
    setGroupEnabled(p,group,false);
    p.groups.last().folded=true;
    auto isolate=p;
    FAILS(isolateLayers(isolate,{}));FAILS(isolateLayers(isolate,{QUuid::createUuid()}));
    isolateLayers(isolate,{areas.id,point.id});
    CHECK(!isolate.layers.first().shown()&&isolate.layers[1].shown()&&isolate.layers[2].shown());
    isolateLayers(isolate,{areas.id});
    CHECK(!isolate.layers[1].shown()&&isolate.layers[2].shown());
    auto onlyPath=d.filePath("临时独显.mygis");
    saveProject(isolate,onlyPath);auto reopened=readProject(onlyPath);
    CHECK(reopened.priorGroups==isolate.priorGroups);
    CHECK(reopened.priorLayers.size()==3&&reopened.layers[2].shown());
    restoreVisibility(reopened);
    CHECK(reopened.priorGroups.isEmpty()&&reopened.priorLayers.isEmpty());
    for(int i=0;i<p.layers.size();++i)CHECK(reopened.layers[i].shown()==p.layers[i].shown()&&
        reopened.layers[i].visible==p.layers[i].visible);
    CHECK(reopened.groups==p.groups);
    const auto firstId=p.mapId;
    appendMap(p,"地形",true);
    const auto terrain=p.mapId;
    CHECK(p.mapIndex==1&&p.mapCount()==2&&p.mapId!=firstId);
    p.view={114.0,30.0,.08,.04};p.printLayout["title"]="山地";p.background="#fcf7e5";
    p.layers[1].data.features[0].values[0]="站点";
    p.layers[1].symbol.color=QColor("#e12b56");
    revealLayer(p,point.id);
    switchMap(p,0);CHECK(p.mapId==firstId&&p.view.width()==2);
    CHECK(p.layers[1].data.features[0].values[0]=="北站"&&!p.layers[1].shown());
    CHECK(p.printLayout["title"]=="公共服务");
    appendMap(p,"空地图",false);CHECK(p.layers.isEmpty()&&p.mapIndex==2);
    FAILS(appendMap(p," 地形 ",false));FAILS(switchMap(p,8));
    switchMap(p,1);copyLayersToMap(p,2,{point.id,height.id});
    CHECK(mapAt(p,2).layers.size()==2&&mapAt(p,2).layers[0].id!=height.id);
    CHECK(mapAt(p,2).layers[1].groupId.isNull()&&mapAt(p,2).layers[1].shown());
    moveMap(p,2,0);CHECK(p.mapIndex==2&&mapAt(p,0).mapName=="空地图");
    auto path=d.filePath("三个地图.mygis");
    saveProject(p,path);
    auto q=readProject(path);
    CHECK(q.mapCount()==3&&q.mapIndex==2&&q.mapId==terrain);
    CHECK(q.background==QColor("#fcf7e5")&&q.relief["vertical"]==2.5&&q.view==p.view);
    CHECK(q.layers[1].symbol.color==QColor("#e12b56")&&q.printLayout["title"]=="山地");
    CHECK(mapAt(q,1).groups==mapAt(p,1).groups&&!mapAt(q,1).layers[1].shown());
    CHECK(mapAt(q,1).bookmarks.size()==1&&mapAt(q,1).history.size()==1);
    CHECK(layerTree(mapAt(q,1))==layerTree(mapAt(p,1)));
    const auto start=QJsonDocument::fromJson(read(path)).object();
    auto badPath=d.filePath("损坏.mygis");
    auto invalid=[&](QJsonObject obj){
        write(badPath,QJsonDocument(obj).toJson());FAILS(readProject(badPath));
    };
    auto bad=start;bad["mapIndex"]=5;invalid(bad);
    bad=start;bad["mapName"]=mapAt(p,0).mapName;invalid(bad);
    bad=start;bad["mapId"]=mapAt(p,0).mapId.toString();invalid(bad);
    auto entries=start["layers"].toArray();auto layer=entries[1].toObject();
    layer["group"]=QUuid::createUuid().toString();entries[1]=layer;bad=start;bad["layers"]=entries;invalid(bad);
    auto old=start;old["version"]=2;old.remove("groups");old.remove("otherMaps");old.remove("mapIndex");
    write(badPath,QJsonDocument(old).toJson());auto v2=readProject(badPath);
    CHECK(v2.importedV2&&v2.mapCount()==1&&v2.groups.isEmpty()&&v2.layers.size()==3);
    eraseMap(q,2);CHECK(q.mapIndex==1&&q.mapId==firstId);
    eraseMap(q,0);CHECK(q.mapIndex==0&&q.mapId==firstId);
    FAILS(eraseMap(q,0));
    ungroup(q,group);CHECK(q.layers.size()==3&&q.groups.size()==1&&q.layers[1].shown());
    organizeLayers(q);CHECK(q.groups.size()==3&&q.layers[0].id==height.id);
    moveLayer(q,point.id,"up");CHECK(q.layers[0].id==point.id);layerTree(q);
    auto pack=packProject(p,d.filePath("交付"),{false,false});
    CHECK(QDir(d.filePath("交付/rasters")).entryList({"*.tif"},QDir::Files).size()==1);
    CHECK(d.rename("交付","迁移后"));CHECK(d.rename("原始数据","源已移动"));
    CHECK(!changedFiles(p).isEmpty());FAILS(readProject(path));
    auto restored=readProject(d.filePath("迁移后/交付.mygis"));
    CHECK(restored.mapCount()==3&&restored.mapIndex==2&&restored.history.isEmpty());
    CHECK(mapAt(restored,1).layers.size()==1&&mapAt(restored,1).history.isEmpty());
    CHECK(restored.layers.size()==2&&restored.layers[0].image.path.contains("迁移后"));
    CHECK(restored.layers[1].data.features[0].values[0]=="站点");
    puts("Verified map isolation, group visibility, layer order, v2 import, v3 validation and portable relocation.");
}
GIS_TESTS(run)
