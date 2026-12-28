#include "raster_fixture.h"
#include "analysis/profile.h"
#include <QJsonArray>
#include <QJsonDocument>

using namespace fixture;
using namespace mygis;

void run(){
    QTemporaryDir d;
    auto a=grid(d.filePath("斜面.tif"),1);
    auto l=geometry("LINESTRING(500005 3299995,500005 3299925,500075 3299925)");
    ProfileOptions opts;
    opts.bilinear=false;
    opts.interval=10.005;
    auto p=sampleProfile(a,l,a.crs,opts);
    CHECK(p.points.size()==15);
    CHECK(std::abs(p.length-140.056)<.001);
    CHECK(p.valid==14&&p.maximum==1063&&p.minimum==1008);
    CHECK(std::isnan(p.points.front().height)&&std::isnan(p.points.at(1).grade));
    CHECK(p.ascent==55&&p.descent==0);
    CHECK(profileCsv(p).startsWith("\xEF\xBB\xBF"));
    auto pts=profilePoints(p);
    CHECK(pts.features.size()==p.points.size()&&pts.features.first().values[1].isNull());
    auto reverse=sampleProfile(a,geometry("LINESTRING(500075 3299925,500005 3299925,500005 3299995)"),a.crs,opts);
    CHECK(reverse.descent==55&&reverse.ascent==0);
    auto middle=sampleProfile(a,geometry("LINESTRING(500020 3299980,500030 3299970)"),a.crs);
    CHECK(std::abs(middle.points[0].height-1013.5)<1e-5);
    CHECK(std::abs(middle.points.back().height-1022.5)<1e-5);
    opts.interval=.00001;
    FAILS(sampleProfile(a,l,a.crs,opts));
    FAILS(sampleProfile(a,geometry("LINESTRING(500000 0,500020 10)"),a.crs));
    FAILS(sampleProfile(a,geometry("POINT(0 1)"),a.crs));
    FAILS(sampleProfile(a,geometry("LINESTRING(500020 3299980,500020 3299980)"),a.crs));
    const auto dir=qEnvironmentVariable("MYGIS_PUBLIC_FIXTURES");
    if(dir.isEmpty())return;
    QDir dem(dir+"/DEM");
    if(!dem.exists("profile.json"))return;
    auto data=QJsonDocument::fromJson(read(dem.filePath("profile.json"))).object();
    auto* path=new OGRLineString();
    for(auto xy:data["coords"].toArray())path->addPoint(xy.toArray()[0].toDouble(),xy.toArray()[1].toDouble());
    auto rows=data["profile"].toArray();
    opts={};opts.interval=30;
    const auto result=sampleProfile(readRaster(dem.filePath("fuji30.tif")),owned(path),"4326",opts);
    CHECK(rows.size()>480&&rows.size()==result.points.size()&&rows.size()==result.valid);
    double error=0;
    for(int i=0;i<rows.size();++i){
        auto r=rows[i].toArray();
        const auto& pt=result.points[i];
        CHECK(std::abs(pt.distance-r[0].toDouble())<.00001);
        CHECK(std::abs(pt.lonLat.x()-r[1].toDouble())<1e-9&&std::abs(pt.lonLat.y()-r[2].toDouble())<1e-9);
        error=std::max(error,std::abs(pt.height-r[3].toDouble()));
    }
    printf("Fuji profile: %d samples over %.4f m, elevation %.3f-%.3f m, ascent %.3f, descent %.3f, max error %.10g m\n",
        result.valid,result.length,result.minimum,result.maximum,result.ascent,result.descent,error);
    CHECK(error<.0001);
}
GIS_TESTS(run)
