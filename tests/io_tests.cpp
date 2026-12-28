#include "check.h"
#include "core/vector_io.h"
using namespace mygis;
using namespace fixture;

void roundTrip() {
    QTemporaryDir tmp(QDir::tempPath()+"/测试 GIS,空间-XXXXXX");
    CHECK(tmp.isValid());
    auto d=parcels();
    OGRPoint hole(114.01,30.01);
    for (QString ext: {"gpkg","shp","geojson","csv","fgb","kml"}) {
        QString file=tmp.filePath("地块,马路 资料_"+ext+"."+ext);
        fprintf(stdout,"Testing .%s\n",ext.toLatin1().constData());
        exportVector(d,file);
        CHECK(QFileInfo(file).size()>0);
        auto bytes=read(file);
        FAILS(exportVector(d,file));
        CHECK(bytes==read(file));
        auto reloaded=readVector(file);
        CHECK(reloaded.features.size()==2);
        CHECK(reloaded.fields.size()>=4);
        auto& first=reloaded.features.first();
        if(ext!="fgb" && ext!="kml") {
            CHECK(!first.geom->Intersects(&hole));
            CHECK(first.values[0].toString()=="汉口, A");
            CHECK(first.values[1].toLongLong()==9007199254740993LL);
            CHECK(first.values[2].toDouble()==2.75);
            CHECK(!first.values[3].isValid());
        }
        if(ext=="gpkg" || ext=="shp") {
            CHECK(sameCrs(d.crs,reloaded.crs));
            CHECK(reloaded.fields[1].type==OFTInteger64);
            CHECK(reloaded.fields[2].type==OFTReal);
        }
    }
    write(tmp.filePath("conflict.dbf"),"original");
    FAILS(exportVector(d,tmp.filePath("conflict.shp")));
    CHECK(read(tmp.filePath("conflict.dbf"))=="original");
    CHECK(!QFileInfo::exists(tmp.filePath("conflict.shp")));
    QString xy=tmp.filePath("XY.csv");
    write(xy,"名称,经度,纬度\n江北,114.2,30.5\n");
    auto p=readVector(xy);
    CHECK(p.features.size()==1);
    CHECK(std::abs(p.features.at(0).geom->toPoint()->getX()-114.2)<1e-10);
    CHECK(p.crs.isEmpty());
    FAILS(project(p,parseCrs("3857")));
    auto s=project(d,parseCrs("EPSG:32650"));
    CHECK(crsId(s.crs)=="EPSG:32650");
    CHECK(extentOf(s).width()>5000);
    CHECK(std::abs(extentOf(project(s,parseCrs("4326"))).width()-0.06)<1e-8);
    CHECK(std::abs(metersPerUnit(d.crs,QPointF(114,30))-96486)<2);
    CHECK(subset(d,{1}).features.at(0).fid==22);
    FAILS(parseCrs("EPSG:bogus"));
    auto task=Task{};
    task.stop=true;
    TaskScope scope(&task);
    FAILS(exportVector(d,tmp.filePath("abort.gpkg")));
    CHECK(!QFileInfo::exists(tmp.filePath("abort.gpkg")));
}

void localFixtures() {
    if (realData().isEmpty()) return;
    QDir home(realData());
    auto d=readVector(home.filePath("武汉城区地块.shp"));
    CHECK(d.features.size()==6528);
    CHECK(sameCrs(d.crs,"EPSG:4326"));
    int holes=0;
    for (auto& f:d.features)
        if (wkbFlatten(f.geom->getGeometryType())==wkbPolygon && f.geom->toPolygon()->getNumInteriorRings()) ++holes;
    CHECK(holes==8);
    auto b=readVector(home.filePath("武汉/武汉市_公交站点.shp"));
    CHECK(b.features.size()==4461);
    CHECK(b.features.first().values.at(1).toString()=="王家湾");
    auto lines=readVector(home.filePath("武汉/武汉市_公交.shp"));
    CHECK(lines.features.size()==536);
    CHECK(lines.features.first().values.at(1).toString().startsWith("7路"));
    auto wkt=readVector(home.filePath("wuhanparcel_WKT.csv"));
    CHECK(wkt.features.size()==6525);
    CHECK(std::abs(wkt.features.at(2765).values.at(2).toDouble()-0.00896424328)<1e-12);
    CHECK(!lines.warnings.isEmpty());
    CHECK(lines.features.at(5).values.last().toString()=="931516;BV");
    auto cities=readVector(home.filePath("武汉/2018年地级市.shp"));
    CHECK(cities.features.size()==367);
    CHECK(cities.features.first().values.first().toString()=="阿拉善盟");
    printf("real cases: 6528 parcels + 8 holes, 4461 stops, 536 lines, 6525 WKT and 367 cities OK\n");
}
void run() {roundTrip();localFixtures();}
GIS_TESTS(run)

