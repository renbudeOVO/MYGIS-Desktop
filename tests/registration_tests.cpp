#include "raster_fixture.h"
#include "analysis/registration.h"
#include <QJsonDocument>

using namespace mygis;
using namespace fixture;
namespace {
void numeric(const QDir& folder) {
    AffineFit truth;
    truth.transform={500000,10,2,3100000,2,-10};
    Registration reg{{8,8},"32650",{}};
    for(QPointF p:QList<QPointF>{{0,0},{8,0},{8,8},{0,8},{4.5,2.5}})
        reg.points.append({p,truth.map(p),false});
    auto fits=fitRegistration(reg);
    CHECK(fits.controls==5&&fits.rmse<1e-10&&fits.warnings.isEmpty());
    for(int i=0;i<6;++i)CHECK(std::abs(fits.transform[i]-truth.transform[i])<1e-10);
    reg.points<<TiePoint{{2,3},truth.map({5,7}),true};
    auto independent=fitRegistration(reg);
    CHECK(independent.rmse<1e-10&&independent.checks==1&&std::abs(independent.checkRmse-5)<1e-10);
    auto path=folder.filePath("点位.json");
    saveRegistration(reg,path);
    CHECK(readRegistration(path,{8,8}).points.last().check);
    FAILS(saveRegistration(reg,path));
    FAILS(readRegistration(path,{7,8}));
    auto img=grid(folder.filePath("校正前.tif"),3);
    auto original=read(img.path);
    auto output=folder.filePath("配准成果.tif");
    registerImage(img,reg,output);
    CHECK(read(img.path)==original);
    auto after=readRaster(output);
    CHECK(after.width==8&&after.height==8&&after.georeferenced&&sameCrs(after.crs,reg.crs));
    auto pixel=sampleRaster(after,truth.map({4.5,2.5}));
    CHECK(pixel.size()==3&&pixel.first()==1020&&pixel.last()==3020);
    CHECK(readRegistration(output+".points.json",{8,8}).points.size()==6);
    CHECK(!renderRaster(after,{},after.crs,after.bounds,{250,250}).isNull());
    FAILS(registerImage(img,reg,img.path));FAILS(registerImage(img,reg,output));
    CHECK(read(img.path)==original);
    path=folder.filePath("重名.tif");write(path+".points.json","other");
    FAILS(registerImage(img,reg,path));CHECK(!QFileInfo::exists(path)&&read(path+".points.json")=="other");
    path=folder.filePath("遗留.tif");write(folder.filePath("遗留.tfw"),"old georeferencing");
    FAILS(registerImage(img,reg,path));CHECK(!QFileInfo::exists(path));
    auto corrupt=reg;corrupt.points[0].pixel={-0.0001,0};FAILS(fitRegistration(corrupt));
    corrupt=reg;corrupt.crs="4326";FAILS(fitRegistration(corrupt));
    corrupt=reg;corrupt.points.last().target=reg.points.first().target;FAILS(fitRegistration(corrupt));
    corrupt=reg;corrupt.points.resize(3);CHECK(!fitRegistration(corrupt).warnings.isEmpty());
    corrupt.points[2].check=true;FAILS(fitRegistration(corrupt));
    corrupt=reg;for(int i=0;i<corrupt.points.size();++i)corrupt.points[i].target={double(i),2};
    FAILS(fitRegistration(corrupt));
    corrupt={QSize(2000,2000),"3857",{{{100,1900},{0,0}},{{1000,1902},{1,1}},{{1900,1900},{2,0}}}};
    FAILS(fitRegistration(corrupt));
    corrupt.points[1].pixel.setY(1000);
    CHECK(fitRegistration(corrupt).controls==3);
    corrupt.points[1].target.setY(-1);
    CHECK(fitRegistration(corrupt).reflected);
}
void global(const QDir& dir) {
    if(!qEnvironmentVariableIsSet("MYGIS_PUBLIC_FIXTURES"))return;
    QDir root(qEnvironmentVariable("MYGIS_PUBLIC_FIXTURES")+"/NASA");
    auto jpeg=readRaster(root.filePath("world.topo.200408.3x5400x2700.jpg"));
    auto control=readRaster(root.filePath("world.topo.200408.3x5400x2700_geo.tif"));
    CHECK(jpeg.width==5400&&jpeg.height==2700&&!jpeg.georeferenced);
    CHECK(control.georeferenced&&sameCrs(control.crs,"4326"));
    Registration r{{jpeg.width,jpeg.height},"4326",{
        {{0,0},{-180,90}},{{5400,0},{180,90}},{{5400,2700},{180,-90}},{{0,2700},{-180,-90}},
        {{2700,1350},{0,0},true},{{4050,675},{90,45},true}}};
    auto dest=dir.filePath("全球 配准.tif");
    auto fit=registerImage(jpeg,r,dest);
    auto result=readRaster(dest);
    CHECK(sameCrs(result.crs,control.crs)&&result.bands==3);
    double error=0;
    for(int y=0;y<=2700;y+=90)for(int x=0;x<=5400;x+=90) {
        auto pt=fit.map({double(x),double(y)});
        auto& gt=control.transform;
        auto d=pt-QPointF(gt[0]+gt[1]*x+gt[2]*y,gt[3]+gt[4]*x+gt[5]*y);
        error=std::max(error,std::hypot(d.x(),d.y())/control.pixelWidth);
    }
    CHECK(error<.00001);
    fprintf(stdout,"Blue Marble JPEG registration checked against NASA GeoTIFF, worst displacement %.10f px\n",error);
}
void test(){
    QTemporaryDir temp;CHECK(temp.isValid());QDir dir(temp.path());numeric(dir);global(dir);
}
}
GIS_TESTS(test)
