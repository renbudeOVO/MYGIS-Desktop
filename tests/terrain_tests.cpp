#include "raster_fixture.h"
#include "analysis/raster_internal.h"
#include <QJsonArray>
#include <QJsonDocument>

using namespace fixture;
using namespace mygis;
using namespace mygis::raster_detail;

void run(){
    QTemporaryDir d;
    CHECK(d.isValid());
    int id=0;
    auto launch=[&](RasterInfo info, RasterJob j) {
        j.output=d.filePath(QString("地形%1.tif").arg(++id));
        runRaster(info,j);
        return readRaster(j.output);
    };
    CHECK(heightToMetres("ft")==.3048);
    CHECK(heightToMetres("Foot_US")==1200./3937);
    CHECK(heightToMetres("ft","m")==1);
    FAILS(heightToMetres("hPa"));
    auto p=grid(d.filePath("斜面.tif"),1,500000,GDT_Int16,30);
    {
        Dataset ds(GDALDataset::Open(p.path.toUtf8(),GDAL_OF_RASTER|GDAL_OF_UPDATE));
        auto& b=getBand(*ds,1);
        CHECK(b.SetScale(.5)==CE_None);
        CHECK(b.SetOffset(10)==CE_None);
        CHECK(b.SetUnitType("m")==CE_None);
        CHECK(b.CreateMaskBand(GMF_PER_DATASET)==CE_None);
        QVector<GInt16> values;
        QVector<GByte> mask;
        for(int row=0;row<30;++row)for(int col=0;col<30;++col) {
            values.append(row==4&&col==4 ? -30000 : 10+20*col);
            mask.append(row==4&&col==4?0:255);
        }
        CHECK(b.RasterIO(GF_Write,0,0,30,30,values.data(),30,30,GDT_Int16,0,0)==CE_None);
        CHECK(b.GetMaskBand()->RasterIO(GF_Write,0,0,30,30,mask.data(),30,30,GDT_Byte,0,0)==CE_None);
    }
    p=readRaster(p.path);
    const QPointF middle{500155,3299845};
    RasterJob j;j.op="slope";
    auto slope=launch(p,j);
    CHECK(sameGrid(slope,p)&&slope.units.first()=="degree");
    CHECK(std::abs(sampleRaster(slope,middle).first()-45)<1e-4);
    CHECK(std::isnan(sampleRaster(slope,QPointF(500045,3299955)).first()));
    j.percentSlope=true;
    CHECK(std::abs(sampleRaster(launch(p,j),middle).first()-100)<1e-5);
    j.heightUnit="ft";
    CHECK(std::abs(sampleRaster(launch(p,j),middle).first()-30.48)<1e-5);
    j.op="aspect";
    CHECK(sampleRaster(launch(p,j),middle).first()==270);
    j=RasterJob{};j.op="hillshade";
    j.azimuth=270;
    auto light=launch(p,j);
    j.azimuth=90;
    CHECK(sampleRaster(light,middle).first()>sampleRaster(launch(p,j),middle).first()+200);
    j.altitude=95;FAILS(launch(p,j));
    auto contoursOut=contours(p,1,10);
    CHECK(contoursOut.features.size()>=29);
    for(const auto& f:contoursOut.features)
        CHECK(f.values.first().toDouble()>=20&&f.values.first().toDouble()<=300);
    auto base=qEnvironmentVariable("MYGIS_PUBLIC_FIXTURES");
    if(base.isEmpty())return;
    const QDir dem(base+"/DEM");
    if(!dem.exists("reference.json"))return;
    auto wgs=readRaster(dem.filePath("fujiWgs.tif"));
    j=RasterJob{};j.op="slope";
    auto local=launch(wgs,j);
    CHECK(sameCrs(local.crs,"32654")&&local.analysis["regridded"].toBool());
    auto slopeStats=rasterStats(local,1);
    CHECK(slopeStats.count>600000&&slopeStats.maximum<90&&slopeStats.minimum>=0);
    CHECK(std::isnan(sampleRaster(local,{local.bounds.left()+1,local.bounds.top()+1}).first()));
    auto fuji=readRaster(dem.filePath("fuji30.tif"));
    auto rows=QJsonDocument::fromJson(read(dem.filePath("reference.json"))).object()["sample"].toArray();
    CHECK(rows.size()>400);
    for(int method=0;method<3;++method) {
        j.op=method==1?"aspect":"slope";j.percentSlope=method==2;
        auto output=launch(fuji,j);
        CHECK(sameGrid(output,fuji));
        RasterInput ds(output);
        Grid g(*ds);
        double diff=0;
        for(auto entry:rows) {
            const auto row=entry.toArray();
            auto v=atPoint(*ds,g,{row[0].toDouble(),row[1].toDouble()}).first();
            CHECK(std::isfinite(v));
            diff=std::max(diff,std::abs(v-row[2+method].toDouble()));
        }
        printf("Fuji %s %d locations max error %.9f\n",method==0?"slope":method==1?"aspect":"percent",int(rows.size()),diff);
        CHECK(diff<.001);
    }
}
GIS_TESTS(run)
