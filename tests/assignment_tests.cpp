#include "raster_fixture.h"
#include "core/project.h"
using namespace fixture;
void run() {
    QTemporaryDir tmp;CHECK(tmp.isValid());
    auto source=grid(tmp.filePath("无坐标定义.tif"));
    auto upper=grid(tmp.filePath("另一个.tif"));
    {
        GDALDatasetUniquePtr f(GDALDataset::Open(source.path.toUtf8(),GDAL_OF_RASTER|GDAL_OF_UPDATE));
        CHECK(f->SetSpatialRef(nullptr)==CE_None);
    }
    auto raw=read(source.path);
    auto info=readRaster(source.path);CHECK(info.crs.isEmpty()&&info.georeferenced);
    CHECK(!sameGrid(info,upper));
    auto layer=openLayer(source.path,true,{},{},"32650");
    Project p;p.layers={layer};p.crs=layer.crs();p.active=layer.id;
    auto projectFile=tmp.filePath("指定坐标系.mygis");
    saveProject(p,projectFile);
    auto restored=readProject(projectFile);
    auto assigned=restored.layers.at(0).image;
    CHECK(sameGrid(assigned,upper));
    CHECK(std::isnan(sampleRaster(assigned,{500005,3299995})[0]));
    CHECK(!renderRaster(assigned,{},assigned.crs,assigned.bounds,{200,200}).isNull());
    CHECK(rasterStats(assigned,1).count==63);
    auto launch=[&](RasterJob job) {
        job.output=tmp.filePath(job.op+".tif");runRaster(assigned,job);return readRaster(job.output);
    };
    RasterJob j;j.op="convert";j.format="GTiff";
    auto converted=launch(j);
    CHECK(sameCrs(converted.crs,upper.crs)&&sameGrid(upper,converted));
    CHECK(sampleRaster(converted,{500045,3299985})==sampleRaster(upper,{500045,3299985}));
    j.op="clip";j.extent={500020,3299970,20,30};auto part=launch(j);
    CHECK(part.width==2 && part.height==3 && sameCrs(part.crs,"32650"));
    j.op="align";j.otherPath=source.path;j.otherCrs=assigned.crs;
    CHECK(sameGrid(assigned,launch(j)));
    j.op="ndvi";j.band=2;j.otherBand=1;
    CHECK(std::abs(sampleRaster(launch(j),{500045,3299985})[0]-1000./3024)<1e-6);
    j.op="equalize";CHECK(sameGrid(assigned,launch(j)));
    j.op="stack";j.paths={source.path,upper.path};j.inputCrs={assigned.crs,upper.crs};j.bandOrder={1,2};
    CHECK(sameGrid(assigned,launch(j)));
    j.op="reproject";j.targetCrs="4326";CHECK(sameCrs(launch(j).crs,"4326"));
    CHECK(read(source.path)==raw && !QFileInfo::exists(source.path+".aux.xml"));
    CHECK(readRaster(source.path).crs.isEmpty());
    upper.crs="4326";
    FAILS(sampleRaster(upper,{500045,3299985}));
}
GIS_TESTS(run)

