#include "raster_fixture.h"
#include "core/demo.h"
#include "map/relief.h"
#include <QGuiApplication>
#include <QElapsedTimer>
#include <QImageReader>
using namespace mygis;
namespace {
void checkGrid(const QString& base) {
    auto path=base+"/calibration.tif";
    auto info=fixture::grid(path,1);
    auto mesh=readRelief(info,1,"auto",32);
    CHECK(mesh.assumedMetres&&mesh.valid==63&&mesh.low==1001&&mesh.high==1063);
    CHECK(std::abs(mesh.metricBounds.width()-70)<.1);
    CHECK(mesh.vertices[1].x<mesh.vertices[2].x&&mesh.vertices[2].y>mesh.vertices[10].y);
    CHECK(!std::isfinite(mesh.vertices.first().z));
    CHECK(std::abs(readRelief(info,1,"ft",8).high-1063*.3048)<.00001);
    FAILS(readRelief(info,2,"auto",32));
    FAILS(readRelief(info,1,"g",32));
    FAILS(readRelief(info,1,"m",32,QRectF(1,2,3,4)));
    FAILS(readRelief(info,1,"m",4096));
    auto area=info.bounds;area.setWidth(area.width()/2);
    CHECK(readRelief(info,1,"m",32,area).width==4);
    auto flat=ReliefOptions{};
    flat.rotation=0;flat.elevation=90;flat.vertical=1;flat.base=false;
    CHECK(reliefNorth(flat)==0);
    auto frame=renderRelief(mesh,flat,{500,500});
    CHECK(frame.triangles==97&&!frame.at({0,0})&&!frame.at({32,23}));
    CHECK(frame.at({250,240}).has_value()&&std::abs(*frame.at({250,240})-1031.5)<.2);
    CHECK(*frame.at({250,120})<*frame.at({250,360}));
    flat.rotation=90;flat.elevation=26;
    CHECK(std::abs(reliefNorth(flat)+90)<.001);
    flat.contours=true;flat.interval=4;
    flat.shift={.14,.09};flat.reverse=true;flat.ramp="clay";flat.light=55;
    CHECK(reliefJson(reliefOptions(reliefJson(flat)))==reliefJson(flat));
    CHECK(renderRelief(mesh,flat,{600,450}).contourStep==4);
    flat.vertical=0;FAILS(renderRelief(mesh,flat,{640,480}));
    auto ds=GDALDatasetUniquePtr(static_cast<GDALDataset*>(GDALOpen(path.toUtf8(),GA_Update)));
    auto* b=ds->GetRasterBand(1);
    CHECK(b->SetScale(2)==CE_None&&b->SetOffset(-2080)==CE_None&&b->SetUnitType("cm")==CE_None);
    double gt[]={500000,9,3,3300000,3,-9};
    CHECK(ds->SetGeoTransform(gt)==CE_None);
    ds.reset();
    info=readRaster(path);auto rotated=readRelief(info,1,"auto",32);
    CHECK(std::abs(rotated.low+.78)<1e-8&&std::abs(rotated.high-.46)<1e-8);
    CHECK(!rotated.assumedMetres&&rotated.valid==63);
    CHECK(rotated.vertices[2].y>rotated.vertices[1].y);
    CHECK(rotated.vertices[10].x>rotated.vertices[2].x);
    RasterStyle s;s.mode="relief";s.ramp="alpine";s.exaggeration=10;s.smooth=true;
    CHECK(rasterLegend(info,s).caption.endsWith(" m"));
    auto shade=renderRaster(info,s,info.crs,info.bounds,{400,400});
    CHECK(shade.pixelColor(200,200).alpha()==255&&shade.pixelColor(0,0).alpha()==0);
    s.sunAzimuth=135;
    CHECK(renderRaster(info,s,info.crs,info.bounds,{400,400})!=shade);
    auto geo=Transform(info.crs,"4326")(info.bounds);
    auto aligned=renderRaster(info,s,"4326",geo,{400,400});
    CHECK(aligned.pixelColor(200,200).alpha()==255);
    s.heightUnit="bad";FAILS(renderRaster(info,s,"4326",geo,{400,400}));
    auto png=base+"/small.png";saveRelief(png,rotated,{},QSize(800,600));
    CHECK(QImageReader(png).size()==QSize(800,600));
    FAILS(saveRelief(png,rotated,{},QSize(800,600)));
}
void demo(const QString& path,const QString& out) {
    auto p=sampleProject(path);
    const auto& dem=p.layers.at(12);
    const auto& image=p.layers.at(11);
    auto mesh=readRelief(dem.image,1,"auto",520);mesh.name=dem.name;
    auto o=ReliefOptions{};o.vertical=5;
    CHECK(mesh.high>mesh.low);
    QElapsedTimer timer;timer.start();
    auto frame=renderRelief(mesh,o,{925,665});
    auto full=timer.restart();
    for(int i=0;i<12;++i) {o.rotation+=9;CHECK(renderRelief(mesh,o,{925,665},true).triangles>10000);}
    printf("demo %.1f ... %.1f m; full %lld ms, moving %.2f ms/frame\n",mesh.low,mesh.high,
           static_cast<long long>(full),timer.elapsed()/12.);
    if(!out.isEmpty())CHECK(frame.image.save(out+"/demo.png"));
    auto aerial=mesh;drapeRelief(aerial,dem,&image);
    CHECK(!aerial.texture.isNull());
    o.rotation=32;o.night=true;
    auto textured=renderRelief(aerial,o,{925,665});
    CHECK(textured.image!=renderRelief(mesh,o,{925,665}).image);
    if(!out.isEmpty())CHECK(textured.image.save(out+"/ortho.png"));
    drapeRelief(mesh,dem,nullptr,&p,1024);
    CHECK(!mesh.texture.isNull());
    if(!out.isEmpty())CHECK(renderRelief(mesh,o,{925,665}).image.save(out+"/map.png"));
}
void fuji(const QString& out) {
    const auto dir=qEnvironmentVariable("MYGIS_PUBLIC_FIXTURES")+"/DEM/";
    if(!QFileInfo::exists(dir+"fujiWgs.tif"))return;
    for(auto tag:QStringList{"fuji30","fujiWgs"}) {
        auto dem=readRaster(dir+tag+".tif");
        auto mesh=readRelief(dem,1,"auto",610);
        mesh.name="富士山    /    富士五湖地区";
        printf("%s %.1f x %.1f m, %.2f ... %.2f m\n",qPrintable(tag),mesh.metricBounds.width(),
               mesh.metricBounds.height(),mesh.low,mesh.high);
        CHECK(mesh.metricBounds.width()>4000&&mesh.metricBounds.width()<120000);
        CHECK(mesh.high>3620&&mesh.high<3800);
        ReliefOptions o;o.vertical=1.7;o.elevation=28;
        if(tag=="fujiWgs"){o.ramp="clay";o.night=true;o.contours=true;o.vertical=1.35;}
        auto frame=renderRelief(mesh,o,{1400,920});
        CHECK(frame.triangles>60000);
        if(!out.isEmpty())saveRelief(out+"/"+tag+".png",mesh,o,{1400,920});
    }
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);initializeGis();
    try{
        QTemporaryDir tmp;CHECK(tmp.isValid());
        const auto out=app.arguments().value(1);
        if(!out.isEmpty())CHECK(QDir().mkpath(out));
        checkGrid(tmp.path());demo(tmp.path(),out);fuji(out);
        puts("OK");return 0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
}
