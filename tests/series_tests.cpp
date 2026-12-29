#include "check.h"
#include "core/demo.h"
#include "map/series.h"
#include <QGuiApplication>
using namespace fixture;
namespace {
void examples(const QString& images){
    QTemporaryDir temp;CHECK(temp.isValid());
    auto project=sampleProject(temp.path());
    AreaOptions opt;opt.field=0;opt.title="{名称}  ·  沿江公园与交通";
    for(const auto& l:std::as_const(project.layers))if(l.name=="滨水绿地")opt.layer=l.id;
    CHECK(!opt.layer.isNull());opt.rows={0,1,2,3};
    auto layout=readLayout(project.printLayout);layout.dpi=150;
    layout.subtitle="青屿湾练习图册   /   重点区域边界加深，区外淡化显示";
    layout.legendTitle="全图图例";layout.annotation.clear();layout.targetScale=120000;
    auto source=layoutJson(layout);auto pages=areaPages(project,layout,opt);
    CHECK(pages.size()==4&&layoutJson(layout)==source);
    auto path=images.isEmpty()?temp.filePath("沿江公园.pdf"):images+"/parks.pdf";
    writeMapBook(project,pages,path);
    CHECK(read(path).startsWith("%PDF-"));
    auto common=opt;common.uniform=true;
    auto constant=areaPages(project,layout,common);
    CHECK(constant.size()==pages.size());
    for(int i=0;i<pages.size();++i){
        auto& page=pages[i];CHECK(page.layout.title.contains(page.caption));
        CHECK(page.layout.targetScale!=layout.targetScale&&page.layout.highlight);
        CHECK(constant.at(i).layout.targetScale==constant.first().layout.targetScale);
        CHECK(constant.at(i).layout.targetScale>=page.layout.targetScale);
        auto rendered=layoutSample(project,page.layout,1220);
        CHECK(rendered.mapView.contains(page.layout.fixedView));
        CHECK(std::abs(rendered.denominator-page.layout.targetScale)<page.layout.targetScale*.01);
        for(const auto& w:rendered.warnings)fprintf(stderr,"Series proof: %s\n",qPrintable(w));
        if(!images.isEmpty())CHECK(rendered.image.save(images+QString("/park-%1.png").arg(i+1)));
    }
    FAILS(writeMapBook(project,pages,path));
}
void shapes(){
    Project p;p.crs="EPSG:3857";p.mapName="测绘图";
    Layer layer;layer.name="分区";layer.data=parcels();layer.embedded=true;layer.symbol.labelField=0;
    layer.data.features[1].values[0]="汉口, A";
    layer.data.features<<Feature{geometry("POLYGON((114.1 30,114.1001 30,114.1001 30.12,114.1 30.12,114.1 30))"),{QString{}},9};
    layer.data.features<<Feature{geometry("POLYGON((114.3 30,114.30001 30,114.30001 30.00001,114.3 30.00001,114.3 30))"),{QString("地块 {图名}")},10};
    layer.data.features<<Feature{nullptr,{QString("空边界")},11};
    p.layers<<layer;p.active=layer.id;p.view=layerExtent(layer,p.crs);
    AreaOptions spec;spec.layer=layer.id;spec.rows={0,1,2,3};spec.field=0;
    Layout raw;raw.title="原标题";raw.format="svg";raw.legend=false;
    raw.inset=true;raw.insetTerrain=true;raw.counts=true;raw.selected=true;raw.fillFrame=true;raw.whole=true;
    raw.labelEdits["id"].hidden=true;raw.dpi=96;
    auto pages=areaPages(p,raw,spec);
    CHECK(pages.size()==4&&pages[0].caption!=pages[1].caption);
    CHECK(pages[2].caption=="区域 3"&&pages[3].caption=="地块 {图名}");
    CHECK(pages[3].layout.title.startsWith("地块 {图名}"));
    CHECK(pages[0].layout.targetScale>pages[3].layout.targetScale);
    for(auto& page:pages){
        auto& o=page.layout;
        CHECK(o.format=="pdf"&&o.ratio&&o.scale&&!o.selected&&!o.inset&&!o.insetTerrain&&!o.counts);
        CHECK(o.labelEdits.isEmpty()&&o.fixedCrs==p.crs&&o.fixedView.x()>10000000);
        CHECK(o.highlight&&!readLayout(layoutJson(o)).highlight);
        auto image=layoutSample(p,o,960);
        CHECK(image.mapView.contains(o.fixedView));
        CHECK(image.mapView.width()>o.fixedView.width()*1.18);
        CHECK(image.mapView.height()>o.fixedView.height()*1.18);
        auto plain=o;plain.highlight={};
        auto normal=layoutSample(p,plain,960);
        CHECK(image.image!=normal.image);
    }
    CHECK(raw.insetTerrain&&raw.labelEdits.size()==1&&raw.format=="svg");
    spec.emphasize=false;spec.uniform=true;
    auto shared=areaPages(p,raw,spec);
    for(auto& page:shared){
        CHECK(!page.layout.highlight&&page.layout.targetScale==shared.first().layout.targetScale);
        CHECK(layoutSample(p,page.layout,800).mapView.contains(page.layout.fixedView));
    }
    auto bad=spec;bad.rows={4};FAILS(areaPages(p,raw,bad));
    bad.rows={0,0};FAILS(areaPages(p,raw,bad));
    bad.rows={-1};FAILS(areaPages(p,raw,bad));
    bad.rows.fill(0,MaxBookPages+1);FAILS(areaPages(p,raw,bad));
    bad=spec;bad.title="固定标题";FAILS(areaPages(p,raw,bad));
    bad=spec;bad.margin=10.;FAILS(areaPages(p,raw,bad));
    bad=spec;bad.layer={};FAILS(areaPages(p,raw,bad));
    p.crs.clear();FAILS(areaPages(p,raw,spec));
}
}
int main(int argc,char** argv){
    QGuiApplication app(argc,argv);initializeGis();
    auto images=app.arguments().value(1);
    if(!images.isEmpty())QDir().mkpath(images);
    try{shapes();examples(images);puts("OK");return 0;}
    catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
}
