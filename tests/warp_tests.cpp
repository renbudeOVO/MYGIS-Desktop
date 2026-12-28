#include "raster_fixture.h"
#include <QFileInfo>
using namespace mygis;
using namespace fixture;

namespace {
RasterInfo scene(const QString& path,int origin=500000,bool mask=true,double offset=-.1,
                 const char* unit="reflectance",double nodata=std::nan(""),bool rotate=false) {
    auto* driver=GetGDALDriverManager()->GetDriverByName("GTiff");
    GDALDatasetUniquePtr ds(driver->Create(path.toUtf8(),4,3,1,GDT_UInt16,nullptr));
    CHECK(ds);
    double gt[]={double(origin)+.5,10,0,100.25,0,-20};
    if(rotate){gt[2]=2;gt[4]=1;}
    auto sr=parseCrs("32650");
    CHECK(ds->SetSpatialRef(&sr)==CE_None);
    CHECK(ds->SetGeoTransform(gt)==CE_None);
    auto* band=ds->GetRasterBand(1);
    band->SetDescription("B4 红");
    CHECK(band->SetScale(.0001)==CE_None);
    CHECK(band->SetOffset(offset)==CE_None);
    CHECK(band->SetUnitType(unit)==CE_None);
    if(std::isfinite(nodata)) CHECK(band->SetNoDataValue(nodata)==CE_None);
    GUInt16 pixels[]={0,124,101,102,103,104,105,106,107,108,109,110};
    CHECK(band->RasterIO(GF_Write,0,0,4,3,pixels,4,3,GDT_UInt16,0,0)==CE_None);
    if(mask) {
        CHECK(band->CreateMaskBand(GMF_PER_DATASET)==CE_None);
        GByte flags[]={255,0,255,255,255,255,255,255,255,255,255,255};
        CHECK(band->GetMaskBand()->RasterIO(GF_Write,0,0,4,3,flags,4,3,GDT_Byte,0,0)==CE_None);
    }
    ds.reset();
    return readRaster(path);
}

RasterInfo color(const QString& name){
    auto* driver=GetGDALDriverManager()->GetDriverByName("GTiff");
    GDALDatasetUniquePtr ds(driver->Create(name.toUtf8(),4,3,4,GDT_Byte,nullptr));
    double gt[]={500000.5,10,0,100.25,0,-20};
    auto sr=parseCrs("32650");
    CHECK(ds->SetSpatialRef(&sr)==CE_None);
    CHECK(ds->SetGeoTransform(gt)==CE_None);
    for(int i=1;i<=4;++i) {
        auto* band=ds->GetRasterBand(i);
        CHECK(band->SetColorInterpretation(GDALColorInterp(GCI_RedBand+i-1))==CE_None);
        CHECK(band->Fill(15*i)==CE_None);
        if(i==4) {
            GByte data[]={255,0,128,255};
            CHECK(band->RasterIO(GF_Write,0,0,4,1,data,4,1,GDT_Byte,0,0)==CE_None);
        }
    }
    ds.reset();
    return readRaster(name);
}

void run() {
    QTemporaryDir dir;
    CHECK(dir.isValid());
    int n=0;
    auto make=[&](RasterInfo a,RasterJob job) {
        job.output=dir.filePath(QString("重建 %1.tif").arg(++n));
        try {runRaster(a,job);}
        catch(...) {CHECK(!QFileInfo::exists(job.output));throw;}
        return readRaster(job.output);
    };
    auto a=scene(dir.filePath("非方形.tif"));
    auto b=scene(dir.filePath("相邻.tif"),500040);
    auto invalid=QPointF(500015.5,90.25);
    auto zero=QPointF(500005.5,90.25);
    auto verify=[&](const RasterInfo& image) {
        printf("verifying #%d %dx%d mask=%.3f\n",n,image.width,image.height,sampleRaster(image,invalid).first());
        CHECK(image.bands==1);
        CHECK(std::isnan(sampleRaster(image,invalid).first()));
        CHECK(sampleRaster(image,zero).first()==0);
        CHECK(sampleRaster(image,QPointF(500025.5,90.25)).first()==101);
        CHECK(image.scales.first()==.0001 && image.offsets.first()==-.1);
        CHECK(image.bandNames.first()=="B4 红");
    };
    verify(a);
    RasterJob j;
    j.op="resample";j.resolution=5;
    auto enlarged=make(a,j);
    verify(enlarged);
    CHECK(enlarged.width==8&&enlarged.height==12);
    CHECK(rasterStats(enlarged,1).count==88);
    auto overlap=scene(dir.filePath("重叠.tif"),500020);
    j=RasterJob{};
    j.op="mosaic";j.paths={a.path,b.path};
    auto mosaic=make(a,j);
    verify(mosaic);
    CHECK(mosaic.width==8&&mosaic.height==3);
    CHECK(mosaic.pixelWidth==10&&mosaic.pixelHeight==20);
    CHECK(rasterStats(mosaic,1).count==22);
    j.paths={a.path,overlap.path};
    auto merged=make(a,j);
    CHECK(sampleRaster(merged,{500025.5,90.25}).first()==0);
    CHECK(sampleRaster(merged,{500035.5,90.25}).first()==102);
    for(const auto& wrong:{scene(dir.filePath("另一偏移.tif"),500040,true,0),
                           scene(dir.filePath("另一单位.tif"),500040,true,-.1,"m"),
                           scene(dir.filePath("另一无效值.tif"),500040,false,-.1,"reflectance",0)}) {
        j.paths={a.path,wrong.path};FAILS(make(a,j));
    }
    j=RasterJob{};
    j.op="align";j.otherPath=b.path;
    auto blank=make(a,j);
    CHECK(sameGrid(blank,b)&&std::isnan(sampleRaster(blank,zero+QPointF(40,0)).first()));
    j=RasterJob{};j.op="mask";
    j.mask.crs=a.crs;
    j.mask.fields={{"FID",OFTString},{"geom",OFTString}};
    j.mask.features.append({geometry("POLYGON((500000 101,500041 101,500000 40,500000 101))"),{"x","y"},1});
    auto triangle=make(a,j);
    verify(triangle);
    CHECK(std::isnan(sampleRaster(triangle,{500035.5,50.25}).first()));
    j=RasterJob{};j.op="clip";j.extent=QRectF(500000.5,80.25,30,20);
    auto first=make(a,j);
    verify(first);
    CHECK(first.width==3&&first.height==1);
    auto rotated=scene(dir.filePath("倾斜.tif"),500000,true,-.1,"reflectance",std::nan(""),true);
    j=RasterJob{};j.op="resample";j.resolution=1;
    auto north=make(rotated,j);
    CHECK(north.bands==1&&north.transform.at(2)==0&&north.transform.at(4)==0);
    CHECK(std::isnan(sampleRaster(north,{500016.5,91.75}).first()));
    CHECK(sampleRaster(north,{500006.5,90.75}).first()==0);
    auto rgba=color(dir.filePath("透明.tif"));
    auto resized=make(rgba,j);
    CHECK(resized.bands==4);
    CHECK(std::isnan(sampleRaster(resized,invalid).first()));
    CHECK(sampleRaster(resized,{500025.5,90.25})==QVector<double>({15,30,45,128}));
    auto both=scene(dir.filePath("两种空白.tif"),500000,true,-.1,"reflectance",110);
    auto scaled=make(both,j);
    verify(scaled);
    CHECK(std::isnan(sampleRaster(scaled,{500035.5,50.25}).first()));
    RasterStyle stretch;stretch.mode="pseudo";stretch.ramp="forest";
    auto map=renderRaster(both,stretch,both.crs,both.bounds,{4,3});
    CHECK(qAlpha(map.pixel(0,0))==255);
    CHECK(qAlpha(map.pixel(1,0))==0);
    CHECK(qAlpha(map.pixel(3,2))==0);
    stretch.hideZero=true;
    CHECK(qAlpha(renderRaster(both,stretch,both.crs,both.bounds,{4,3}).pixel(0,0))==0);
    for(const auto& pair:rasterRamps()){
        auto direct=colorTable(pair.first);
        auto reversed=colorTable(pair.first,true);
        CHECK(direct.size()==256&&direct[0]==reversed[255]&&direct[57]==reversed[198]);
        if(pair.first=="cyclic") CHECK(direct[0]==direct[255]);
    }
    j.resolution=0.000001;
    FAILS(make(a,j));
    j=RasterJob{};j.op="clip";j.extent=rotated.bounds;
    auto clipped=make(rotated,j);
    CHECK(sameGrid(rotated,clipped));
    CHECK(rasterStats(clipped,1).count==11);
    j=RasterJob{};j.op="stack";j.paths={a.path,a.path};
    auto joined=make(a,j);
    CHECK(joined.bands==2);
    CHECK(std::isnan(sampleRaster(joined,invalid).at(1)));
    CHECK(sampleRaster(joined,zero)==QVector<double>({0,0}));
    auto allValid=scene(dir.filePath("全有效.tif"),500000,false);
    j.paths={a.path,allValid.path};
    FAILS(make(a,j));
}
}
GIS_TESTS(run)
