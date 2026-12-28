#include "raster_fixture.h"
#include "analysis/operation.h"
#include "analysis/merge.h"
#include "core/project.h"
#include "core/vector_io.h"
using namespace fixture;

namespace {
void combine(const QDir& folder){
    Project p;p.crs="4326";
    Layer a;a.name="点一";a.data=points();a.selected={1};
    a.data.fields.append({"长号",OFTInteger64});a.data.fields.append({"来源FID",OFTString});
    for(auto& f:a.data.features)f.values<<qint64(9007199254740993LL)<<QString("原内容");
    Layer b;b.name="点二";b.data=project(points(),parseCrs("32650"));b.selected={0,2};
    b.data.fields.append({"长号",OFTReal});b.data.fields.append({"group",OFTInteger});
    for(auto& f:b.data.features)f.values<<4.25<<33;
    p.layers={a,b};
    Operation req;req.id="merge";req.first=a.id;req.sources={a.id,b.id};req.selectionA=true;
    auto result=execute(p,req);auto& data=result.layer.data;
    CHECK(data.features.size()==3&&data.fields.size()==6&&data.fields[1].type==OFTString);
    CHECK(data.features[0].values[1].toString()=="9007199254740993");
    CHECK(data.features[1].values[1].toString()=="4.25");
    CHECK(data.features[0].values[3].isNull()&&data.features[1].values[2].isNull());
    CHECK(data.features[2].values[4]=="点二"&&data.features[2].values[5].toLongLong()==53);
    CHECK(data.fields[5].name=="来源FID_2"&&data.warnings.size()==1);
    CHECK(std::abs(data.features[1].geom->toPoint()->getX()-114.001)<1e-8);
    CHECK(result.layer.embedded&&result.details.contains("文本"));
    auto path=folder.filePath("合并.gpkg");exportVector(data,path);
    auto saved=openLayer(path,false);
    CHECK(saved.data.features[0].values[1].toString()=="9007199254740993");
    CHECK(mergeLayers(p,{b.id,a.id},false).features.size()==6);
    FAILS(mergeLayers(p,{a.id,a.id},false));
    p.layers[0].data=parcels();FAILS(mergeLayers(p,{a.id,b.id},false));
    p.layers[0].data=points();p.layers[0].data.crs.clear();
    FAILS(mergeLayers(p,{a.id,b.id},false));
}
void writeSamples(const QString& path,std::vector<double>& values,bool rotated) {
    GDALDatasetUniquePtr ds(GDALDataset::Open(path.toUtf8(),GDAL_OF_RASTER|GDAL_OF_UPDATE));
    CHECK(ds);
    auto* band=ds->GetRasterBand(1);
    CHECK(band->SetNoDataValue(-9999)==CE_None);
    if(rotated){
        double gt[]={500000,10,3,3350000,3,-10};
        CHECK(ds->SetGeoTransform(gt)==CE_None);
    }
    CHECK(band->RasterIO(GF_Write,0,0,8,8,values.data(),8,8,GDT_Float64,0,0)==CE_None);
}
void regions(const QDir& dir){
    auto src=grid(dir.filePath("图斑.tif"),1,500000,GDT_Float64);
    std::vector<double> values(64,-9999);
    values[0]=values[9]=values[18]=1;
    values[1]=-5;values[37]=values[38]=0;
    values[54]=std::numeric_limits<double>::quiet_NaN();
    writeSamples(src.path,values,true);
    src=readRaster(src.path);
    auto four=polygonize(src,1,false,1),eight=polygonize(src,1,true,1);
    CHECK(four.features.size()==5&&eight.features.size()==3);
    auto filtered=polygonize(src,1,true,3);
    CHECK(filtered.features.size()==1);
    const auto& item=filtered.features.first();
    CHECK(item.values.first().toInt()==1&&item.values[1].toInt()==3&&item.geom->IsValid());
    FAILS(polygonize(src,1,false,4));FAILS(polygonize(src,2,true));
    values[47]=1.25;
    writeSamples(src.path,values,false);FAILS(polygonize(src,1));
}
std::vector<int> raw(const QString& path){
    GDALDatasetUniquePtr ds(GDALDataset::Open(path.toUtf8(),GDAL_OF_RASTER));
    CHECK(ds);
    auto w=ds->GetRasterXSize(),h=ds->GetRasterYSize();
    std::vector<int> values(w*h);
    CHECK(ds->GetRasterBand(1)->RasterIO(GF_Read,0,0,w,h,values.data(),w,h,GDT_Int32,0,0)==CE_None);
    return values;
}
void real(const QDir& dir) {
    if(!qEnvironmentVariableIsSet("MYGIS_PUBLIC_FIXTURES"))return;
    QDir root(qEnvironmentVariable("MYGIS_PUBLIC_FIXTURES")+"/S2");
    auto src=openLayer(root.filePath("c1_scl.tif"),true);
    auto values=raw(src.source);
    for(bool eight:{false,true}){
        Project project;project.crs=src.crs();project.layers={src};
        Operation req;req.id="polygonize";req.eightConnected=eight;req.first=src.id;req.parameter=1;
        auto result=execute(project,req);
        CHECK(result.layer.symbol.categories.size()==5);
        auto& v=result.layer.data;
        // Reference counts from independent binary components (SciPy ndimage.label).
        QMap<int,int> reference=eight?QMap<int,int>{{2,21},{4,1513},{5,1256},{6,120},{7,398}}:
                                      QMap<int,int>{{2,22},{4,2537},{5,2197},{6,205},{7,569}};
        QMap<int,int> count;
        qint64 pixels=0;
        for(auto& f:v.features){
            CHECK(f.geom&&f.geom->IsValid());
            ++count[f.values[0].toInt()];pixels+=f.values[1].toLongLong();
        }
        CHECK(reference==count&&pixels==512*512);
        auto back=dir.filePath(eight?"8.tif":"4.tif");
        rasterize(v,src.image,back,0);CHECK(raw(back)==values);
        fprintf(stdout,"S2 SCL %d-neighbour: %lld valid polygons, %lld pixels match after rasterization\n",
            eight?8:4,qint64(v.features.size()),pixels);
    }
}
void test(){QTemporaryDir temp;CHECK(temp.isValid());QDir dir(temp.path());combine(dir);regions(dir);real(dir);}
}
GIS_TESTS(test)
