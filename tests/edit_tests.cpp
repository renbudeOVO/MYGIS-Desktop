#include "check.h"
#include "core/edit.h"
#include "core/project.h"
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
