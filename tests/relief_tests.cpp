#include "raster_fixture.h"
#include "core/demo.h"
#include "map/relief.h"
#include "map/layout.h"
#include "map/layout_template.h"
#include "core/project.h"
#include "core/maps.h"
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
// Exercise the actual hillshade, tagged contour labels, geodetic drape, paper
// legend and saved terrain camera together. Only a caller-supplied output
// directory receives the optional local lesson. No fixture is in the binary.
void fieldMap(const QString& dir,const QString& out){
    QTemporaryDir temp;CHECK(temp.isValid());
    const bool keep=!out.isEmpty();
    const QString folder=keep?out+"/富士山":temp.path();
    CHECK(QDir().mkpath(folder));
    const auto path=folder+"/fuji30.tif";
    CHECK(QFile::copy(dir+"fuji30.tif",path));
    for(const auto* file:{"License-COPDEM-30.pdf","source.txt"})
        if(QFileInfo::exists(dir+file))CHECK(QFile::copy(dir+file,folder+"/"+file));

    Project map;map.mapName="富士山 · 地表高程";
    map.description="富士山高程练习。原始瓦片裁剪、重投影到米制网格。左图的标注取自等高线数值，立体图不作量测。";
    map.background=QColor("#edf1ed");
    Layer base;base.name="地表高程 · 30 m";base.raster=true;base.source=path;base.image=readRaster(path);
    map.view=base.image.bounds;map.crs=base.crs();
    auto& style=base.rasterStyle;
    style.mode="relief";style.ramp="alpine";style.stretch="range";style.smooth=true;
    style.exaggeration=1.25;style.gamma=1.18;style.sunAltitude=47;style.heightUnit="m";
    Layer minor,major;minor.embedded=major.embedded=true;
    minor.name="首曲线 · 等高距 100 m";minor.data=contours(base.image,1,100);
    major.name="计曲线 · 每 500 m";major.data=minor.data;
    auto isIndex=[](const Feature& f){return qRound(f.values.first().toDouble())%500==0;};
    major.data.features.removeIf([&](const auto& f){return !isIndex(f);});
    minor.data.features.removeIf(isIndex);
    minor.symbol.color="#443a26";minor.symbol.outline=.62;minor.opacity=.36;
    major.symbol.color="#493624";major.symbol.outline=1.15;major.symbol.labelField=0;
    major.opacity=.88;
    auto& text=major.symbol.lettering;text.anchor="along";text.size=11.5;text.decimals=0;
    text.ink="#372d21";text.halo="#fcf6e3";text.haloWidth=1.35;
    CHECK(major.data.features.size()>=6&&minor.data.features.size()>24);
    map.layers={major,minor,base};map.active=base.id;
    newGroup(map,"等高线与注记",{major.id,minor.id});newGroup(map,"高程与光照",{base.id});
    ReliefOptions pose;pose.vertical=1.7;pose.elevation=28;pose.unit="m";pose.rotation=32;
    map.relief=reliefJson(pose);map.relief["source"]=base.id.toString(QUuid::WithoutBraces);
    Layout page;setPreset(page,"compare");page.insetTerrain=true;page.fillFrame=true;
    page.title="富士山  ·  火山锥与山麓";page.subtitle="FUJI    /    地表高程与等高线     ·     Copernicus GLO-30";
    page.legendTitle="地表高程与等高线";page.columns=2;page.legendSize=14;
    page.byline="富士山地区    /    日本        平面主图比例尺仅用于左图，等高线标注单位为米。";
    page.annotation="山顶周边的等高线密集，山麓逐渐变缓。右图放大了垂直方向的起伏。";
    page.ratio=true;page.northStyle=1;page.scaleStyle=1;
    page.insetTitle="富士山立体视角";page.accent="#206052";page.legendColor="#edf2ee";
    page.notes.append(LayoutNote{"text-provenance",
        "produced using Copernicus WorldDEM-30 © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018 provided under COPERNICUS by the European Union and ESA; all rights reserved."});
    page.positions["text-provenance"]={40,819,1120,22};
    page.fonts["text-provenance"].size=9;
    page.fonts["text-provenance"].color=QColor("#455653");
    map.printLayout=layoutJson(page);
    const auto example=folder+"/富士山地形.mygis";
    saveProject(map,example);
    auto reopened=readProject(example);
    CHECK(reopened.groups.size()==2&&reopened.layers.size()==3&&reopened.sourceWarnings.isEmpty());
    auto layout=readLayout(reopened.printLayout);
    LayoutCache cache;auto result=layoutSample(reopened,layout,1380,&cache);
    CHECK(!result.image.isNull()&&cache.plate.high>3620&&cache.plate.high<3800);
    for(const auto& warn:result.warnings)fprintf(stderr,"Field map: %s\n",qPrintable(warn));
    printf("field map %lld contours, %lld index lines, %lld placed labels\n",
        (long long)minor.data.features.size(),(long long)major.data.features.size(),(long long)result.spots.size());
    if(keep){
        CHECK(result.image.save(folder+"/富士山地形.png"));
        auto files=writeLayout(reopened,layout,folder+"/富士山地形.pdf");
        CHECK(files.size()==1&&QFileInfo(files.first()).size()>100000);
        saveLayoutTemplate(layout,folder+"/地形对照.mylayout");
    }
    CHECK(result.warnings.isEmpty()&&!result.spots.isEmpty());
    if(qEnvironmentVariableIsSet("MYGIS_STRESS")){
        auto grid=readRelief(base.image,1,"m",600);
        auto draped=grid;drapeRelief(draped,base,nullptr,&reopened,1250);
        CHECK(!draped.texture.isNull());
        QElapsedTimer clock;clock.start();int frame=0;
        while(clock.elapsed()<30000||frame<40){
            ++frame;pose.rotation=(frame*7)%360;pose.elevation=18+((frame*3)%54);
            pose.light=(frame*13)%360;pose.vertical=1.+(frame%20)*.1;
            pose.night=(frame/25)%2;pose.contours=(frame/19)%2;
            auto image=renderRelief((frame/10)%2?grid:draped,pose,{960,640},frame%16!=0);
            CHECK(!image.image.isNull()&&image.triangles>2000);
        }
        printf("Fuji stress: %d frames in %lld ms with drape, rotation, lighting, contours and full redraws\n",frame,clock.elapsed());
    }
}
void fuji(const QString& out) {
    const auto dir=qEnvironmentVariable("MYGIS_PUBLIC_FIXTURES")+"/DEM/";
    if(!QFileInfo::exists(dir+"fujiWgs.tif"))return;
    fieldMap(dir,out);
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
