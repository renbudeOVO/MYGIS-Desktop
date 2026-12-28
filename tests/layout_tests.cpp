#include "check.h"
#include "map/layout.h"
#include "analysis/raster.h"
#include "analysis/classify.h"
#include "core/demo.h"
#include <QGuiApplication>
using namespace fixture;
void run(const QString& images) {
    QTemporaryDir tmp;
    auto p=sampleProject(tmp.path());
    Layout opt;opt.title="青屿湾公共交通";opt.byline="虚构示例   ·   道路与站点";
    opt.coordinates=true;opt.dpi=96;
    opt.annotation="虚构城市，按站点计算地块的服务覆盖。";
    auto pic=layoutPreview(p,opt);
    CHECK(!pic.isNull()&&pic.width()==940);
    if(!images.isEmpty())CHECK(pic.save(images+"/sheet.png"));
    auto pdf=tmp.filePath("排版.pdf");
    writeLayout(p,opt,pdf);
    CHECK(read(pdf).startsWith("%PDF"));
    auto bytes=read(pdf);FAILS(writeLayout(p,opt,pdf));CHECK(read(pdf)==bytes);
    opt.portrait=true;
    auto file=tmp.filePath("纵向.png");writeLayout(p,opt,file);
    QImage a(file);CHECK(!a.isNull()&&a.height()>a.width());
    if(!images.isEmpty())CHECK(a.save(images+"/portrait.png"));
    opt.plain=true;opt.portrait=false;
    auto tiff=tmp.filePath("坐标.tif");writeLayout(p,opt,tiff);
    auto img=readRaster(tiff);
    CHECK(img.georeferenced && sameCrs(img.crs,p.crs) && img.bands==3);
    CHECK(std::abs(img.bounds.center().x()-p.view.center().x())<1e-5);
    CHECK(std::abs(img.bounds.center().y()-p.view.center().y())<1e-5);
    CHECK(img.bounds.width()>=p.view.width()-.0001 && img.bounds.width()<p.view.width()+2*img.pixelWidth);
    CHECK(img.bounds.height()>=p.view.height()-.0001 && img.bounds.height()<p.view.height()+2*img.pixelHeight);
    auto png=tmp.filePath("参考.png");auto files=writeLayout(p,opt,png);CHECK(files.size()==3);
    auto peer=readRaster(png);
    CHECK(peer.georeferenced);
    CHECK(std::abs(peer.bounds.x()-img.bounds.x())<1e-5&&std::abs(peer.bounds.y()-img.bounds.y())<1e-5);
    CHECK(std::abs(peer.pixelWidth-img.pixelWidth)<1e-6);
    CHECK(peer.width==img.width && peer.height==img.height);
    CHECK(peer.bands==3);
    for (int ix:{2,62,125,img.width/2,img.width-3})for(int iy:{1,50,197,img.height/2,img.height-4}) {
        QPointF center(img.bounds.left()+(ix+.5)*img.pixelWidth,img.bounds.bottom()-(iy+.5)*img.pixelHeight);
        auto left=sampleRaster(peer,center),right=sampleRaster(img,center);
        CHECK(left.mid(0,3)==right);
    }
    printf("PNG has %d bands. GeoTIFF has %d bands. Compared 25 aligned cell centers.\n",peer.bands,img.bands);
    for(auto& l:p.layers)l.visible=false;
    FAILS(writeLayout(p,opt,tmp.filePath("失败.tif")));
}
int main(int argc,char** argv) {
    QGuiApplication app(argc,argv);initializeGis();
    try{run(app.arguments().value(1));puts("OK");return 0;}
    catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
}
