#include "check.h"
#include "map/renderer.h"
#include "core/demo.h"
#include "core/project.h"
#include <QGuiApplication>
using namespace mygis;
int main(int argc,char** argv) {
    QGuiApplication app(argc,argv);
    initializeGis();
    try {
        QTemporaryDir tmp;
        CHECK(!northAngle("",{}).has_value());
        CHECK(!northAngle("4326",QPointF(0,90)).has_value());
        CHECK(std::abs(northAngle("4326",{120,30}).value())<1e-9);
        CHECK(std::abs(northAngle("32650",{210590.3467635361,3322575.9043847634}).value()-1.5010444528)<1e-6);
        CHECK(std::abs(northAngle("32650",{789409.6532364639,3322575.9043847634}).value()+1.5010444528)<1e-6);
        CHECK(std::abs(northAngle("3413",{-1547098.4775507383,-1547098.4775507383}).value()-45.)<1e-6);
        CHECK(std::abs(northAngle("3031",{1393947.5396750532,1393947.5396750532}).value()-45.)<1e-6);
        auto demo=sampleProject(tmp.path());
        auto result=render(demo,{{832,720}});
        CHECK(result.errors.isEmpty() && result.cache.size()==11);
        CHECK(result.metersPerPixel>6 && result.metersPerPixel<10);
        auto c=result.cache.value(demo.active);
        CHECK(c && pick(*c,{500000-2748,3300000-805},20)==QVector<int>{0});
        auto hits=selectBox(*c,{500000-3000,3300000-1000,600,400});
        CHECK(hits.size()==2);
        if(argc>1) CHECK(result.image.save(QString::fromLocal8Bit(argv[1])));
        auto saved=tmp.filePath("sample.mygis");
        saveProject(demo,saved);
        auto loaded=readProject(saved);
        auto again=render(loaded,{{832,720}});
        CHECK(again.errors.isEmpty());
        CHECK(again.image==result.image);
        auto same=render(demo,{{832,720}},result.cache);
        CHECK(same.cache.value(demo.active)==c);
        fprintf(stdout,"demo: %d layers, 2 rasters, spatial selection and reopen pixel identical\n",int(demo.layers.size()));
        return 0;
    } catch(const std::exception& e) {fprintf(stderr,"%s\n",e.what());return 1;}
}
