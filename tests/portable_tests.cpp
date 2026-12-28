#include "raster_fixture.h"
#include "core/project.h"
#include "core/portable.h"
#include "core/sources.h"
#include "core/vector_io.h"
using namespace mygis;
using namespace fixture;
void run() {
    QTemporaryDir temp;CHECK(temp.isValid());
    QDir root(temp.path());CHECK(root.mkdir("独立源"));
    QDir src(temp.filePath("独立源"));
    auto input=src.filePath("路口.gpkg");exportVector(points(),input);
    auto img=grid(src.filePath("图像.tif"));
    {
        GDALDatasetUniquePtr ds(GDALDataset::Open(img.path.toUtf8(),GDAL_OF_RASTER|GDAL_OF_UPDATE));
        CHECK(ds&&ds->SetMetadataItem(GDALMD_AREA_OR_POINT,GDALMD_AOP_POINT)==CE_None);
        CHECK(ds->GetRasterBand(1)->SetScale(.002)==CE_None);
        CHECK(ds->GetRasterBand(1)->SetOffset(-.1)==CE_None);
        CHECK(ds->GetRasterBand(1)->SetUnitType("metre")==CE_None);
    }
    auto a=openLayer(input,false);a.symbol.labelField=0;a.symbol.classifyField=0;
    auto b=openLayer(img.path,true);auto c=b;c.id=QUuid::createUuid();c.visible=false;c.rasterStyle.red=2;
    Project project;project.crs=a.crs();project.layers={a,b,c};project.active=c.id;
    project.history={"private-history-marker"};
    auto plain=temp.filePath("普通.mygis");
    saveProject(project,plain);
    CHECK(readProject(plain).sourceWarnings.isEmpty());
    auto dest=temp.filePath("分享 1");
    auto out=packProject(project,dest);
    CHECK(!read(out).contains(src.absolutePath().toUtf8())&&!read(out).contains("private-history-marker"));
    FAILS(packProject(project,dest));
    auto visible=readProject(packProject(project,temp.filePath("仅可见"),{false,true}));
    CHECK(visible.layers.size()==2&&visible.active==a.id&&visible.history==project.history);
    CHECK(QDir(dest+"/rasters").entryList({"*.tif"},QDir::Files).size()==1);
    CHECK(root.rename("独立源","外部位置"));CHECK(root.rename("分享 1","移动后"));
    FAILS(readProject(plain));
    auto restored=readProject(temp.filePath("移动后/分享 1.mygis"));
    CHECK(restored.sourceWarnings.isEmpty()&&restored.layers.size()==3);
    CHECK(restored.layers[0].embedded&&restored.layers[0].data.features[1].values[0].toString()=="水中");
    CHECK(restored.layers[0].source.isEmpty()&&restored.layers[2].rasterStyle.red==2);
    CHECK(restored.layers[1].image.scales[0]==.002&&restored.layers[1].image.offsets[0]==-.1);
    CHECK(sampleRaster(restored.layers[1].image,{500045,3299985})[0]==1012);
    CHECK(root.rename("外部位置","独立源"));
    CHECK(QFile::rename(input,src.filePath("原表.gpkg")));
    auto data=points();
    data.fields.prepend({"new",OFTReal});for(auto& f:data.features)f.values.prepend(45.);
    exportVector(data,input);
    CHECK(changedFiles(project)==QStringList{a.name});
    auto changed=readProject(plain);
    CHECK(changed.sourceWarnings.size()==1&&changed.layers[0].symbol.labelField==1&&
          changed.layers[0].symbol.classifyField==1);
    auto cancelled=temp.filePath("已取消");
    Task job;job.stop=true;TaskScope scope(&job);
    FAILS(packProject(project,cancelled));CHECK(!QFileInfo::exists(cancelled));
}
GIS_TESTS(run)
