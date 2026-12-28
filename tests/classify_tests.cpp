#include "check.h"
#include "analysis/classify.h"
#include "analysis/batch.h"
#include "core/vector_io.h"
#include "raster_fixture.h"
using namespace fixture;
void run() {
    VectorData values;values.fields={{"数值",OFTReal},{"类别",OFTString}};
    for(double v:{1.,2.,2.,3.,500.,505.,510.,990.,1000.})values.features.append({{}, {v,v<100?"甲":"乙"}});
    Symbol s;
    classify(s,values,0,"natural",3,1,false);
    CHECK(s.breaks==QVector<double>({3.,510.}) && s.palette.size()==3);
    classify(s,values,0,"quantile",3,2,false);
    CHECK(s.breaks==QVector<double>({2.,505.}));
    classify(s,values,0,"interval",3,2,false);
    CHECK(s.breaks==QVector<double>({334.,667.}));
    classify(s,values,1,"category",3,0,false);
    CHECK(s.palette.size()==2 && s.categories.contains("甲"));
    FAILS(classify(s,values,1,"natural",5,0,false));
    FAILS(classify(s,values,2,"interval",5,1,false));
    auto ramp=colorsFor(4,5,true);CHECK(ramp.first()==colorsFor(4,5,false).last());

    QTemporaryDir dir;auto raster=grid(dir.filePath("影像.tif"));
    auto a=dir.filePath("区域.gpkg");
    exportVector(parcels(),a);
    BatchOptions opt;
    opt.files={a,dir.filePath("丢失.tif"),raster.path};
    opt.folder=dir.filePath("导出");
    opt.rasterFormat="ENVI";
    auto result=convertBatch(opt);
    CHECK(result.items.size()==3&&result.items[0].success&&!result.items[1].success&&result.items[2].success);
    CHECK(readVector(result.items[0].destination).features.size()==2);
    CHECK(readRaster(result.items[2].destination).width==raster.width);
    auto again=convertBatch(opt);
    CHECK(again.items[0].success && again.items[0].destination!=result.items[0].destination);
    CHECK(again.items[2].success && again.items[2].destination!=result.items[2].destination);
    Task t;t.stop=true;TaskScope scope(&t);
    CHECK(convertBatch(opt).cancelled);
}
GIS_TESTS(run)
