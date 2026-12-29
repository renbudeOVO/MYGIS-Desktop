#include "check.h"
#include "map/layout.h"
#include "map/layout_template.h"
#include "analysis/raster.h"
#include "analysis/classify.h"
#include "core/demo.h"
#include <QGuiApplication>
#include <QXmlStreamReader>
#include <QJsonDocument>
#include "core/project.h"
#include "core/maps.h"
using namespace fixture;
void templates(const Project& scene,QTemporaryDir& tmp,const QString& images){
    Layout old;setPreset(old,"compare");old.insetTerrain=true;old.insetMap=mapAt(scene,1).mapId;
    old.paper="a3";old.dpi=600;old.targetScale=40000;old.fixedCrs=scene.crs;old.fixedView=scene.view;
    old.positions["legend"]={50,706,1010,69};
    old.theme=2;old.accent=QColor("#8f5218");old.legendSize=12;old.columns=3;
    old.byline=old.title=old.subtitle=old.insetTitle=old.legendTitle=old.annotation="源工程私密文本";
    old.legendOrder={"private-key"};old.aliases["private-key"]=old.title;
    old.labelEdits["private-key"].text=old.title;
    old.fonts["private-key"]={"private-family"};
    old.fonts["title"]={"Microsoft YaHei UI",29,old.accent,1,true,false};
    old.fonts["byline"]={"C:/private/font.ttf"};
    old.notes={{"text-private",old.title}};old.positions["text-private"]={450,39,163,26};
    old.hidden={"crs","private-key"};old.positions["private-key"]={0,0,210,200};
    auto package=makeLayoutTemplate(old);const auto serialized=QJsonDocument(package).toJson();
    for(const auto& key:{old.title,old.insetMap.toString(QUuid::WithoutBraces),QString("private"),QString("fixedCrs"),
                         QString("fixedView"),QString("labelsByFeature"),QString("targetScale")})
        CHECK(!serialized.contains(key.toUtf8()));
    auto path=tmp.filePath("分区版式.mylayout");
    saveLayoutTemplate(old,path);FAILS(saveLayoutTemplate(old,path));
    CHECK(read(path)==serialized);
    auto sample=loadLayoutTemplate(path);
    CHECK(sample.insetKind=="terrain"&&sample.subtitle&&sample.description&&sample.style.notes.size()==1);
    CHECK(sample.style.notes[0].text.isEmpty()&&!sample.style.fonts.contains("private-key"));
    CHECK(sample.style.fonts.value("title").size==29&&sample.style.legendSize==12);
    auto target=readLayout(scene.printLayout);target.dpi=150;
    target.aliases["local"]="本地图例";target.targetScale=20000;target.fixedView=scene.view;
    target.fixedCrs=scene.crs;target.labelEdits["local"].revision=QString(64,'a');
    target.notes={{"text-local","保留文字"},{"text-b","第二段"}};target.hidden={"text-b"};
    auto applied=applyTemplate(target,sample,{},true);
    CHECK(applied.title==target.title&&applied.byline==target.byline&&applied.aliases==target.aliases);
    CHECK(applied.fixedView==target.fixedView&&applied.fixedCrs==target.fixedCrs&&applied.targetScale==20000);
    CHECK(applied.dpi==150&&applied.insetTerrain&&applied.insetMap.isNull()&&applied.labelEdits==target.labelEdits);
    CHECK(applied.paper=="a3"&&applied.theme==2&&applied.columns==3&&applied.accent==old.accent);
    CHECK(applied.notes[0].text=="保留文字"&&applied.notes[1].text=="第二段");
    CHECK(applied.positions.value("text-local")==old.positions.value("text-private"));
    CHECK(!partVisible(applied,"crs")&&!partVisible(applied,"text-b"));
    auto fresh=applyTemplate(Layout{},sample,{},false,false);
    CHECK(!fresh.inset&&!fresh.insetTerrain&&fresh.notes.size()==1&&fresh.notes.first().text.isEmpty());
    auto extra=package["style"].toObject();extra["fixedCrs"]="should not be read";extra["title"]="should not be read";
    extra["mapId"]=old.insetMap.toString();package["style"]=extra;
    auto safe=readLayoutTemplate(package).style;
    CHECK(safe.fixedCrs.isEmpty()&&safe.title.isEmpty()&&safe.insetMap.isNull());
    package["version"]=8;FAILS(readLayoutTemplate(package));
    package["version"]=1;package["slots"]=4100;FAILS(readLayoutTemplate(package));
    FAILS(readLayoutTemplate(layoutJson(old)));
    if(!images.isEmpty())saveLayoutTemplate(readLayout(mapAt(scene,1).printLayout),images+"/dual.mylayout");
}
void studioLayout(const Project& p,QTemporaryDir& tmp,const QString& images){
    templates(p,tmp,images);
    Layout o;o.title="青屿湾  ·  公共交通";o.subtitle="滨江线、新城线与公园线  /  站点分布与沿线街区";
    o.byline="练习数据为虚构城市，图中比例按主图中心估算。";
    o.annotation="三条线路连接沿江街区、校园与住宅。站点位置仅供软件练习。";
    o.dpi=150;o.ratio=true;o.northStyle=1;o.coordinates=true;o.grid=2;
    o.positions["title"]={46,15,860,50};
    o.positions["note"]={914,430,246,108};
    o.fonts["title"]={"Microsoft YaHei UI",31,QColor("#193e43"),0,true,false};
    o.inset=true;o.insetCenter={.47,.41};o.insetZoom=2.5;
    o.notes={{"text-1","公交换乘与路网"}};o.positions["text-1"]={924,29,233,35};
    o.fonts["text-1"]={"Microsoft YaHei UI",16,QColor("#087e74"),2,true,false};
    auto raw=layoutRows(p);CHECK(raw.size()>20);
    o.aliases[raw[1].key]="公交站点";
    o.legendOrder={raw[1].key,raw[0].key};
    for(const auto& it:raw)if(it.layer==p.layers.at(10).id||it.layer==p.layers.at(8).id||
                              it.layer==p.layers.at(0).id)o.legendHidden<<it.key;
    auto sorted=arrangeLegend(raw,o);CHECK(sorted.size()<raw.size());
    CHECK(sorted.first().entry.text=="公交站点"&&sorted.first().key==raw[1].key);
    auto longKeys=p;
    auto& symbol=longKeys.layers[2].symbol;
    CHECK(symbol.scheme=="category"&&symbol.categories.size()>=3);
    QString stem(185,QChar(0x4e2d));
    symbol.categories[0]=stem+" A";symbol.categories[1]=stem+" B";symbol.categories[2]=stem+" B";
    const auto many=layoutRows(longKeys);
    CHECK(arrangeLegend(many,Layout{}).size()==many.size());
    auto saved=layoutJson(o);auto again=readLayout(saved);
    CHECK(layoutJson(again)==saved);
    auto project=p;project.printLayout=saved;
    auto file=tmp.filePath("排版工程.mygis");saveProject(project,file);
    auto refreshed=readProject(file);
    CHECK(refreshed.printLayout==saved&&mapAt(refreshed,1).printLayout==mapAt(p,1).printLayout);
    auto land=p;switchMap(land,1);
    const auto overview=readLayout(land.printLayout);CHECK(overview.insetTerrain&&overview.inset);
    LayoutCache plateCache;auto flat=layoutSample(land,overview,1260,&plateCache);
    CHECK(plateCache.plate.image.width()>340&&plateCache.plate.camera.vertical==4);
    CHECK(flat.image==layoutSample(land,overview,1260,&plateCache).image);
    CHECK(std::none_of(flat.checks.cbegin(),flat.checks.cend(),[](const LayoutCheck& i){
        if(i.level!=CheckLevel::Optional)fprintf(stderr,"Unexpected check: %s\n",qPrintable(i.message));
        return i.level!=CheckLevel::Optional;
    }));
    auto messy=overview;
    messy.title=QString("山地与河谷").repeated(38);
    messy.fonts["title"].color="#eeeeee";
    messy.fonts["title"].size=32;
    messy.positions["north"]={155,235,65,65};messy.positions["scale"]={135,238,205,64};
    messy.notes.append(LayoutNote{"text-draft","双击输入文字"});
    messy.byline.clear();messy.legendColor=QColor("#1d383f");
    const auto flawed=layoutSample(land,messy,1260,&plateCache);
    auto reports=[&](QString key,CheckLevel level){
        return std::any_of(flawed.checks.cbegin(),flawed.checks.cend(),[&](const LayoutCheck& item){
            return item.target==key&&item.level==level;
        });
    };
    CHECK(reports("title",CheckLevel::Drawing)&&reports("title",CheckLevel::Review));
    CHECK(reports("north",CheckLevel::Review)&&reports("text-draft",CheckLevel::Review));
    CHECK(reports("legend",CheckLevel::Review)&&reports("byline",CheckLevel::Optional));
    CHECK(!flawed.warnings.isEmpty()&&flawed.checks.size()>flawed.warnings.size());
    CHECK(layoutSample(land,overview,1260,&plateCache).image==flat.image);
    auto compactKey=overview;compactKey.wideRamp=false;
    CHECK(!readLayout(layoutJson(compactKey)).wideRamp);
    CHECK(!readLayoutTemplate(makeLayoutTemplate(compactKey)).style.wideRamp);
    const auto bar=std::find_if(flat.rows.cbegin(),flat.rows.cend(),[](const auto& row){return !row.entry.lowLabel.isEmpty();});
    CHECK(bar!=flat.rows.cend()&&bar->entry.highLabel.endsWith(" m"));
    const auto shortKey=layoutSample(land,compactKey,1260,&plateCache);
    CHECK(shortKey.image!=flat.image);
    auto renamed=overview;renamed.aliases[bar->key]="海拔设色范围";
    auto alias=layoutSample(land,renamed,1260,&plateCache);
    CHECK(alias.image!=shortKey.image&&alias.image!=flat.image);
    renamed.wideRamp=false;
    CHECK(layoutSample(land,renamed,1260,&plateCache).image==alias.image);
    // Editing the last row of a two-column legend changes its right column
    // only. Regressions in column origins used to stack both at the left edge.
    auto two=overview;two.columns=2;two.positions["legend"]={40,672,760,112};
    const auto wide=layoutSample(land,two,1200,&plateCache);
    CHECK(wide.warnings.isEmpty());
    two.aliases[bar->key]="高程范围";
    const auto rightColumn=layoutSample(land,two,1200,&plateCache);
    CHECK(rightColumn.image.copy(40,675,372,103)==wide.image.copy(40,675,372,103));
    CHECK(rightColumn.image.copy(424,675,372,103)!=wide.image.copy(424,675,372,103));
    for(const auto& warning:flat.warnings)fprintf(stderr,"Terrain page: %s\n",qPrintable(warning));
    CHECK(flat.warnings.isEmpty());
    auto alternate=overview;alternate.insetMap=land.mapId;alternate.dpi=96;
    auto paired=layoutSample(p,alternate,1250);CHECK(!paired.image.isNull());
    if(!images.isEmpty()){
        CHECK(flat.image.save(images+"/terrain-plate.png"));
        auto city=readLayout(p.printLayout);
        writeMapBook(p,{{0,city},{1,overview}},images+"/practice.pdf");
    }
    auto unavailable=land;unavailable.relief["source"]=QUuid::createUuid().toString();
    FAILS(layoutSample(unavailable,overview,900));
    auto lostTexture=land;lostTexture.relief["texture"]=QUuid::createUuid().toString();
    FAILS(terrainPlate(lostTexture,{500,300}));
    auto draped=land;draped.relief["texture"]="map";
    auto overlay=terrainPlate(draped,{512,325});
    CHECK(overlay.texture=="地图贴图"&&overlay.high>overlay.low);
    LayoutCache cache;
    auto result=layoutSample(p,o,1200,&cache);
    CHECK(result.mapView.isValid()&&result.denominator>10000&&result.rows.size()==raw.size());
    CHECK(result.image==layoutSample(p,o,1200,&cache).image);
    CHECK(!result.spots.isEmpty());
    {
        const auto& spots=result.spots;
        const QPointF center(451,391);
        const auto s=*std::min_element(spots.cbegin(),spots.cend(),[&](auto& a,auto& b){
            return QLineF(a.anchor,center).length()<QLineF(b.anchor,center).length();
        });
        CHECK(s.revision.size()==64&&!s.original.isEmpty());
        Layout amended=o;auto& mark=amended.labelEdits[s.key];
        mark.revision=s.revision;mark.text="换乘中心";mark.placed=true;mark.offset={46,-32};
        mark.size=15;mark.ink=QColor("#864318");mark.angle=7;
        CHECK(readLayout(layoutJson(amended)).labelEdits==amended.labelEdits);
        auto inProject=p;inProject.printLayout=layoutJson(amended);
        auto path=tmp.filePath("标注工程.mygis");saveProject(inProject,path);
        auto restored=readProject(path);
        CHECK(readLayout(restored.printLayout).labelEdits==amended.labelEdits);
        auto has=[&](const LayoutResult& r,bool checkOffset){
            for(const auto& item:r.spots)if(item.key==s.key){
                if(checkOffset){
                    CHECK(item.text==mark.text);
                    CHECK(QLineF(item.bounds.center()-item.anchor,mark.offset).length()<.2);
                }
                return true;
            }
            return false;
        };
        auto moved=layoutSample(p,amended,1200,&cache);
        CHECK(moved.image!=result.image&&has(moved,true));
        CHECK(has(layoutSample(restored,amended,2000),true));
        if(!images.isEmpty()){
            CHECK(moved.image.save(images+"/labels.png"));
            writeLayout(p,amended,images+"/labels.pdf");
        }
        mark.leader=false;CHECK(layoutSample(p,amended,1200,&cache).image!=moved.image);
        mark.hidden=true;CHECK(!has(layoutSample(p,amended,1200,&cache),false));
        mark.hidden=false;mark.offset={1400,1200};
        CHECK(layoutSample(p,amended,1200,&cache).warnings.join(" ").contains("超出主图"));
        mark.offset={46,-32};
        auto changed=p;
        for(auto& layer:changed.layers)if(layer.id==QUuid(s.key.section('/',0,0))){
            auto& feature=layer.data.features[s.key.section('/',1).toInt()];
            feature.values[layer.symbol.labelField]="新名称";
        }
        auto stale=layoutSample(changed,amended,1200);
        CHECK(stale.warnings.join(" ").contains("要素已改变"));
        for(const auto& item:stale.spots)CHECK(item.text!=mark.text);
    }
    auto masked=o;masked.inset=false;masked.legend=false;masked.north=false;masked.scale=false;
    masked.coordinates=false;masked.annotation.clear();masked.notes.clear();
    masked.positions["map"]={40,115,850,620};masked.whole=true;
    auto visible=layoutSample(p,masked,1200,&cache);auto firstCache=cache.primaryKey;
    CHECK(cache.primary.labelCount>2);
    masked.notes={{"text-2","挡住所有标注"}};masked.positions["text-2"]=masked.positions["map"];
    layoutSample(p,masked,1200,&cache);CHECK(cache.primaryKey!=firstCache&&cache.primary.labelCount==0);
    auto gated=p;
    for(auto& layer:gated.layers)if(!layer.raster)
        layer.symbol.lettering.minDenominator=visible.denominator*.90;
    LayoutCache sizes;masked.notes.clear();
    layoutSample(gated,masked,1200,&sizes);CHECK(sizes.primary.labelCount>2);
    masked.paper="a3";layoutSample(gated,masked,1200,&sizes);CHECK(sizes.primary.labelCount==0);
    if(!result.warnings.isEmpty())fprintf(stdout,"page warnings: %s\n",qPrintable(result.warnings.join(" / ")));
    auto svg=tmp.filePath("可编辑.svg");writeLayout(p,o,svg);
    auto bytes=read(svg);CHECK(bytes.contains("<svg")&&bytes.contains("<path")&&bytes.contains("<text"));
    QXmlStreamReader xml(bytes);while(!xml.atEnd())xml.readNext();CHECK(!xml.hasError());
    CHECK(bytes.contains("clip-path")&&!bytes.contains("<image")&&bytes.count("<path")>500);
    if(!images.isEmpty()){
        CHECK(result.image.save(images+"/custom.png"));
        writeLayout(p,o,images+"/custom.pdf");
        CHECK(QFile::copy(svg,images+"/custom.svg"));
    }
    auto copy=o;o.positions["legend"]={950,102,151,78};
    CHECK(!layoutSample(p,o,960,&cache).warnings.isEmpty());o=copy;
    o.grayscale=true;
    auto gray=layoutPreview(p,o,880);CHECK(gray.isGrayscale());
    auto mono=o;mono.title="车站 A & B <两岸> #99abcd";
    mono.insetMap=mapAt(p,1).mapId;mono.matchExtent=true;mono.dpi=96;
    auto graySvg=tmp.filePath("灰度图.svg");writeLayout(p,mono,graySvg);
    auto grayData=read(graySvg);
    CHECK(grayData.contains("<image")&&grayData.contains("<text")&&grayData.contains("#99abcd"));
    QXmlStreamReader parser(grayData);bool foundTitle=false;
    while(!parser.atEnd()){
        parser.readNext();if(!parser.isStartElement())continue;
        if(parser.name()==QStringLiteral("title"))foundTitle=parser.readElementText()==mono.title;
        for(auto attribute:parser.attributes()){
            auto name=attribute.name().toString();
            if(name!="fill"&&name!="stroke"&&name!="stop-color")continue;
            auto color=QColor::fromString(attribute.value());
            CHECK(!color.isValid()||color.red()==color.green()&&color.blue()==color.green());
        }
    }
    CHECK(!parser.hasError()&&foundTitle);
    if(!images.isEmpty())CHECK(QFile::copy(graySvg,images+"/gray.svg"));
    setPreset(o,"compare");o.grayscale=false;o.notes.clear();o.theme=1;
    o.insetMap=mapAt(p,1).mapId;o.matchExtent=true;o.insetTitle="同一区域的地形与河流";
    o.title="青屿湾公交与地形";o.subtitle="公共交通网络与自然地貌对照";o.paper="a3";
    auto pair=layoutSample(p,o,1260,&cache);CHECK(pair.image.width()==1260);
    if(!images.isEmpty()){CHECK(pair.image.save(images+"/compare.png"));writeLayout(p,o,images+"/compare.pdf");}
    auto setScale=copy;setScale.dpi=150;setScale.targetScale=25000;setScale.whole=true;
    setScale=readLayout(layoutJson(setScale));CHECK(setScale.targetScale==25000);
    for(auto paper:{"a4","a5","a3","square"}){
        setScale.paper=paper;
        auto preview=layoutSample(p,setScale,1110);
        CHECK(std::abs(preview.denominator-25000.)<.03);
        auto center=preview.mapView.center();setScale.positions["map"]={45,110,540,565};
        auto resized=layoutSample(p,setScale,1052);
        CHECK(std::abs(resized.denominator-25000.)<.03&&
              (center-resized.mapView.center()).manhattanLength()<1e-5);
        setScale.positions.clear();
    }
    auto b=readLayout({},"青屿湾  ·  地形");b.paper="a5";b.portrait=true;b.dpi=150;
    b.fillFrame=true;
    auto hill=p;switchMap(hill,1);auto fitted=layoutSample(hill,b,970);
    CHECK(fitted.mapView.width()<=hill.view.width()+.001&&fitted.mapView.height()<=hill.view.height()+.001);
    b.subtitle="高程晕渲与等高线";b.byline="MYGIS 练习数据 · 地形为模拟高程";b.ratio=true;
    auto path=images.isEmpty()?tmp.filePath("合订.pdf"):images+"/map-book.pdf";
    auto bad=tmp.filePath("不完整的图集.pdf");auto breakPage=b;breakPage.plain=true;
    FAILS(writeMapBook(p,{{0,copy},{1,breakPage}},bad));CHECK(!QFile::exists(bad));
    FAILS(writeMapBook(p,{},bad));FAILS(writeMapBook(p,{{12,b}},bad));CHECK(!QFile::exists(bad));
    auto booklet=writeMapBook(p,{{0,copy},{1,b},{0,o}},path);
    CHECK(booklet.size()==1&&read(path).startsWith("%PDF"));
    FAILS(writeMapBook(p,{{0,o}},path));
    if(!pair.warnings.isEmpty())fprintf(stdout,"pair warnings: %s\n",qPrintable(pair.warnings.join(" / ")));
    auto missing=p;eraseMap(missing,1);FAILS(layoutPreview(missing,o));
    setPreset(o,"edge");o.theme=3;o.paper="slide";o.annotation.clear();
    auto slide=layoutPreview(p,o,1280);CHECK(slide.size()==QSize(1280,720));
    if(!images.isEmpty())CHECK(slide.save(images+"/slide.png"));
    o.portrait=true;o.paper="square";CHECK(outputPixels(o).width()==outputPixels(o).height());
    auto huge=containPart("legend",{-3000,-1000,50000,60000},o);
    CHECK(huge.topLeft()==QPointF(0,0)&&huge.size()==sheetSize(o));
    auto small=readLayout(QJsonObject{{"legendSize",-150},{"columns",9999},{"zoom",-1000}});
    CHECK(small.legendSize==8&&small.columns==6&&small.insetZoom==1);
}
void run(const QString& images) {
    QTemporaryDir tmp;
    auto p=sampleProject(tmp.path());
    if(!images.isEmpty())QDir().mkpath(images);
    studioLayout(p,tmp,images);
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
