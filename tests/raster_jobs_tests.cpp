#include "raster_fixture.h"
#include "analysis/formula.h"
#include <QFileInfo>
using namespace mygis;
using namespace fixture;
void run() {
    CHECK(Formula("A+2*B^2").evaluate(3,4)==35);
    CHECK(Formula("if(A>0,sqrt(A),B)").evaluate(-2,17)==17);
    CHECK(Formula("max(abs(A),min(4,6))").evaluate(-8,17)==8);
    CHECK(Formula("2^-2").evaluate(0,0)==.25);
    CHECK(Formula("-2^2").evaluate(0,0)==-4);
    CHECK(std::isnan(Formula("A/B").evaluate(1,0)));
    FAILS(Formula("A***B"));
    FAILS(Formula("system(1)"));
    FAILS(Formula("A B"));
    FAILS(Formula("sqrt("));
    QTemporaryDir tmp(QDir::tempPath()+"/转换 测试-XXXXXX");
    CHECK(tmp.isValid());
    auto a=grid(tmp.filePath("主影像.tif"));
    auto b=grid(tmp.filePath("第二景.tif"),2,500080);
    QPointF location(500045,3299985);
    int n=0;
    auto launch=[&](RasterJob job,QString suffix="tif") {
        job.output=tmp.filePath(QString("结果 %1 %2.%3").arg(++n).arg(job.op,suffix));
        printf("testing %s [%s]\n",job.op.toUtf8().constData(),job.format.toUtf8().constData());
        runRaster(a,job);
        FAILS(runRaster(a,job));
        return readRaster(job.output);
    };
    RasterJob j;
    j.op="extract";j.band=2;
    auto single=launch(j);
    CHECK(single.bands==1 && sampleRaster(single,location).first()==2012);
    j.op="ndvi";j.otherBand=1;
    auto ndvi=launch(j);
    CHECK(std::abs(sampleRaster(ndvi,location).first()-1000./3024)<1e-7);
    CHECK(std::isnan(sampleRaster(ndvi,QPointF(500005,3299995)).first()));
    j.op="formula";j.formula="if(A > 2000, (A-B)*0.5, 0)";
    CHECK(sampleRaster(launch(j),location).first()==500);
    j.otherPath=b.path;
    FAILS(launch(j));
    j.otherPath.clear();
    j.op="reclass";j.breaks={2010,2020};
    CHECK(sampleRaster(launch(j),location).first()==2);
    j.op="equalize";
    CHECK(sampleRaster(launch(j),location).first()>0);
    j.op="clip";j.extent=QRectF(500022,3299974,36,24);
    auto clip=launch(j);
    CHECK(clip.width==4 && clip.height==3 && sampleRaster(clip,location).first()==1012);
    j.op="resample";j.resolution=5;
    auto res=launch(j);
    CHECK(res.width==16 && res.height==16 && res.pixelWidth==5);
    j.op="align";j.otherPath=res.path;
    CHECK(sameGrid(res,launch(j)));
    j.op="reproject";j.targetCrs="EPSG:4326";
    CHECK(sameCrs(launch(j).crs,"4326"));
    j.op="mask";
    j.mask.crs=a.crs;
    j.mask.features.append(Feature{geometry("POLYGON((500000 3299960,500060 3299960,500060 3300000,500000 3300000,500000 3299960))"),{},-1});
    CHECK(sampleRaster(launch(j),location).first()==1012);
    j=RasterJob{};j.op="mosaic";j.paths={a.path,b.path};
    auto mos=launch(j);
    CHECK(mos.width==16 && mos.height==8);
    CHECK(sampleRaster(mos,location+QPointF(80,0))[1]==2012);
    j.op="stack";j.paths={a.path,single.path};j.bandOrder={1,1};
    auto stack=launch(j);
    CHECK(stack.bands==2 && sampleRaster(stack,location)[1]==2012);
    j.op="reorder";j.bandOrder={2,1};
    CHECK(sampleRaster(launch(j),location).first()==2012);
    j=RasterJob{};
    for (const auto& op:{"slope","aspect","hillshade","TRI","TPI","roughness"}) {
        j.op=op;
        CHECK(launch(j).bands==1);
    }
    for(const auto& fmt:{"GTiff","COG","HFA","ENVI","AAIGrid","PNG","JPEG"}) {
        j=RasterJob{};j.op="convert";j.format=fmt;
        QString suffix="tif";
        if (j.format=="HFA") suffix="img";
        if (j.format=="ENVI") suffix="dat";
        if (j.format=="AAIGrid") suffix="asc";
        if (j.format=="PNG" || j.format=="JPEG") {
            j.bandOrder={1};j.scaleToByte=true;suffix=j.format=="PNG"?"png":"jpg";
        }
        auto converted=launch(j,suffix);
        CHECK(converted.width==8 && converted.height==8);
        if (!j.scaleToByte) {
            CHECK(sampleRaster(converted,location).first()==1012);
            CHECK(sameCrs(converted.crs,a.crs));
            if (j.format=="ENVI") {
                auto hdr=QFileInfo(converted.path).dir().filePath(QFileInfo(converted.path).completeBaseName()+".hdr");
                CHECK(readRaster(hdr).bands==2);
            }
        }
    }
    VectorData region;
    region.crs=a.crs;
    region.fields.append({"class_id",OFTInteger});
    region.features.append(Feature{geometry("POLYGON((500000 3299980,500030 3299980,500030 3300000,500000 3300000,500000 3299980))"),{7},1});
    auto z=zonalStatistics(a,1,region);
    const auto& v=z.features.first().values;
    CHECK(v.at(1).toInt()==5 && v.at(2).toDouble()==1001 && v.at(3).toDouble()==1010);
    CHECK(v.at(5).toDouble()==5030);
    auto burnPath=tmp.filePath("烧录.tif");
    rasterize(region,a,burnPath,0);
    CHECK(sampleRaster(readRaster(burnPath),{500015,3299995}).first()==7);
    CHECK(std::isnan(sampleRaster(readRaster(burnPath),location).first()));
    VectorData points;
    points.crs=a.crs;
    points.features.append(Feature{owned(new OGRPoint(location.x(),location.y())),{},1});
    CHECK(samplePoints(a,1,points).features.first().values.first().toDouble()==1012);
    CHECK(contours(a,1,10).features.size()>=5);
    auto task=Task{};task.notify=[&](double p,const QString&){if (p>0.01) task.stop=true;};
    TaskScope scope(&task);
    j=RasterJob{};j.op="divide";j.otherBand=2;j.output=tmp.filePath("cancel.tif");
    FAILS(runRaster(a,j));
    CHECK(!QFileInfo::exists(j.output));
}
GIS_TESTS(run)

