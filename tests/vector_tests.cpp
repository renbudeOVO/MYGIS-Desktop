#include "analysis/vector.h"
#include "core/vector_io.h"
#include "check.h"
#include <QElapsedTimer>
#include <numeric>
using namespace mygis;
using namespace fixture;

void synthetic() {
    auto a=parcels(), b=points();
    auto m=analyzeVector("geometry",a);
    CHECK(m.fields.size()==6);
    CHECK(m.features[0].values.last().toDouble()>3.1e6);
    CHECK(m.features[0].values.last().toDouble()<3.25e6);
    auto am=analyzeVector("reproject",a,nullptr,0,"32650");
    auto mm=analyzeVector("geometry",am);
    CHECK(std::abs(mm.features[0].values.last().toDouble()-m.features[0].values.last().toDouble())<0.01);
    auto zones=analyzeVector("buffer",b,nullptr,500);
    auto areas=analyzeVector("geometry",zones);
    CHECK(std::abs(areas.features.first().values.last().toDouble()/785398.-1)<0.01);
    CHECK(analyzeVector("simplify",zones,nullptr,20).features.size()==3);
    auto selected=analyzeVector("within",b,&am);
    CHECK(selected.features.size()==2 && selected.features[0].fid==15 && selected.features[1].fid==53);
    auto missed=analyzeVector("disjoint",b,&a);
    CHECK(missed.features.size()==1 && missed.features.first().fid==42);
    auto close=analyzeVector("nearby",b,&a,10);
    CHECK(close.features.size()==2);
    auto near=analyzeVector("nearest",b,&a);
    CHECK(near.features.at(1).values.last().toDouble()>480);
    CHECK(near.features.at(1).values.last().toDouble()<485);
    auto count=analyzeVector("count",a,&b);
    CHECK(count.features.first().values.last().toInt()==1);
    auto joined=analyzeVector("join",a,&b);
    CHECK(joined.features.first().values.last().toString()=="北站");
    CHECK(joined.fields.last().name=="b_地名");
    auto inter=analyzeVector("intersection",a,&b);
    CHECK(inter.features.size()==2);
    CHECK(inter.features.first().geom->getDimension()==0);
    CHECK(analyzeVector("clip",b,&a).features.size()==2);
    CHECK(analyzeVector("difference",b,&a).features.size()==1);
    CHECK(analyzeVector("select",b,&a).features.size()==2);
    auto h=analyzeVector("hull",b);
    CHECK(h.features.first().geom->toPolygon()->getExteriorRing()->getNumPoints()==4);
    CHECK(analyzeVector("envelope",a).features.first().geom->toPolygon()->getExteriorRing()->getNumPoints()==5);
    CHECK(analyzeVector("dissolve",a).features.size()==1);
    CHECK(analyzeVector("dissolve",a,nullptr,0,"地名").features.size()==2);
    CHECK(analyzeVector("union",a,&zones).features.size()==1);
    CHECK(analyzeVector("explode",a).features.size()==3);
    CHECK(analyzeVector("boundary",a).features.first().geom->getDimension()==1);
    auto center=analyzeVector("centroid",a);
    CHECK(!center.features.first().geom->Intersects(a.features.first().geom.get()));
    auto inside=analyzeVector("surface",a);
    CHECK(inside.features.first().geom->Within(a.features.first().geom.get()));
    auto broken=a;
    broken.features[0].geom=geometry("POLYGON((113 29,114 30,113 30,114 29,113 29))");
    FAILS(analyzeVector("geometry",broken));
    auto fixed=analyzeVector("repair",broken);
    CHECK(fixed.features.at(0).geom->IsValid());
    CHECK(!broken.features.at(0).geom->IsValid());
    FAILS(analyzeVector("buffer",b,nullptr,-10));
    FAILS(analyzeVector("nearest",a));
    a.crs.clear();
    FAILS(analyzeVector("nearest",a,&b));
}

void wuhan() {
    if (realData().isEmpty()) return;
    QDir home(realData());
    auto d=readVector(home.filePath("武汉城区地块.shp"));
    auto b=readVector(home.filePath("武汉/武汉市_公交站点.shp"));
    int invalid=0;
    for(const auto& f:d.features) if (!f.geom->IsValid()) ++invalid;
    CHECK(invalid==4);
    auto checked=analyzeVector("repair",d);
    CHECK(checked.features.size()==6528);
    QElapsedTimer time;time.start();
    auto nearest=analyzeVector("nearest",checked,&b);
    double sum=0, maximum=0;
    int beyond=0,within=0,inside=0;
    for (const auto& f:nearest.features) {
        double value=f.values.last().toDouble();
        sum+=value;maximum=std::max(maximum,value);
        if (value>500) ++beyond; else ++within;
        if (value==0) ++inside;
    }
    printf("nearest real data %lld ms, far=%d, near=%d, inside=%d, sum=%.4f, max=%.4f\n",
           (long long)time.elapsed(),beyond,within,inside,sum,maximum);
    // Independently computed using GeoPandas / Shapely STRtree in EPSG:32650.
    CHECK(beyond==752 && within==5776 && inside==554);
    CHECK(std::abs(sum-1502834.760226)<0.1);
    CHECK(std::abs(maximum-5181.17666)<0.01);
    auto remote=analyzeVector("farther",checked,&b,500);
    CHECK(remote.features.size()==752);
    auto count=analyzeVector("count",checked,&b);
    int total=0;
    for (const auto& f:count.features) total+=f.values.last().toInt();
    CHECK(total==727);
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    auto path=tmp.filePath("范围外 地块.gpkg");
    exportVector(remote,path);
    CHECK(readVector(path).features.size()==752);
}
void run(){synthetic();wuhan();}
GIS_TESTS(run)

