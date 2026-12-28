#include "raster_fixture.h"
#include "analysis/surface.h"
#include "analysis/raster_internal.h"
#include "core/vector_io.h"
#include <QJsonArray>
#include <QJsonDocument>

using namespace fixture;
using namespace mygis;
using namespace mygis::raster_detail;
namespace {
void run(){
    QTemporaryDir dir;CHECK(dir.isValid());
    auto ref=grid(dir.filePath("网格.tif"),1);
    VectorData samples;
    samples.crs=ref.crs;samples.geometryType=wkbPoint;samples.fields={{"值",OFTReal}};
    auto add=[&](double x,double y,QVariant value){
        samples.features.append({owned(new OGRPoint(x+500005,3299995-y)),{value},-1});
    };
    add(0,0,10.);add(0,0,30.);add(40,0,40.);add(0,50,60.);add(40,50,QVariant{});
    int n=0;
    auto make=[&](const VectorData& points,const SurfaceOptions& settings){
        const auto path=dir.filePath(QString("分析%1.tif").arg(++n));
        try{buildSurface(points,settings,path);}
        catch(...){CHECK(!QFileInfo::exists(path));throw;}
        return readRaster(path);
    };
    SurfaceOptions options;options.field=0;options.reference=ref;options.radius=41;options.minimum=2;
    auto idw=make(samples,options);
    CHECK(idw.analysis["points"]==4&&idw.analysis["sites"]==3&&idw.analysis["skipped"]==1);
    CHECK(sameGrid(idw,ref));
    CHECK(sampleRaster(idw,{500005,3299995}).first()==20);
    CHECK(sampleRaster(idw,{500025,3299995}).first()==30);
    CHECK(std::abs(sampleRaster(idw,{500015,3299995}).first()-22)<.0001);
    CHECK(std::isnan(sampleRaster(idw,{500075,3299925}).first()));
    options.minimum=4;
    FAILS(make(samples,options));
    options.minimum=3;
    options.radius=100;
    for(auto& row:samples.features)row.values[0]=13.;
    auto stats=rasterStats(make(samples,options),1);
    CHECK(stats.minimum==13&&stats.maximum==13);
    options.density=true;options.reference.reset();options.cell=2;options.radius=90;
    auto density=make(samples,options);
    CHECK(std::abs(density.analysis["integral"].toDouble()-65)<.001);
    CHECK(density.analysis["sites"]==4);
    CHECK(std::abs(rasterStats(density,1).minimum)<.00001);
    options.field=-1;
    auto counts=make(samples,options);
    CHECK(std::abs(counts.analysis["integral"].toDouble()-5)<.00005);
    auto wgs=project(samples,parseCrs("4326"));
    CHECK(sameCrs(make(wgs,options).crs,ref.crs));
    CHECK(sameCrs(make(project(wgs,parseCrs("3857")),options).crs,ref.crs));
    auto transcontinental=wgs;
    transcontinental.features.last().geom=owned(new OGRPoint(-175,30));
    FAILS(make(transcontinental,options));
    options.cell=50;
    FAILS(make(samples,options));
    options.cell=.0001;
    FAILS(make(samples,options));
    options.cell=1;options.field=0;
    samples.features.first().values[0]=-12;
    FAILS(make(samples,options));
    options.field=-1;
    {
        Task task;task.notify=[&](double x,const QString&){if(x>0)task.stop=true;};
        TaskScope scope(&task);
        FAILS(make(samples,options));
    }
    auto dirName=qEnvironmentVariable("MYGIS_PUBLIC_FIXTURES");
    if(dirName.isEmpty())return;
    QDir dem(dirName+"/DEM");
    if(!dem.exists("surfaces.json"))return;
    auto pts=readVector(dem.filePath("stations.geojson"));
    auto reference=QJsonDocument::fromJson(read(dem.filePath("surfaces.json"))).object();
    const auto rows=reference["samples"].toArray();
    CHECK(rows.size()>=800);
    for(int op=0;op<3;++op){
        options={};options.reference=readRaster(dem.filePath("fuji30.tif"));
        options.density=op!=0;options.field=op==1?-1:0;
        options.maximum=8;options.radius=900;
        auto result=make(pts,options);
        RasterInput ds(result);Grid g(*ds);
        double maxError=0;int missingCount=0;
        for(auto row:rows) {
            auto point=row.toArray();
            auto value=atPoint(*ds,g,{point[0].toDouble(),point[1].toDouble()}).first();
            if(point[op+2].isNull()) {CHECK(std::isnan(value));++missingCount;continue;}
            CHECK(std::isfinite(value));
            maxError=std::max(maxError,std::abs(value-point[op+2].toDouble()));
        }
        const auto integral=result.analysis["integral"].toDouble();
        printf("Fuji %s %d comparisons, %d missing, max error %.9g, integral %.12g\n",
            op==0?"IDW":op==1?"density":"weighted density",int(rows.size()),missingCount,maxError,integral);
        CHECK(maxError<(op==0?.0002:op==1?.000001:.003));
        if(options.density){
            double expected=reference[op==1?"points":"weight"].toDouble();
            CHECK(std::abs(integral/expected-1)<.00005);
        }
    }
}
}
GIS_TESTS(run)
