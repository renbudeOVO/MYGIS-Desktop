#include "check.h"
#include "core/project.h"
#include "core/references.h"
#include "analysis/vector.h"
#include "analysis/raster.h"
using namespace mygis;
using namespace fixture;

void knownCoordinates() {
    const auto& items=referenceCatalog();CHECK(items.size()>3000);
    auto matches=referenceSearch("三度带 114 CGCS2000",2);
    CHECK(matches.size()>=2);
    CHECK(items.at(referenceSearch("EPSG:4490").first()).code=="4490");
    CHECK(items.at(referenceSearch("4326",1).first()).code=="4326");
    for(QString code:{"4547","4526"}) {
        auto& entry=items[referenceSearch(code).first()];
        CHECK(entry.projected && entry.covers({114,30})&&!entry.covers({1,40}));
        CHECK(matches.contains(referenceSearch(code).first()));
        auto projected=Transform("4490",code)(QPointF(114,30));
        CHECK(std::abs(projected.x()-(code=="4547"?500000:38500000))<1e-6);
        CHECK(std::abs(projected.y()-3320113.3978450196)<1e-5);
        auto ll=Transform(code,"4490")(projected);
        CHECK((ll-QPointF(114,30)).manhattanLength()<1e-10);
    }
    CHECK(utmFor({114,30})==32650 &&utmFor({-60,-18})==32721);
    CHECK(utmFor({180,0})==32660&&utmFor({7,57})==32632);
    FAILS(utmFor({30,90}));
    auto web=Transform("4326","3857")(QPointF(114,30));
    CHECK((web-QPointF(12690421.950433187,3503549.8435043753)).manhattanLength()<1e-5);
    auto zone=Transform("4326","32650")(QPointF(114,30));
    CHECK((zone-QPointF(210590.3467635361,3322575.9043847634)).manhattanLength()<1e-5);
    CHECK(coordinateValue("114°15′00″E",true,true)==114.25);
    CHECK(coordinateValue("30 30 00 S",true,false)==-30.5);
    CHECK(coordinateValue("114:15:00W",true,true)==-114.25);
    CHECK(coordinateValue("-0.1",true,true)==-.1);
    CHECK(coordinateValue("-0°30′",true,true)==-.5);
    CHECK(coordinateValue("500000.125",false,true)==500000.125);
    CHECK(std::abs(coordinateValue(sexagesimal(-7.345671,true),true,true)+7.345671)<2e-7);
    FAILS(coordinateValue("-30S",true,false));FAILS(coordinateValue("91N",true,false));
    FAILS(coordinateValue("2°62′",true,true));FAILS(coordinateValue("180.1",true,true));
    FAILS(coordinateValue("114.2 10",true,true));FAILS(coordinateValue("30N",true,true));
    printf("EPSG entries: %lld\n",qint64(items.size()));
}

void measurements() {
    VectorData d;d.crs="4326";
    d.features={{geometry("LINESTRING(179.5 0,-179.5 0)"),{},1},
                {geometry("POLYGON((0 0,0 1,1 1,1 0,0 0))"),{},2}};
    auto result=analyzeVector("geometry",d);
    CHECK(std::abs(result.features[0].values[0].toDouble()-111319.49079327357)<1e-5);
    CHECK(std::abs(result.features[1].values[0].toDouble()-443770.91724830196)<1e-5);
    CHECK(std::abs(result.features[1].values[1].toDouble()-12308778361.469452)<.01);
    auto meters=analyzeVector("geometry",project(d,parseCrs("3857")));
    CHECK(std::abs(meters.features[1].values[1].toDouble()-12308778361.469452)<.01);
}
void external() {
    if(!qEnvironmentVariableIsSet("MYGIS_PUBLIC_FIXTURES"))return;
    QDir root(qEnvironmentVariable("MYGIS_PUBLIC_FIXTURES"));
    auto world=openLayer(root.filePath("ne_admin/ne_110m_admin_0_countries.shp"),false);
    auto rivers=openLayer(root.filePath("ne_river/ne_50m_rivers_lake_centerlines.shp"),false);
    CHECK(world.data.features.size()==177);
    CHECK(rivers.data.features.size()==478);
    auto water=analyzeVector("geometry",rivers.data);
    CHECK(water.features.size()==rivers.data.features.size());
    auto relief=readRaster(root.filePath("ne_relief/SR_50M.tif"));
    CHECK(relief.width==10800 && relief.height==5400 && sameCrs(relief.crs,"4326"));
    auto mean=rasterStats(relief,1).mean;
    CHECK(std::abs(mean-204.89915216049383)<1e-9);
    auto view=renderRaster(relief,{},"3857",Transform("4326","3857")(QRectF(110,20,10,15)),QSize(500,500));
    CHECK(view.pixelColor(250,250).alpha()==255);
    printf("Natural Earth: %lld polygons, %lld waterways; raster mean %.12f\n",
        qint64(world.data.features.size()),qint64(water.features.size()),mean);
}
void run(){knownCoordinates();measurements();external();}
GIS_TESTS(run)
