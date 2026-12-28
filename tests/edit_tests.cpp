#include "check.h"
#include "core/edit.h"
#include "core/project.h"
#include "map/snap.h"
#include "core/vector_io.h"
#include <QLineF>

using namespace fixture;
void run() {
    auto g=parcels().features.first().geom;
    auto all=vertices(g);CHECK(all.size()==8);
    Transform xy("4326","32650");
    auto shifted=shiftedVertex(g,"4326","32650",xy(all[4])+QPointF(0.,.7),xy(QPointF(114.006,30.006)),2.);
    CHECK(vertices(g)==all);
    CHECK(shifted->IsValid());
    CHECK(shifted->toPolygon()->getInteriorRing(0)->get_IsClosed());
    CHECK(QLineF(vertices(shifted)[4],QPointF(114.006,30.006)).length()<1e-8);
    FAILS(shiftedVertex(g,"4326","4326",all[4],{114.1,30.001},0.001));
    FAILS(shiftedVertex(g,"4326","4326",{0,0},{1,1},.01));
    auto multi=parcels().features.last().geom;
    auto s=shiftedVertex(multi,"4326","4326",{114.05,30},{114.049,30.001},.001);
    CHECK(vertices(s).size()==8 && vertices(s)[4]==QPointF(114.049,30.001));
    CHECK(vertices(s)[0]==vertices(multi)[0]);
    auto z=geometry("LINESTRING ZM (0 0 17 55,1 1 25 30)");
    auto z2=shiftedVertex(z,"","",{0,0},{3,3},.2);
    CHECK(z2->toLineString()->getZ(0)==17 && z2->toLineString()->getM(0)==55);
    auto pt=geometry("POINT(111 29)");
    CHECK(vertices(shiftedVertex(pt,"","",{111,29},{110,29},.01)).first()==QPointF(110,29));
    auto mid=insertedVertex(z,"","",{.49,.51},.05);
    CHECK(vertices(z).size()==2&&vertices(mid).size()==3);
    CHECK(mid->Is3D()&&mid->IsMeasured()&&mid->toLineString()->getZ(1)==21);
    CHECK(mid->toLineString()->getM(1)==42.5&&mid->toLineString()->getM(2)==30);
    CHECK(removedVertex(mid,"","",{.5,.5},.1)->Equals(z.get()));
    FAILS(removedVertex(z,"","",{0,0},.1));FAILS(removedVertex(pt,"","",{111,29},.1));
    FAILS(insertedVertex(z,"","",{0,0},.1));FAILS(insertedVertex(z,"","",{.5,.9},.01));
    FAILS(shiftedVertex(z,"","",{0,0},{1,1},.01));
    auto closing=insertedVertex(multi,"4326","4326",{114.049999,30.005},.0001);
    CHECK(vertices(closing).size()==9&&vertices(closing)[8]==QPointF(114.05,30.005));
    auto first=removedVertex(multi,"4326","4326",{114.05,30},.0001);
    CHECK(vertices(first).size()==7&&first->IsValid()&&vertices(first)[4]==QPointF(114.06,30));
    FAILS(removedVertex(first,"4326","4326",{114.06,30},.0001));
    auto hole=removedVertex(g,"4326","32650",xy(all[4]),.1);
    CHECK(vertices(hole).size()==7&&hole->IsValid());
    CHECK(hole->toPolygon()->getInteriorRing(0)->get_IsClosed());
    CHECK(vertices(g)==all);
    auto line=geometry("MULTILINESTRING((0 0,10 0),(10 10,20 10))");
    CHECK(!nearestLocation(line,{10,5},1,true));
    CHECK(*nearestLocation(line,{3.5,.4},1,true)==QPointF(3.5,0));
    CHECK(!nearestLocation(line,{3.5,.4},1,false));
    CHECK(*nearestLocation(line,{.5,.4},1,false)==QPointF(0,0));
    CHECK(!nearestLocation(line,{-2,.2},1,true));
    auto longlat=geometry("LINESTRING (114 30,114.05 30.5)");
    auto screen=(xy(QPointF(114,30))+xy(QPointF(114.05,30.5)))*.5;
    auto inserted=insertedVertex(longlat,"4326","32650",screen,1.);
    CHECK(vertices(inserted)[1]==QPointF(114.025,30.25));
    Layer roads;roads.name="道路";roads.data.crs="3857";roads.data.geometryType=wkbMultiLineString;
    roads.data.features.append({line,{},1});
    Layer stop;stop.data.crs="4326";stop.name="站点";stop.data.geometryType=wkbPoint;
    stop.data.features.append({geometry("POINT(0.00003 0.00001)"),{},1});
    Project map;map.layers={stop,roads};map.crs="3857";map.active=roads.id;map.view=QRectF(-10,-10,40,40);
    Frame frame;
    for(const auto& l:std::as_const(map.layers)){
        auto item=std::make_shared<DisplayLayer>();item->source=l.data;item->mapCrs=map.crs;
        item->map=project(l.data,parseCrs(map.crs));
        item->index=std::make_shared<SpatialIndex>(item->map);
        frame.cache.insert(l.id,item);
    }
    auto hit=[&](Snap type,bool moving=false){return snapTo(map,frame.cache,{3.5,.1},1.5,type,moving);};
    CHECK(!hit(Snap::ActiveVertices)&&!hit(Snap::Off));
    auto candidate=hit(Snap::VisibleEdges);
    CHECK(candidate&&!candidate->edge&&candidate->layer==stop.name);
    CHECK(std::abs(candidate->position.x()-3.33958472)<.000001);
    map.layers[0].visible=false;
    CHECK(!hit(Snap::VisibleVertices)&&hit(Snap::VisibleEdges)->edge);
    map.layers[0].visible=true;map.layers[0].opacity=0;
    CHECK(!hit(Snap::VisibleVertices));
    map.layers[1].selected={0};CHECK(!hit(Snap::VisibleEdges,true));
    map.layers[0].opacity=1;map.layers[0].data.features[0].geom=geometry("POINT(0.001 0.003)");
    CHECK(!hit(Snap::VisibleVertices));
    Layer layer;layer.data=points();layer.data.geometryType=wkbMultiPoint;
    auto copy=layer;
    appendGeometry(layer,pt,"4326");
    CHECK(layer.embedded && layer.selected.contains(3));
    CHECK(layer.data.features.last().geom->getGeometryType()==wkbMultiPoint);
    CHECK(copy.data.features.size()==3);
    FAILS(appendGeometry(layer,g,"4326"));
    addAttribute(layer.data,{"新属性",OFTInteger},15);
    CHECK(layer.data.features.last().values.size()==2 && layer.data.features.first().values[1].toInt()==15);
    FAILS(addAttribute(layer.data,{"新属性",OFTReal}));
    layer.selected={1,3};
    removeSelected(layer);
    CHECK(layer.data.features.size()==2 && layer.data.features[1].fid==53 && layer.selected.isEmpty());
    QTemporaryDir folder;
    Project p;p.layers={layer};p.active=layer.id;p.crs=layer.crs();
    auto path=folder.filePath("编辑.mygis");saveProject(p,path);
    auto read=readProject(path);
    CHECK(read.layers.first().data.features[1].values[0].toString()=="南站");
}
GIS_TESTS(run)
