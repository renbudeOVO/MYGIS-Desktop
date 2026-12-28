#include "raster_fixture.h"
#include <numeric>
using namespace mygis;
using namespace fixture;

void synthetic() {
    QTemporaryDir tmp(QDir::tempPath()+"/图像样本 1-XXXXXX");
    CHECK(tmp.isValid());
    auto img=grid(tmp.filePath("遥感 组合.tif"));
    CHECK(img.bands==2 && img.type=="UInt16" && crsId(img.crs)=="EPSG:32650");
    CHECK(std::isnan(sampleRaster(img,{500005,3299995}).first()));
    auto raw=sampleRaster(img,{500045,3299985});
    CHECK(raw[0]==1012 && raw[1]==2012);
    CHECK(sampleRaster(img,{500080,3300000}).isEmpty());
    auto s=rasterStats(img,1);
    CHECK(s.count==63 && s.maximum==1063 && s.minimum==1001);
    CHECK(std::abs(s.mean-1032)<1e-7);
    CHECK(std::accumulate(s.histogram.begin(),s.histogram.end(),0ULL)==s.count);
    RasterStyle style;
    style.mode="gray";
    auto gray=renderRaster(img,style,img.crs,img.bounds,{80,80});
    CHECK(!gray.isNull() && gray.pixelColor(5,5).alpha()==0);
    CHECK(gray.pixelColor(45,15).alpha()==255);
    CHECK(gray.pixelColor(5,15).red()<gray.pixelColor(75,75).red());
    style.mode="pseudo";
    auto blue=renderRaster(img,style,img.crs,img.bounds,{80,80});
    CHECK(blue.pixelColor(45,15).red()!=blue.pixelColor(45,15).blue());
    style.mode="equalize";
    auto other=renderRaster(img,style,"EPSG:4326",Transform(img.crs,"4326")(img.bounds),{80,80});
    CHECK(other.pixelColor(45,15).alpha()==255);
    style.mode="rgb";
    FAILS(renderRaster(img,style,img.crs,img.bounds,{10,10}));
    auto rgb=grid(tmp.filePath("RGB 图像.tif"),3,500000,GDT_Byte);
    auto color=renderRaster(rgb,style,rgb.crs,rgb.bounds,{80,80});
    CHECK(color.pixelColor(45,15)==QColor(22,32,42));
    auto expanded=renderRaster(rgb,style,rgb.crs,rgb.bounds.adjusted(-40,-40,40,40),{160,160});
    CHECK(expanded.pixelColor(1,1).alpha()==0 && expanded.pixelColor(85,55)==QColor(22,32,42));
    CHECK(sameGrid(img,rgb));
    FAILS(rasterStats(img,3));
}
void course() {
    if(realData().isEmpty())return;
    QDir home(realData());
    auto b4=readRaster(home.filePath("武汉/201501元阳灰度栅格/201504_YY_B4.TIF"));
    auto b5=readRaster(home.filePath("武汉/201501元阳灰度栅格/201504_YY_B5.TIF"));
    auto ref=readRaster(home.filePath("参考栅格数据.tif"));
    auto gdp=readRaster(home.filePath("武汉/cn灰度栅格/cngdp2010.tif"));
    CHECK(b4.width==7701 && b4.height==7851 && b4.type=="UInt16");
    CHECK(sameGrid(b4,b5));CHECK(!sameGrid(b4,ref));
    CHECK(sampleRaster(b4,b4.bounds.center())[0]==8124);
    CHECK(sampleRaster(b5,b5.bounds.center())[0]==12166);
    CHECK(sampleRaster(ref,ref.bounds.center())[0]==102);
    CHECK(gdp.type=="Float32");
    CHECK(std::abs(sampleRaster(gdp,{gdp.bounds.center().x()+100,gdp.bounds.center().y()})[0]-442.4835)<0.001);
    auto rgb=renderRaster(ref,{},ref.crs,ref.bounds,{501,501});
    CHECK(std::abs(rgb.pixelColor(250,250).red()-102)<=10);
    auto bw=renderRaster(b4,{},"EPSG:4326",Transform(b4.crs,"4326")(b4.bounds),{521,501});
    CHECK(bw.pixelColor(260,250).alpha()==255);
    auto s=rasterStats(b4,1);
    CHECK(s.count==40464472 && std::abs(s.mean-8968.804136725175)<1e-6);
    auto sd=rasterStats(gdp,1);
    CHECK(sd.count==9504371 && std::abs(sd.mean-356.33214173261405)<1e-6);
    printf("16-bit pixels: %llu, mean %.8f; float pixels: %llu, mean %.8f\n",
           s.count,s.mean,sd.count,sd.mean);
}
void run(){synthetic();course();}
GIS_TESTS(run)

