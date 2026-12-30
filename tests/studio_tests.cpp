#include "check.h"
#include "core/demo.h"
#include "core/maps.h"
#include "core/project.h"
#include "map/relief.h"
#include "map/lettering.h"
#include "map/cartography.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "ui/map_preview.h"
#include "ui/layout_canvas.h"
#include <QListWidget>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <QTableWidget>
#include <QSpinBox>
#include "ui/catalog.h"
#include "ui/dialogs.h"
#include "ui/layers.h"
#include "ui/tool_finder.h"
#include "ui/task_data.h"
#include "ui/widgets.h"
#include "ui/window.h"
#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QSettings>
#include <QScrollArea>
#include <QStandardPaths>
#include <QTabBar>
#include <QTimer>
#include <QTreeWidget>
#include <QtTest/QTest>
#include <functional>
using namespace mygis;
namespace {
QString folder,problemSeen;
struct Hidden:QObject {
    bool eventFilter(QObject* obj,QEvent* e)override{
        if(e->type()==QEvent::Polish&&obj->isWidgetType()){
            auto* w=static_cast<QWidget*>(obj);
            if(w->isWindow())w->setAttribute(Qt::WA_DontShowOnScreen);
        }
        return false;
    }
};
void shot(QWidget* w,QString caption){
    QTest::qWait(55);
    for(auto* area:w->findChildren<QScrollArea*>()){
        if(!area->isVisible()||!area->widget()||area->horizontalScrollBarPolicy()!=Qt::ScrollBarAlwaysOff)continue;
        if(area->widget()->width()>area->viewport()->width()+1){
            fprintf(stderr,"%s Overflow %d %d %s\n",qPrintable(caption),area->widget()->width(),area->viewport()->width(),qPrintable(area->widget()->objectName()));
            CHECK(area->widget()->width()<=area->viewport()->width()+1);
        }
    }
    for(auto* c:w->findChildren<QWidget*>()){
        if(!c->isVisible()||!c->parentWidget()||c->isWindow())continue;
        if(!qobject_cast<QAbstractSpinBox*>(c)&&!qobject_cast<QComboBox*>(c)&&!qobject_cast<QPushButton*>(c))continue;
        if(c->geometry().right()>c->parentWidget()->width()+2){
            fprintf(stderr,"clipped %s %s %s right %d in %d\n",qPrintable(caption),c->metaObject()->className(),qPrintable(c->objectName()),c->geometry().right(),c->parentWidget()->width());
            CHECK(c->geometry().right()<=c->parentWidget()->width()+2);
        }
    }
    if(!folder.isEmpty())CHECK(w->grab().save(folder+"/"+caption+".png"));
}
template<class W>
W* child(QWidget* parent,QString name={}){
    auto p=parent->findChild<W*>(name);
    if(!p)throw std::runtime_error(("Missing widget "+name).toStdString());
    return p;
}
QAbstractButton* named(QWidget* parent,QString label){
    for(auto* b:parent->findChildren<QAbstractButton*>())if(b->text()==label)return b;
    throw std::runtime_error(("Missing action "+label).toStdString());
}
void inside(std::function<void(QDialog*)> action,int delay=110){
    problemSeen.clear();
    QTimer::singleShot(delay,qApp,[action=std::move(action)]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog)dialog=qobject_cast<QDialog*>(QApplication::activePopupWidget());
        if(!dialog){problemSeen="Expected dialog";return;}
        try{
            if(auto* m=qobject_cast<QMessageBox*>(dialog))throw std::runtime_error(m->text().toStdString());
            action(dialog);
        }catch(const std::exception& e){
            if(!problemSeen.isEmpty())problemSeen+="\n";
            problemSeen+=dialog->objectName()+" "+QString::fromUtf8(e.what());dialog->reject();
        }
    });
}
void checkGuide(QDialog* d,const QString& title,const QString& capture={}){
    auto* trigger=child<QToolButton>(d,"contextHelp");
    CHECK(trigger->shortcut()==QKeySequence(Qt::Key_F1));
    bool seen=false;
    inside([&](QDialog* guide){
        CHECK(guide->objectName()=="mygisGuide");
        auto* list=child<QListWidget>(guide,"guidePages");
        CHECK(list->currentItem()&&list->currentItem()->text()==title);
        CHECK(!child<QPushButton>(guide,"primary")->isVisible());
        seen=true;
        if(!capture.isEmpty())shot(guide,capture);
        named(guide,"回到操作")->click();
    });
    trigger->click();
    CHECK(seen&&problemSeen.isEmpty()&&d->isVisible());
}
// Drive both public tool indexes from the same registry the application uses.
// Export only built-in descriptions, never layer names or application settings.
void writeGuideIndex(){
    QJsonArray entries,groups;
    for(const auto* list:{&catalog(),&mapCommands()})for(const auto& t:*list){
        entries.append(QJsonObject{{"id",t.id},{"name",t.name},{"desc",t.description},
                                   {"words",t.keywords},{"note",t.note}});
    }
    for(const auto& g:toolCategories()){
        groups.append(QJsonObject{{"id",g.id},{"name",g.label},{"hint",g.examples},
                                 {"color",g.color},{"ids",QJsonArray::fromStringList(g.tools)}});
    }
    QJsonObject index{{"version",QCoreApplication::applicationVersion()},
                      {"entries",entries},{"groups",groups}};
    auto bytes=QJsonDocument(index).toJson();
    QFile file(folder+"/tool-index.json");
    CHECK(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    CHECK(file.write(bytes)==bytes.size()&&file.flush());
}
void verifyTools(){
    QSet<QString> ids;
    for(const auto* list:{&catalog(),&mapCommands()})for(const auto& t:*list){
        CHECK(!ids.contains(t.id)&&findTool(t.id)&&!t.name.isEmpty());ids<<t.id;
    }
    QSet<QString> covered;
    for(const auto& group:toolCategories())for(const auto& id:group.tools){
        if(!ids.contains(id)||covered.contains(id))fprintf(stderr,"unexpected tool %s\n",qPrintable(id));
        CHECK(ids.contains(id)&&!covered.contains(id));covered<<id;
    }
    for(const auto& missing:ids-covered)fprintf(stderr,"missing tool %s\n",qPrintable(missing));
    CHECK(covered==ids);
    for(const auto& path:taskPaths())for(const auto& step:path.steps)
        CHECK(ids.contains(step.id)&&!step.instruction.isEmpty());
    const QList<QPair<QString,QString>> requests={
        {"我想按区县出图","@layout"},{"每个面一页","@layout"},{"复用版式","@layout"},
        {"图例放不下怎么办","@layout"},{"标注重叠","@layout"},{"打印前检查","@layout"},
        {"我想知道哪些地块离车站远","farther"},{"每个村离最近的医院多远","nearest"},
        {"想在图上改一个地名","@layout"},{"怎么做一个带引线的标注","@layout"},{"地形立体插图","@layout"},
        {"把三张地图合订成一份 PDF","@layout"},{"打印成SVG","@layout"},{"局部放大图","@layout"},
        {"去掉云层","quality"},{"把纸质图放到地图上","georef"},{"把栅格转成面","polygonize"},
        {"把这些地块合为一个","dissolve"},{"按类别统计合计","summary"},{"土地分类分组求和","summary"},
        {"自动分组","@autoGroup"},{"把航拍图叠在地形上","@relief"},{"复制地图","@copyMap"},
        {"栅格的像元大小不同","align"},{"合并红光和近红外单波段文件","stack"},
        {"用高程画等高线","contours"},{"给高程加个山体阴影","hillshade"},{"画条高程剖面","profile"},
        {"学校点的热力图","density"},{"把 SHP 转成 GeoJSON","@export"},{"把图层分组","@newGroup"},
        {"导出带图例的PDF","@layout"},{"打包给别人","@pack"},{"图层对不上","@info"},{"想从 A 走到 B 怎么走","route"},
        {"给河流周围画500米的圈","buffer"},{"我想美化地图","@mapPalette"},{"把县界外的路切掉","clip"},{"Excel 坐标变点","@import"},
        {"统计各区有多少学校","count"},{"高程哪里陡","slope"},{"栅格如何转换投影","rproject"},
        {"把山变成立体地形","@relief"},{"找附近的医院","nearby"},{"计算植被指数","ndvi"}};
    for(const auto& [query,expected]:requests){
        const auto answers=matchingTools(query);
        if(answers.isEmpty()||answers.first()->id!=expected)
            fprintf(stderr,"%s expected %s, got %s\n",qPrintable(query),qPrintable(expected),
                    answers.isEmpty()?"none":qPrintable(answers.first()->id));
        CHECK(!answers.isEmpty()&&answers.first()->id==expected);
    }
    printf("%d tools in %d groups, %d guides, %d questions\n",int(ids.size()),int(toolCategories().size()),
           int(taskPaths().size()),int(requests.size()));
}
void ready(MainWindow& w){
    CHECK(QTest::qWaitFor([&]{return w.map()->idle();},14000));
    CHECK(w.map()->currentFrame().errors.isEmpty());
}
void terrain(QWidget* w,Project& p,bool add){
    inside([add](QDialog* d){
        CHECK(d->objectName()=="terrainDialog");
        auto* ok=named(d,"保存视角");
        auto* canvas=child<QWidget>(d,"terrainView");
        auto* v=child<QDoubleSpinBox>(d,"terrainVertical");
        auto* yaw=child<QDoubleSpinBox>(d,"terrainYaw");
        CHECK(QTest::qWaitFor([&]{return ok->isEnabled();},18000));
        if(add){
            CHECK(child<QComboBox>(d,"terrainSource")->currentText().contains("DEM"));
            shot(d,"terrain");
            checkGuide(d,"立体地形与晕渲","help-terrain");
            auto* selected=child<QComboBox>(d,"terrainSource");
            auto* verified=child<QCheckBox>(d,"confirmHeight");
            auto* out=child<QPushButton>(d,"exportTerrain");
            auto* band=child<QComboBox>(d,"terrainBand");
            const auto beforeSource=selected->currentIndex();
            const int photo=selected->findText("多光谱",Qt::MatchContains);
            CHECK(photo>=0&&photo!=beforeSource&&!verified->isVisible());
            selected->setCurrentIndex(photo);QTest::qWait(140);
            CHECK(verified->isVisible()&&!ok->isEnabled()&&!out->isEnabled());
            shot(d,"height-check");
            verified->click();CHECK(verified->isChecked());
            band->setCurrentIndex(1);
            CHECK(!verified->isChecked()&&!ok->isEnabled()&&!out->isEnabled());
            selected->setCurrentIndex(beforeSource);
            CHECK(QTest::qWaitFor([&]{return ok->isEnabled();},18000));
            CHECK(!verified->isVisible()&&out->isEnabled());
            auto before=yaw->value();QTest::keyClick(canvas,Qt::Key_Right);CHECK(yaw->value()!=before);
            v->setValue(3.25);
            auto* surface=child<QComboBox>(d,"terrainTexture");CHECK(surface->count()>=3);
            surface->setCurrentIndex(1);QTest::qWait(50);surface->setCurrentIndex(2);
            CHECK(QTest::qWaitFor([&]{return ok->isEnabled();},18000));
            shot(d,"terrain-texture");child<QPushButton>(d,"addRelief")->click();
        }else{
            CHECK(v->value()==3.25);
            choose(child<QComboBox>(d,"terrainTexture"),"");
            child<QCheckBox>(d,"terrainContours")->click();d->reject();
        }
    });
    auto changed=reliefDialog(w,p);
    CHECK(problemSeen.isEmpty()&&changed==add);
    CHECK(p.relief["vertical"].toDouble()==3.25);
    CHECK(p.layers.last().rasterStyle.mode=="relief");
    CHECK(layerTree(p).last().group.isNull());
}
void waitMapPreview(QDialog* d){
    QTest::qWait(190);auto* preview=child<MapPreview>(d);
    CHECK(QTest::qWaitFor([&]{return preview->idle();},14000));
}
void styleTest(QWidget* host,const Project& p){
    auto points=p.layers.at(1);
    inside([](QDialog* d){
        auto* tabs=child<QTabWidget>(d,"styleTabs");
        choose(child<QComboBox>(d,"markerShape"),"diamond");child<QDoubleSpinBox>(d,"symbolRadius")->setValue(6);
        waitMapPreview(d);shot(d,"symbols");
        tabs->setCurrentIndex(1);
        choose(child<QComboBox>(d,"labelField"),0);choose(child<QComboBox>(d,"labelPosition"),"top");
        child<QDoubleSpinBox>(d,"labelSize")->setValue(14.5);
        child<QSpinBox>(d,"labelPriority")->setValue(8);
        child<QDoubleSpinBox>(d,"labelDx")->setValue(2.5);
        child<QLineEdit>(d,"labelSuffix")->setText("站");
        waitMapPreview(d);shot(d,"labels");checkGuide(d,"标注与地名微调");named(d,"应用样式")->click();
    });
    CHECK(editStyle(host,points,&p)&&problemSeen.isEmpty());
    CHECK(points.symbol.marker=="diamond"&&points.symbol.pointSize==6);
    auto& t=points.symbol.lettering;
    CHECK(t.size==14.5&&t.priority==8&&t.dx==2.5&&t.anchor=="top"&&t.suffix=="站");
    auto fresh=p.layers.at(1);applyStyle(fresh,styleJson(points));
    for(auto key:styleJson(points).keys())if(styleJson(points)[key]!=styleJson(fresh)[key])
        fprintf(stderr,"Style roundtrip differs for %s\n",qPrintable(key));
    CHECK(styleJson(fresh)==styleJson(points));
    CHECK(labelText(fresh.symbol,points.data.features.first()).endsWith("站"));
    auto routes=p.layers.at(2);
    inside([](QDialog* d){
        child<QDoubleSpinBox>(d,"lineCasing")->setValue(1.25);
        child<QDoubleSpinBox>(d,"lineOffset")->setValue(1.5);
        auto* tabs=child<QTabWidget>(d,"styleTabs");tabs->setCurrentIndex(1);
        choose(child<QComboBox>(d,"labelField"),0);choose(child<QComboBox>(d,"labelPosition"),"along");
        tabs->setCurrentIndex(2);waitMapPreview(d);
        auto* table=child<QTableWidget>(d,"classLegend");
        CHECK(table->isVisible()&&table->rowCount()==3);
        table->item(0,1)->setText("滨江线 · 首末站");
        waitMapPreview(d);shot(d,"class-colors");named(d,"应用样式")->click();
    });
    CHECK(editStyle(host,routes,&p)&&problemSeen.isEmpty());
    CHECK(routes.symbol.casing==1.25&&routes.symbol.lineOffset==1.5&&routes.symbol.lettering.anchor=="along");
    CHECK(legendCaption(routes,0)=="滨江线 · 首末站");
    auto demo=p;demo.layers[1]=points;demo.layers[2]=routes;
    auto frame=render(demo,{{920,680},1,p.background,false,true});
    CHECK(frame.errors.isEmpty()&&frame.labelCount>5);
    if(!folder.isEmpty())CHECK(frame.image.save(folder+"/styled.png"));
    auto dem=p.layers.last();
    inside([](QDialog* d){
        choose(child<QComboBox>(d,"rasterMode"),"relief");choose(child<QComboBox>(d,"rasterRamp"),"clay");
        waitMapPreview(d);shot(d,"shading-style");named(d,"应用样式")->click();
    });
    CHECK(editStyle(host,dem,&p)&&problemSeen.isEmpty());CHECK(dem.rasterStyle.mode=="relief");
}
void paletteTest(QWidget* parent,const Project& input,const QString& file){
    auto p=input;
    auto origStyle=styleJson(input.layers.at(4));
    auto theme=mapThemes().at(3);
    auto before=input.mapId;
    for(const auto& t:mapThemes()){
        auto sample=input;
        applyTheme(sample,t,{});
        CHECK(sample.background==t.paper);
        CHECK(sample.layers.at(4).symbol.color==t.water);
        CHECK(sample.layers.at(2).symbol.palette.size()==3);
        CHECK(sample.layers.at(12).rasterStyle.mode==input.layers.at(12).rasterStyle.mode);
        CHECK(styleJson(sample.layers.at(1)).contains("typeStyle"));
        auto view=render(sample,{{800,570},1,sample.background,false,true});
        CHECK(view.errors.isEmpty()&&view.labelCount>6);
        if(!folder.isEmpty())CHECK(view.image.save(folder+"/theme-"+t.id+".png"));
    }
    inside([&](QDialog* d){
        child<QAbstractButton>(d,"theme-dusk")->click();
        waitMapPreview(d);shot(d,"palette");
        checkGuide(d,"整图配色与符号");
        auto* tabs=child<QTabWidget>(d,"themeTabs");tabs->setCurrentIndex(1);
        auto* box=child<QComboBox>(d,"role-"+p.layers.at(4).id.toString(QUuid::WithoutBraces));
        choose(box,"keep");waitMapPreview(d);shot(d,"roles");
        named(d,"应用到副本")->click();
    });
    CHECK(mapPaletteDialog(parent,p)&&problemSeen.isEmpty());
    CHECK(p.mapCount()==3&&p.mapId!=before&&p.background==theme.paper);
    CHECK(styleJson(p.layers.at(4))==origStyle&&styleJson(mapAt(p,0).layers.at(4))==origStyle);
    CHECK(p.colorPlan["id"]==theme.id);
    saveProject(p,file);auto again=readProject(file);
    CHECK(again.colorPlan==p.colorPlan&&again.background==p.background);
    CHECK(mapAt(p,0).background==input.background&&mapAt(p,0).mapId==before);
    inside([](QDialog* d){
        CHECK(child<QAbstractButton>(d,"theme-dusk")->isChecked());d->reject();
    });
    CHECK(!mapPaletteDialog(parent,again)&&problemSeen.isEmpty());
}
void waitLayout(QDialog* d){
    auto* save=child<QPushButton>(d,"saveLayout");
    CHECK(QTest::qWaitFor([&]{return save->isEnabled();},15000));
    QTest::qWait(80);
}
void adjustLabelTest(QDialog* d,LayoutCanvas* canvas){
    auto* adjust=child<QToolButton>(d,"adjustMarks");
    auto* manage=child<QToolButton>(d,"manageMarks");
    CHECK(!manage->isVisible());adjust->click();
    CHECK(adjust->isChecked()&&!canvas->labels().isEmpty());
    const auto map=canvas->screenBox("map");
    int center=0;
    auto distance=[&](int n){return QLineF(canvas->labelBox(n).center(),map.center()).length();};
    for(int i=1;i<canvas->labels().size();++i)if(distance(i)<distance(center))center=i;
    const auto key=canvas->labels().at(center).key;
    auto index=[&]{
        for(int k=0;k<canvas->labels().size();++k)if(canvas->labels().at(k).key==key)return k;
        return -1;
    };
    const auto from=canvas->labelBox(center).center().toPoint(),to=from+QPoint(45,-34);
    QTest::mousePress(canvas,Qt::LeftButton,{},from);
    QTest::mouseMove(canvas,to,30);QTest::mouseRelease(canvas,Qt::LeftButton,{},to);
    waitLayout(d);
    CHECK(manage->isVisible()&&index()>=0);
    CHECK(QLineF(canvas->labelBox(index()).center(),to).length()<2.);
    inside([](QDialog* dialog){
        CHECK(dialog->objectName()=="printLabelDialog");
        child<QLineEdit>(dialog,"printLabelName")->setText("换乘中心");
        child<QDoubleSpinBox>(dialog,"printLabelSize")->setValue(17);
        shot(dialog,"edit-label");child<QPushButton>(dialog,"applyPrintLabel")->click();
    });
    QTest::mouseClick(canvas,Qt::RightButton,{},to);
    CHECK(problemSeen.isEmpty());waitLayout(d);
    CHECK(index()>=0&&canvas->labels().at(index()).text=="换乘中心");
    QTest::mouseClick(canvas,Qt::LeftButton,{},to);
    QTest::keyClick(canvas,Qt::Key_Right,Qt::ShiftModifier);
    QTest::keyClick(canvas,Qt::Key_Right,Qt::ShiftModifier);
    waitLayout(d);CHECK(index()>=0);
    CHECK(std::abs(canvas->labelBox(index()).center().x()-to.x()-20*canvas->pageBounds().width()/1200.)<2.);
    shot(d,"label-placement");
    checkGuide(d,"标注与地名微调","help-label");
    QTest::keyClick(canvas,Qt::Key_Delete);waitLayout(d);
    CHECK(index()<0);
    inside([](QDialog* dialog){
        CHECK(dialog->objectName()=="reviewLabels");
        auto* list=child<QListWidget>(dialog,"manualLabelList");
        CHECK(list->count()==1&&list->item(0)->text().contains("已隐藏"));
        shot(dialog,"manual-labels");
        named(dialog,"取消隐藏")->click();
        CHECK(!list->item(0)->text().contains("已隐藏"));
        child<QPushButton>(dialog,"applyReviewLabels")->click();
    });
    manage->click();CHECK(problemSeen.isEmpty());waitLayout(d);
    CHECK(index()>=0&&canvas->labels().at(index()).text=="换乘中心");
    inside([](QDialog* dialog){
        child<QPushButton>(dialog,"resetMarks")->click();
        child<QPushButton>(dialog,"applyReviewLabels")->click();
    });
    manage->click();CHECK(problemSeen.isEmpty());waitLayout(d);
    CHECK(!manage->isVisible()&&index()>=0&&canvas->labels().at(index()).text!="换乘中心");
    QTest::keyClick(canvas,Qt::Key_Escape);CHECK(!adjust->isChecked());
}
void seriesTest(QDialog* editor){
    inside([](QDialog* d){
        CHECK(d->objectName()=="seriesWizard");checkGuide(d,"按区出图");
        auto* source=child<QComboBox>(d,"seriesLayer");
        auto* list=child<QListView>(d,"areaPages");
        auto* name=child<QLineEdit>(d,"seriesTitle");
        auto* next=named(d,"逐页预览");
        source->setCurrentIndex(source->findText("城市地块",Qt::MatchStartsWith));
        CHECK(list->model()->rowCount()>120&&!next->isEnabled());
        source->setCurrentIndex(source->findText("滨水绿地",Qt::MatchStartsWith));
        CHECK(list->model()->rowCount()==4&&next->isEnabled());
        name->setText("相同标题");CHECK(!next->isEnabled());
        name->setText("{名称}  ·  沿江公园与交通");CHECK(next->isEnabled());
        auto* filter=child<QLineEdit>(d,"seriesFilter");
        filter->setText("镜湖");QTest::qWait(160);
        CHECK(list->model()->rowCount()==1);
        named(d,"只选匹配项")->click();filter->clear();QTest::qWait(160);
        CHECK(list->model()->rowCount()==4);
        CHECK(list->model()->index(0,0).data(Qt::CheckStateRole)==Qt::Unchecked);
        CHECK(list->model()->index(1,0).data(Qt::CheckStateRole)==Qt::Checked);
        named(d,"清空")->click();CHECK(!next->isEnabled());
        named(d,"只选匹配项")->click();CHECK(next->isEnabled());
        shot(d,"areas");
        inside([](QDialog* book){
            CHECK(book->objectName()=="mapBook");
            auto* pages=child<QListWidget>(book,"bookPages");CHECK(pages->count()==4);
            auto* output=child<QPushButton>(book,"bookExport");
            CHECK(QTest::qWaitFor([&]{return output->isEnabled();},14000));
            pages->setCurrentRow(1);CHECK(pages->item(1)->text().contains("镜湖"));
            shot(book,"area-book");
            named(book,"上移")->click();CHECK(pages->item(0)->text().contains("镜湖"));
            pages->item(1)->setCheckState(Qt::Unchecked);CHECK(output->isEnabled());
            named(book,"返回选区")->click();
        },340);
        next->click();CHECK(problemSeen.isEmpty());
        CHECK(name->text()=="{名称}  ·  沿江公园与交通");d->reject();
    });
    child<QPushButton>(editor,"layoutAreas")->click();CHECK(problemSeen.isEmpty());
}
void layoutTest(QWidget* host,Project scene,const QString& file){
    inside([](QDialog* d){
        CHECK(d->objectName()=="layoutEditor");
        auto* tabs=child<QTabWidget>(d,"layoutTabs");
        auto* canvas=child<LayoutCanvas>(d,"layoutCanvas");
        waitLayout(d);
        child<QLineEdit>(d,"layoutTitle")->setText("青屿湾  ·  出行与换乘");
        child<QLineEdit>(d,"layoutSubtitle")->setText("沿江街区的公交网络与轨道接驳");
        child<QLineEdit>(d,"layoutByline")->setText("青屿湾练习工程   /   虚构城市示例");
        waitLayout(d);shot(d,"layout");
        auto* inspect=child<QPushButton>(d,"inspectSheet");CHECK(inspect->isEnabled());
        inside([](QDialog* popup){
            CHECK(popup->objectName()=="sheetReview");shot(popup,"check-clean");
            named(popup,"返回排版")->click();
        });
        inspect->click();CHECK(problemSeen.isEmpty());
        auto* headline=child<QLineEdit>(d,"layoutTitle");
        auto* byline=child<QLineEdit>(d,"layoutByline");
        auto* legendOn=child<QCheckBox>(d,"layoutHasLegend");
        auto oldTitle=headline->text(),oldSource=byline->text();
        headline->setText(QString("青屿湾跨江出行换乘与公共交通线路规划图").repeated(5));
        byline->clear();legendOn->setChecked(false);waitLayout(d);
        inside([](QDialog* popup){
            auto* gray=child<QCheckBox>(popup,"proofGray");
            CHECK(!gray->isChecked());gray->click();
            shot(popup,"check-sheet");
            for(auto* button:popup->findChildren<QPushButton*>()){
                if(button->property("action").toString()=="locate-title"){button->click();return;}
            }
            CHECK(false);
        });
        inspect->click();CHECK(problemSeen.isEmpty());
        CHECK(tabs->currentIndex()==1&&child<QComboBox>(d,"layoutElement")->currentData()=="title");
        CHECK(!child<QCheckBox>(d,"pageGrayscale")->isChecked());
        tabs->setCurrentIndex(0);headline->setText(oldTitle);byline->setText(oldSource);
        legendOn->setChecked(true);waitLayout(d);
        checkGuide(d,"排版、图例与副图","help-layout");
        inside([](QDialog* t){
            CHECK(t->objectName()=="templateDialog");
            shot(t,"save-template");t->reject();
        });
        named(d,"另存模板")->click();CHECK(problemSeen.isEmpty());
        inside([](QDialog* t){
            CHECK(t->objectName()=="templateDialog");
            auto* source=child<QComboBox>(t,"templateSource");CHECK(source->count()==1);
            auto* inset=child<QComboBox>(t,"templateInset");
            CHECK(inset->isVisible()&&inset->currentData().toString().startsWith("terrain/"));
            CHECK(inset->count()>=4);
            inset->setCurrentIndex(1);shot(t,"apply-template");
            named(t,"套用到当前地图")->click();
        });
        named(d,"套用模板")->click();CHECK(problemSeen.isEmpty());waitLayout(d);
        CHECK(child<QCheckBox>(d,"layoutHasInset")->isChecked());
        CHECK(child<QLineEdit>(d,"layoutTitle")->text()=="青屿湾  ·  出行与换乘");
        child<QToolButton>(d,"layoutUndo")->click();waitLayout(d);
        CHECK(!child<QCheckBox>(d,"layoutHasInset")->isChecked());
        adjustLabelTest(d,canvas);
        seriesTest(d);
        auto* scale=child<QSpinBox>(d,"pageScale");
        scale->setValue(25000);waitLayout(d);
        CHECK(!child<QCheckBox>(d,"fillMapFrame")->isEnabled());
        shot(d,"layout-scale");scale->setValue(0);waitLayout(d);
        CHECK(child<QCheckBox>(d,"fillMapFrame")->isEnabled());
        inside([](QDialog* book){
            CHECK(book->objectName()=="mapBook");
            checkGuide(book,"合订 PDF 与输出格式");
            auto* pages=child<QListWidget>(book,"bookPages");CHECK(pages->count()==2);
            auto* output=child<QPushButton>(book,"bookExport");
            CHECK(QTest::qWaitFor([&]{return output->isEnabled();},14000));
            shot(book,"book");named(book,"反选")->click();CHECK(!output->isEnabled());
            named(book,"反选")->click();CHECK(output->isEnabled());
            pages->setCurrentRow(1);named(book,"上移")->click();
            CHECK(pages->item(0)->data(Qt::UserRole).toInt()==1);
            child<QCheckBox>(book)->click();shot(book,"book-mono");
            book->resize(840,590);shot(book,"book-compact");book->reject();
        });
        child<QPushButton>(d,"layoutBook")->click();CHECK(problemSeen.isEmpty());
        auto north=canvas->screenBox("north");CHECK(north.isValid());
        auto from=north.center().toPoint(),to=from+QPoint(-85,43);
        QTest::mousePress(canvas,Qt::LeftButton,{},from);
        QTest::mouseMove(canvas,to,25);
        QTest::mouseRelease(canvas,Qt::LeftButton,{},to);
        waitLayout(d);
        auto shifted=canvas->screenBox("north");
        CHECK((shifted.center()-north.center()).manhattanLength()>65);
        child<QToolButton>(d,"layoutUndo")->click();waitLayout(d);
        CHECK((canvas->screenBox("north").center()-north.center()).manhattanLength()<2);
        child<QToolButton>(d,"layoutRedo")->click();
        auto corner=canvas->screenBox("north").bottomRight().toPoint(),after=corner+QPoint(12,12);
        QTest::mousePress(canvas,Qt::LeftButton,{},corner);QTest::mouseMove(canvas,after,15);
        QTest::mouseRelease(canvas,Qt::LeftButton,{},after);waitLayout(d);
        CHECK(canvas->screenBox("north").width()>shifted.width()+5);
        tabs->setCurrentIndex(2);
        auto* list=child<QListWidget>(d,"legendEntries");CHECK(list->count()>20);
        list->item(0)->setCheckState(Qt::Unchecked);list->item(1)->setText("公共汽车站");
        list->setCurrentRow(1);named(d,"上移")->click();
        child<QLineEdit>(d,"legendTitle")->setText("站点与线路");
        waitLayout(d);shot(d,"legend");
        child<QToolButton>(d,"layoutAddText")->click();
        child<QPlainTextEdit>(d,"layoutContent")->setPlainText("沿线街区");
        child<QDoubleSpinBox>(d,"layoutFontSize")->setValue(20);
        waitLayout(d);shot(d,"add-text");
        auto* pick=child<QComboBox>(d,"layoutElement");
        choose(pick,"inset");child<QCheckBox>(d,"layoutEnabled")->click();
        named(d,"在主图上选位置")->click();
        auto rect=canvas->screenBox("map");
        auto where=rect.topLeft()+QPointF(rect.width()*.4,rect.height()*.35);
        QTest::mouseClick(canvas,Qt::LeftButton,{},where.toPoint());
        waitLayout(d);shot(d,"inset");
        auto* hand=child<QToolButton>(d,"layoutPanMap");
        hand->click();
        auto at=rect.center().toPoint();
        QTest::mousePress(canvas,Qt::LeftButton,{},at);
        QTest::mouseMove(canvas,at+QPoint(12,23),25);QTest::mouseRelease(canvas,Qt::LeftButton,{},at+QPoint(12,23));
        waitLayout(d);hand->click();
        auto* format=child<QComboBox>(d,"layoutFormat");choose(format,"pgw");waitLayout(d);CHECK(!tabs->isTabEnabled(1));
        choose(format,"pdf");waitLayout(d);CHECK(tabs->isTabEnabled(1));
        child<QPushButton>(d,"saveLayout")->click();
    });
    auto result=exportLayout(host,scene,scene.mapName);
    CHECK(problemSeen.isEmpty()&&result.has_value());
    auto options=readLayout(*result);
    CHECK(options.title.contains("出行")&&options.positions.contains("north"));
    CHECK(options.notes.size()==1&&options.notes.at(0).text=="沿线街区");
    CHECK(options.inset&&std::abs(options.insetCenter.x()-.4)<.01&&std::abs(options.insetCenter.y()-.35)<.01);
    CHECK(options.fixedView.isValid()&&options.legendHidden.size()==1&&options.aliases.values().contains("公共汽车站"));
    scene.printLayout=*result;saveProject(scene,file);
    auto again=readProject(file);
    CHECK(again.printLayout==scene.printLayout);
    inside([](QDialog* d){
        waitLayout(d);CHECK(child<QLineEdit>(d,"legendTitle")->text()=="站点与线路");
        CHECK(child<QListWidget>(d,"legendEntries")->item(0)->text()=="公共汽车站");
        named(d,"双图")->click();waitLayout(d);shot(d,"dual-map");
        named(d,"平面与立体地形对照")->click();waitLayout(d);
        CHECK(child<QComboBox>(d,"insetSource")->currentData().toString().startsWith("terrain/"));
        shot(d,"terrain-sheet");
        d->resize(982,650);waitLayout(d);shot(d,"layout-compact");CHECK(d->width()<=982);
        d->reject();
    });
    CHECK(!exportLayout(host,again,again.mapName)&&problemSeen.isEmpty());
}

void checkData(Project& p){
    auto match=[&](QString id,QString name) {
        auto hints=taskInputs(p,id);
        CHECK(!hints.isEmpty()&&hints.first().name==name&&!hints.first().caution);
    };
    match("route","城市道路");match("terrain","高程 DEM");match("satellite","多光谱 RGB + 近红外");
    match("near","公交站点");match("clip","城市地块");
    auto copy=p;
    copy.layers.clear();
    CHECK(taskInputs(copy,"terrain").first().layer.isNull());
    Layer photo;photo.raster=true;photo.name="家里照片";photo.image.bands=3;
    photo.image.type="Byte";photo.image.georeferenced=true;photo.image.crs="EPSG:4326";
    copy.layers<<photo;
    CHECK(taskInputs(copy,"terrain").first().layer.isNull());
    CHECK(taskInputs(copy,"satellite").first().layer.isNull());
    copy.layers.first().image.bands=4;
    const auto rgba=taskInputs(copy,"satellite").first();
    CHECK(rgba.layer==photo.id&&rgba.caution&&rgba.hint.contains("透明"));
    copy.layers.first().image.bands=1;
    copy.layers.first().image.type="Float32";
    CHECK(taskInputs(copy,"terrain").first().caution);
    copy.layers.first().name="地形高程 DEM";
    CHECK(!taskInputs(copy,"terrain").first().caution);
    auto& z=copy.layers.first();
    z.name="海拔 DEM 坡度";
    CHECK(taskInputs(copy,"terrain").first().layer.isNull()&&!heightCaution(z,1).isEmpty());
    z.name="数值";z.image.path="demo.tif";CHECK(!elevationHint(z));
    z.image.path="N36E137.hgt";CHECK(elevationHint(z));
    z.image.path="satellite_dem.tif";z.image.bands=4;
    z.image.bandNames={"Red","Green","Blue","Elevation (m)"};
    CHECK(elevationBand(z)==4&&!heightCaution(z,1).isEmpty()&&heightCaution(z,4).isEmpty());
    z.image.bandNames[3]="NDVI";CHECK(!elevationHint(z)&&!heightCaution(z,4).isEmpty());
    z.image.bands=1;z.image.bandNames.clear();
    copy.layers.first().image.georeferenced=false;
    CHECK(taskInputs(copy,"terrain").first().layer.isNull());
    copy.layers.clear();
    Toolbox tools(copy);tools.resize(286,608);tools.show();
    QTest::qWait(30);
    for(auto& t:taskPaths()){
        child<QAbstractButton>(&tools,"path-"+t.id)->click();QTest::qWait(28);
        for(auto& step:t.steps)CHECK(child<QAbstractButton>(&tools,"action-"+step.id)->isVisible());
        if(t.id=="terrain"){
            bool canImport=false,sample=false;
            for(auto* b:tools.findChildren<QPushButton*>()){
                canImport|=b->property("sourceAction")=="@import";
                sample|=b->property("sourceAction")=="@sample";
            }
            CHECK(canImport&&sample);shot(&tools,"missing-dem");
        }
        tools.showGroup(0);QTest::qWait(25);
    }
    for(auto& g:toolCategories()){
        tools.showGroup(1);QTest::qWait(18);
        child<QAbstractButton>(&tools,"category-"+g.id)->click();QTest::qWait(22);
        for(auto& id:g.tools)CHECK(child<QAbstractButton>(&tools,"action-"+id)->isVisible());
    }
    tools.hide();
}

void treeTest(const QString& file){
    MainWindow w;w.resize(1366,768);w.show();w.start({file},false);ready(w);
    auto* pane=child<LayersPane>(&w);auto* filter=child<QLineEdit>(pane,"search");
    auto* tree=child<QTreeWidget>(pane,"layers");auto* tabs=child<QTabBar>(&w,"mapTabs");
    auto group=[&]{return tree->topLevelItem(0);};
    auto clickRow=[&](int n,Qt::KeyboardModifiers mods={},int x=100){
        auto* item=group()->child(n);CHECK(item);
        QRect r=tree->visualItemRect(item);CHECK(!r.isEmpty());
        QTest::mouseClick(tree->viewport(),Qt::LeftButton,mods,QPoint(r.left()+x,r.center().y()));
        QTest::qWait(50);
    };
    CHECK(pane->selectedIds().size()==1);
    clickRow(1);clickRow(2,Qt::ControlModifier);
    CHECK(pane->selectedIds().size()==2);
    shot(&w,"layer-multi");
    clickRow(1,Qt::AltModifier,16);ready(w);CHECK(!w.state().priorLayers.isEmpty());
    CHECK(w.state().layers.at(1).shown()&&w.state().layers.at(2).shown()&&!w.state().layers.at(4).shown());
    shot(&w,"solo");
    named(pane,"恢复原状")->click();ready(w);
    CHECK(w.state().layers.at(4).shown()&&!w.state().layers.last().shown()&&w.state().priorLayers.isEmpty());
    clickRow(1);clickRow(2,Qt::ControlModifier);
    group()->setExpanded(false);
    CHECK(pane->selectedIds().isEmpty());group()->setExpanded(true);
    clickRow(0);clickRow(2,Qt::ShiftModifier);
    CHECK(pane->selectedIds().size()==3);
    filter->setText("站点");QTest::qWait(35);
    CHECK(!tree->dragEnabled()&&pane->selectedIds().size()==1&&pane->selectedIds()[0]==w.state().layers.at(1).id);
    tabs->setCurrentIndex(1);ready(w);CHECK(filter->text().isEmpty());
    filter->setText("高程");
    tabs->setCurrentIndex(0);ready(w);CHECK(filter->text()=="站点"&&!tree->dragEnabled());
    filter->clear();QTest::qWait(40);CHECK(tree->dragEnabled());
    clickRow(2);
    auto openKey=[&](std::function<void(QDialog*)> op){
        inside([op](QDialog* d){CHECK(d->objectName()=="layerKey");op(d);},135);
        clickRow(2,{},39);QTest::qWait(180);ready(w);
        if(!problemSeen.isEmpty())fprintf(stderr,"%s\n",qPrintable(problemSeen));
        CHECK(problemSeen.isEmpty());
    };
    openKey([](QDialog* d){
        const auto* rows=child<QListWidget>(d,"legendList");
        CHECK(rows->count()==3&&rows->item(0)->data(Qt::UserRole).toInt()==0);
        shot(d,"key");d->reject();
    });
    CHECK(w.state().layers.at(2).selected.isEmpty());
    openKey([](QDialog* d){child<QPushButton>(d,"keySelect")->click();});
    CHECK(w.state().layers.at(2).selected.size()==1);
    openKey([](QDialog* d){
        child<QListWidget>(d,"legendList")->setCurrentRow(1);
        child<QPushButton>(d,"keyAppend")->click();
    });
    CHECK(w.state().layers.at(2).selected.size()==2);
    pane->command("clear");ready(w);
    clickRow(2,{},16);ready(w);CHECK(!w.state().layers.at(2).shown());
    openKey([](QDialog* d){
        CHECK(!child<QPushButton>(d,"keySelect")->isEnabled()&&!child<QPushButton>(d,"keyAppend")->isEnabled());
        shot(d,"key-hidden");d->reject();
    });
    const auto mapA=w.state().mapId;
    tabs->setCurrentIndex(1);ready(w);CHECK(filter->text()=="高程");filter->clear();
    w.map()->zoom(1.7);ready(w);
    auto moved=w.state().view;
    auto mapB=w.state().mapId;CHECK(mapA!=mapB);
    pane->command("undo");ready(w);
    CHECK(w.state().mapId==mapA&&w.state().layers.at(2).shown());
    tabs->setCurrentIndex(1);ready(w);CHECK(w.state().view==moved);
    pane->command("redo");ready(w);
    CHECK(w.state().mapId==mapA&&!w.state().layers.at(2).shown());
    tabs->setCurrentIndex(1);ready(w);CHECK(w.state().view==moved);
    const auto previousExtent=w.state().view;
    pane->manage("matchView",{},{},0);ready(w);
    CHECK(w.state().mapId==mapA&&w.map()->view().intersects(previousExtent));
    pane->command("undo");ready(w);CHECK(w.state().mapId==mapB&&w.state().view==moved);
    tabs->moveTab(1,0);ready(w);
    CHECK(w.state().mapId==mapB&&w.state().mapIndex==0&&tabs->tabData(0).toUuid()==mapB);
    pane->command("undo");ready(w);CHECK(w.state().mapId==mapB&&w.state().mapIndex==1);
    tabs->setCurrentIndex(0);ready(w);
    clickRow(0);clickRow(2,Qt::ControlModifier);
    inside([](QDialog* d){auto* input=qobject_cast<QInputDialog*>(d);CHECK(input);input->setTextValue("两层放一起");d->accept();});
    pane->manage("groupSelection",{},pane->selectedIds(),-1);ready(w);
    CHECK(problemSeen.isEmpty()&&w.state().groups.size()==4);
    int pos=-1;for(int n=0;n<tree->topLevelItemCount();++n)if(tree->topLevelItem(n)->text(0)=="两层放一起")pos=n;
    CHECK(pos>=0&&tree->topLevelItem(pos)->childCount()==2);
    pane->command("undo");ready(w);CHECK(tree->topLevelItemCount()==3);
    w.hide();
}

void windowTest(const QString& file){
    MainWindow w;w.resize(1366,768);w.show();w.start({file},false);
    auto* tabs=child<QTabBar>(&w,"mapTabs");auto* list=child<LayersPane>(&w);
    auto* tree=child<QTreeWidget>(list,"layers");
    auto* tools=child<Toolbox>(&w);auto* search=child<QLineEdit>(tools,"search");
    ready(w);shot(&w,"home");CHECK(tabs->count()==2&&tree->topLevelItemCount()==3);
    tools->showGroup(1);shot(&w,"categories");
    search->setText("每个区有多少学校");QTest::qWait(150);shot(&w,"search");
    CHECK(child<QAbstractButton>(tools,"action-count")->isVisible());
    auto* star=child<QToolButton>(child<QAbstractButton>(tools,"action-count"),"favorite");
    star->click();CHECK(QSettings().value("finder/pins").toStringList().contains("count"));
    search->clear();tools->showGroup(2);QTest::qWait(40);
    CHECK(child<QAbstractButton>(tools,"action-count")->isVisible());
    child<QToolButton>(child<QAbstractButton>(tools,"action-count"),"favorite")->click();
    CHECK(!QSettings().value("finder/pins").toStringList().contains("count"));
    tools->showGroup(0);QTest::qWait(40);
    child<QAbstractButton>(tools,"path-clip")->click();shot(&w,"guide");tools->showGroup(0);
    QTest::qWait(40);child<QAbstractButton>(tools,"path-route")->click();QTest::qWait(50);
    auto* pick=child<QFrame>(tools,"taskInputs")->findChild<QPushButton*>();CHECK(pick&&pick->property("requestId")=="network");
    const auto network=pick->property("layer").toUuid();CHECK(network==w.state().layers.at(6).id);
    pick->click();QTest::qWait(80);CHECK(w.state().active==network&&tree->topLevelItem(1)->isExpanded());
    shot(&w,"network");tools->showGroup(0);QTest::qWait(40);
    child<QAbstractButton>(tools,"path-terrain")->click();QTest::qWait(60);
    CHECK(child<QFrame>(tools,"taskInputs")->findChild<QPushButton*>()->property("layer").toUuid()==w.state().layers.last().id);
    const auto id=w.state().mapId;
    tabs->setCurrentIndex(1);ready(w);
    CHECK(w.state().mapIndex==1&&w.state().layers.size()==4);
    QTest::qWait(50);
    CHECK(child<QFrame>(tools,"taskInputs")->findChild<QPushButton*>()->property("layer").toUuid()==w.state().layers.last().id);
    shot(&w,"terrain-guide");tools->showGroup(0);
    shot(&w,"hills");tabs->setCurrentIndex(0);ready(w);CHECK(w.state().mapId==id);
    auto* root=tree->topLevelItem(0);CHECK(root->childCount()==4);
    auto center=tree->visualItemRect(root).center();
    QTest::mouseClick(tree->viewport(),Qt::LeftButton,{},QPoint(tree->visualItemRect(root).right()-15,center.y()));
    QTest::qWait(35);CHECK(!w.state().groups.at(0).visible&&!w.state().layers.at(1).shown());
    list->command("undo");ready(w);CHECK(w.state().layers.at(1).shown());
    inside([](QDialog* d){auto* input=qobject_cast<QInputDialog*>(d);CHECK(input);input->setTextValue("我的第二份底图");d->accept();});
    list->command("copyMap");ready(w);
    CHECK(problemSeen.isEmpty()&&tabs->count()==3&&w.state().mapName=="我的第二份底图");
    CHECK(w.state().mapId!=id);
    list->command("undo");ready(w);CHECK(tabs->count()==2&&w.state().mapId==id);
    list->command("redo");ready(w);CHECK(tabs->count()==3);
    list->command("undo");ready(w);
    w.resize(1040,680);ready(w);shot(&w,"compact");
    if(qEnvironmentVariableIsSet("MYGIS_STRESS")){
        QVector<Project> snapshots{w.state()};
        for(int i=0;i<20;++i){
            tabs->setCurrentIndex(i%2);
            auto& state=w.state();
            auto group=state.groups.at((i/2)%state.groups.size()).id;
            list->manage("toggleGroup",group,{},-1);
            snapshots.append(w.state());
        }
        for(int i=19;i>=0;--i){
            list->command("undo");
            for(int j=0;j<2;++j)CHECK(mapAt(w.state(),j).groups==mapAt(snapshots.at(i),j).groups);
        }
        tabs->setCurrentIndex(0);ready(w);
        const auto roundtrip=QFileInfo(file).absoluteDir().filePath("连续撤销.mygis");
        saveProject(w.state(),roundtrip);auto reloaded=readProject(roundtrip);
        for(int j=0;j<2;++j){
            const auto& original=mapAt(snapshots.first(),j);
            const auto& result=mapAt(reloaded,j);
            CHECK(result.groups==original.groups&&result.mapId==original.mapId);
            CHECK(result.printLayout==original.printLayout&&result.relief==original.relief);
            CHECK(result.layers.size()==original.layers.size());
            for(int k=0;k<result.layers.size();++k)
                CHECK(result.layers.at(k).id==original.layers.at(k).id&&result.layers.at(k).shown()==original.layers.at(k).shown());
        }
        puts("20 cross-map group changes undone, saved, reopened and compared.");
    }
    w.hide();
}
void run(QApplication& app){
    QTemporaryDir tmp;CHECK(tmp.isValid());
    Hidden monitor;app.installEventFilter(&monitor);
    QStandardPaths::setTestModeEnabled(true);QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,tmp.path());
    QSettings().setValue("results",tmp.path());
    QTimer watchdog;
    QObject::connect(&watchdog,&QTimer::timeout,qApp,[]{
        static QPointer<QDialog> previous;static int ticks=0;
        auto modal=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(previous!=modal){previous=modal;ticks=0;}
        if(modal&&++ticks>120){
            problemSeen="Timeout: "+modal->windowTitle();modal->reject();
        }
    });watchdog.start(200);
    verifyTools();
    if(!folder.isEmpty())writeGuideIndex();
    auto p=sampleProject(tmp.path());auto file=tmp.filePath("青屿湾 · 练习地图.mygis");
    saveProject(p,file);
    checkData(p);treeTest(file);windowTest(file);
    QWidget host;host.show();
    styleTest(&host,p);
    paletteTest(&host,p,tmp.filePath("调色.mygis"));
    layoutTest(&host,p,tmp.filePath("编辑版面.mygis"));
    terrain(&host,p,true);
    auto second=tmp.filePath("地形视图.mygis");saveProject(p,second);
    auto again=readProject(second);CHECK(again.relief==p.relief);
    CHECK(again.layers.last().rasterStyle.exaggeration==3.25);
    terrain(&host,again,false);
    CHECK(again.relief==p.relief);
}
}
int main(int argc,char** argv){
    QApplication app(argc,argv);
    app.setApplicationName("MYGIS-Studio-Test");app.setOrganizationName("MYGIS-Tests");
    app.setApplicationVersion(MYGIS_VERSION);folder=app.arguments().value(1);
    if(!folder.isEmpty())QDir().mkpath(folder);
    initializeGis();theme();
    try{run(app);puts("OK");return 0;}
    catch(const std::exception& e){fprintf(stderr,"%s\n%s\n",e.what(),qPrintable(problemSeen));return 1;}
}
