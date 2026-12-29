#include "check.h"
#include "core/demo.h"
#include "core/maps.h"
#include "core/project.h"
#include "map/relief.h"
#include "ui/catalog.h"
#include "ui/dialogs.h"
#include "ui/layers.h"
#include "ui/tool_finder.h"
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
        if(!dialog){problemSeen="Expected dialog";return;}
        try{
            if(auto* m=qobject_cast<QMessageBox*>(dialog))throw std::runtime_error(m->text().toStdString());
            action(dialog);
        }catch(const std::exception& e){problemSeen=QString::fromUtf8(e.what());dialog->reject();}
    });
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
        {"给河流周围画500米的圈","buffer"},{"把县界外的路切掉","clip"},{"Excel 坐标变点","@import"},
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
void windowTest(const QString& file){
    MainWindow w;w.resize(1366,768);w.show();w.start({file},false);
    auto* tabs=child<QTabBar>(&w,"mapTabs");auto* list=child<LayersPane>(&w);
    auto* tree=child<QTreeWidget>(list,"layers");
    auto* tools=child<Toolbox>(&w);auto* search=child<QLineEdit>(tools,"search");
    ready(w);shot(&w,"home");CHECK(tabs->count()==2&&tree->topLevelItemCount()==3);
    tools->showGroup(1);shot(&w,"categories");
    search->setText("每个区有多少学校");QTest::qWait(150);shot(&w,"search");
    CHECK(child<QAbstractButton>(tools,"action-count")->isVisible());
    search->clear();tools->showGroup(0);
    child<QAbstractButton>(tools,"path-clip")->click();shot(&w,"guide");tools->showGroup(0);
    const auto id=w.state().mapId;
    tabs->setCurrentIndex(1);ready(w);
    CHECK(w.state().mapIndex==1&&w.state().layers.size()==4);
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
    auto p=sampleProject(tmp.path());auto file=tmp.filePath("青屿湾 · 练习地图.mygis");
    saveProject(p,file);
    windowTest(file);
    QWidget host;host.show();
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
    app.setApplicationVersion("2.1.0");folder=app.arguments().value(1);
    if(!folder.isEmpty())QDir().mkpath(folder);
    initializeGis();theme();
    try{run(app);puts("OK");return 0;}
    catch(const std::exception& e){fprintf(stderr,"%s\n%s\n",e.what(),qPrintable(problemSeen));return 1;}
}
