#include "check.h"
#include "core/demo.h"
#include "core/vector_io.h"
#include "core/edit.h"
#include "analysis/registration.h"
#include "analysis/raster.h"
#include "core/project.h"
#include "ui/window.h"
#include "ui/layers.h"
#include "ui/attributes.h"
#include "ui/tool_dialog.h"
#include "ui/catalog.h"
#include "ui/dialogs.h"
#include "ui/widgets.h"
#include <QApplication>
#include <QDoubleSpinBox>
#include <QMessageBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QTableView>
#include <QTableWidget>
#include <QInputDialog>
#include <QAbstractButton>
#include <QListWidget>
#include <QPushButton>
#include <QShortcut>
#include <QSlider>
#include <QCheckBox>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QElapsedTimer>
#include <QtTest/QTest>

using namespace mygis;
using namespace fixture;
namespace {
QString captureFolder;
QString failure;
class Monitor:public QObject {
public:
    bool eventFilter(QObject* receiver,QEvent* e) override {
        if(e->type()==QEvent::Polish && receiver->isWidgetType()) {
            auto* w=static_cast<QWidget*>(receiver);
            if(w->isWindow())w->setAttribute(Qt::WA_DontShowOnScreen);
        }
        return false;
    }
};
template<class W>
W* need(W* w){CHECK(w);return w;}
void wait(Canvas* map) {
    CHECK(QTest::qWaitFor([&]{return map->idle();},12000));
    QTest::qWait(18);
    CHECK(map->currentFrame().errors.isEmpty());
}
void capture(QWidget* widget,QString name) {
    if(captureFolder.isEmpty())return;
    // Completed raster operations briefly display the full output path. Wait
    // until that message disappears before saving any map for documentation.
    if(auto* notice=widget->findChild<QLabel*>("notice");
       notice&&notice->isVisible()&&
       (notice->text().contains(":/")||notice->text().contains(":\\"))){
        CHECK(QTest::qWaitFor([notice]{return !notice->isVisible();},10000));
    }
    CHECK(widget->grab().save(captureFolder+"/"+name+".png"));
}
QAbstractButton* byText(QWidget* parent,const QString& label) {
    for(auto* b:parent->findChildren<QAbstractButton*>())if(b->text()==label)return b;
    return nullptr;
}
void click(QWidget* parent,const QString& label) {
    need(byText(parent,label))->click();
}
void plan(QString state,QString button={},int ms=100) {
    QTimer::singleShot(ms,qApp,[state,button] {
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog) {failure="missing dialog: "+state;return;}
        try {
            capture(dialog,state);
            if(button.isEmpty())dialog->reject();else click(dialog,button);
        }catch(const std::exception& e){failure=QString::fromUtf8(e.what());dialog->reject();}
    });
}
const Layer& selectedLayer(const MainWindow& window) {return requireLayer(window.state(),window.state().active);}
void checkExport(QWidget* parent,const Project& project,const QDir& folder) {
    auto layer=requireLayer(project,project.active);
    CHECK(layer.data.features.size()==34);
    layer.selected={1,8,20};
    for(bool multi:{false,true}){
        auto output=folder.filePath(multi?"综合数据.gpkg":"公交站选择.csv");
        QTimer::singleShot(120,qApp,[multi,output]{
            auto* dlg=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dlg){failure="missing vector export dialog";return;}
            try {
                auto* table=need(dlg->findChild<QTableWidget*>("exportFields"));
                auto* path=need(dlg->findChild<QLineEdit*>("exportPath"));
                if(!multi){
                    CHECK(need(dlg->findChild<QCheckBox*>("exportSelected"))->isChecked());
                    auto* format=need(dlg->findChild<QComboBox*>("exportFormat"));
                    choose(format,"shp");
                    table->item(2,2)->setText("站点日均客流");
                    CHECK(table->item(2,4)->text().toUtf8().size()<=10);
                    table->item(1,0)->setCheckState(Qt::Unchecked);
                    table->item(2,3)->setCheckState(Qt::Checked);
                    path->setText("D:\\地图成果\\公交站点_选中.shp");
                    QTest::qWait(30);capture(dlg,"vector-export");
                    choose(format,"xy");
                    CHECK(path->text().endsWith(".csv"));
                }else {
                    click(dlg,"清空");CHECK(!byText(dlg,"导出并核对")->isEnabled());
                    click(dlg,"全选");CHECK(table->rowCount()==11);
                    path->setText("D:\\地图成果\\青屿湾.gpkg");QTest::qWait(30);
                    capture(dlg,"multi-export");
                }
                path->setText(output);
                click(dlg,"导出并核对");
            }catch(const std::exception& e){failure=QString::fromUtf8(e.what());dlg->reject();}
        });
        auto saved=vectorExportDialog(parent,project,multi?nullptr:&layer);
        CHECK(failure.isEmpty()&&!saved.isEmpty()&&QFileInfo(saved).exists());
        if(multi)CHECK(vectorLayers(saved).size()==11);
        else {
            plan("csv-reimport","添加到地图",350);
            auto reloaded=importTable(parent,project,saved);
            CHECK(reloaded.data.features.size()==3&&sameCrs(reloaded.crs(),layer.crs()));
            CHECK(reloaded.data.fields[3].type==OFTString);
            CHECK(reloaded.data.features[0].geom->Distance(layer.data.features[1].geom.get())<.001);
        }
    }
}

void checkProfile(QWidget* parent,const Project& project){
    QTimer::singleShot(100,qApp,[]{
        auto* dlg=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dlg){failure="missing profile";return;}
        try {
            auto* map=need(dlg->findChild<Canvas*>("profileMap"));
            wait(map);const auto xy=map->rect().center();
            QTest::mouseClick(map,Qt::LeftButton,{},xy+QPoint(-120,63));
            QTest::mouseClick(map,Qt::LeftButton,{},xy+QPoint(-26,-52));
            QTest::mouseClick(map,Qt::LeftButton,{},xy+QPoint(128,28));
            QTest::keyClick(map,Qt::Key_Return);
            auto* button=need(byText(dlg,"采样点添加到地图"));CHECK(button->isEnabled());
            auto* step=need(dlg->findChild<QDoubleSpinBox*>("profileStep"));
            step->setValue(20);CHECK(!button->isEnabled());
            click(dlg,"生成剖面");CHECK(button->isEnabled());
            auto* plot=need(dlg->findChild<QWidget*>("profilePlot"));
            QTest::mouseMove(plot,plot->rect().center());QTest::qWait(50);
            capture(dlg,"profile");
            button->click();
        }catch(const std::exception& e){failure=QString::fromUtf8(e.what());dlg->reject();}
    });
    auto output=profileDialog(parent,project);
    CHECK(failure.isEmpty()&&output&&output->embedded&&output->data.fields.size()==5&&output->data.features.size()>15);
}
void checkRegistration(QWidget* parent,Project project,const QDir& dir) {
    auto original=project.layers[project.layers.size()-2].image;
    project.view=original.bounds;
    auto path=dir.filePath("未配准的航片.png");
    auto bitmap=renderRaster(original,{},original.crs,original.bounds,{320,320});
    CHECK(bitmap.save(path));auto jpeg=openLayer(path,true);CHECK(!jpeg.image.georeferenced);
    QString target=dir.filePath("航片配准.tif");
    QTimer::singleShot(80,qApp,[&,target]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog){failure="missing registration dialog";return;}
        try {
            auto* from=need(dialog->findChild<Canvas*>("registrationSource"));
            auto* to=need(dialog->findChild<Canvas*>("registrationMap"));
            auto* table=need(dialog->findChild<QTableWidget*>("tiePoints"));
            auto* crs=need(dialog->findChild<QComboBox*>("registrationCRS"));
            auto* output=need(dialog->findChild<QLineEdit*>("registrationPath"));
            setReferenceCode(crs,"4326");
            wait(from);wait(to);
            auto tx=toScreen(from->view(),from->size());
            auto ref=toScreen(to->view(),to->size());
            auto bounds=original.bounds;
            for(QPointF p:QList<QPointF>{{47,63},{255,61},{238,210},{57,205},{162,154}}){
                auto reference=bounds.topLeft()+p*(bounds.width()/320.);
                QTest::mouseClick(from,Qt::LeftButton,{},tx.map(p).toPoint());
                QTest::mouseClick(to,Qt::LeftButton,{},ref.map(reference).toPoint());
            }
            CHECK(table->rowCount()==5&&!crs->isEnabled());
            table->item(4,4)->setCheckState(Qt::Checked);
            CHECK(need(dialog->findChild<QLabel*>("registrationSummary"))->text().contains("1 个检查点"));
            auto* run=need(byText(dialog,"生成配准影像"));
            CHECK(run->isEnabled());
            output->setText("航片配准.tif");capture(dialog,"registration");output->setText(target);
            run->click();
        }catch(const std::exception& e){failure=e.what();dialog->done(0);}
    });
    QString summary;
    auto registered=registrationDialog(parent,project,jpeg,summary);
    CHECK(failure.isEmpty()&&registered.raster&&sameCrs(registered.crs(),"4326"));
    auto points=readRegistration(target+".points.json",{320,320});
    auto fit=fitRegistration(points);CHECK(fit.checks==1&&fit.maximum<2.);
    auto actual=Transform("4326",project.crs)(fit.map({160,160}));
    CHECK((actual-original.bounds.center()).manhattanLength()<original.bounds.width()*.006);
}
void checkMainWindow(MainWindow& win,const QString& file) {
    win.resize(1440,900);win.show();win.start({file},false);
    auto* map=win.map();wait(map);capture(&win,"window");
    CHECK(!map->currentFrame().image.isNull());
    auto* layerList=need(win.findChild<LayersPane*>());
    auto* tools=need(win.findChild<Toolbox*>());
    int layerCount=int(win.state().layers.size());CHECK(layerCount>=10);
    win.resize(1040,680);wait(map);capture(&win,"small");
    CHECK(win.width()<=1040);CHECK(map->width()>=300);
    win.resize(1366,768);wait(map);capture(&win,"laptop");
    auto world=vertices(selectedLayer(win).data.features.first().geom).first();
    auto location=toScreen(map->view(),map->size()).map(world).toPoint();
    CHECK(map->rect().contains(location));
    QTest::mouseClick(map,Qt::LeftButton,{},location);
    wait(map);capture(&win,"identify");CHECK(selectedLayer(win).selected==QSet<int>{0});
    auto* values=need(win.findChild<QTableWidget*>("inspectorValues"));
    CHECK(values->rowCount()>=5&&values->columnCount()==2);
    for(int i=0;i<values->rowCount();++i){
        auto name=values->visualItemRect(values->item(i,0));
        auto value=values->visualItemRect(values->item(i,1));
        CHECK(name.width()>70&&value.width()>100&&name.right()<value.left());
    }
    QTest::keyClick(map,Qt::Key_Escape);layerList->command("clear");
    click(&win,"框选");CHECK(map->currentMode()==Mode::Select);
    QTest::mousePress(map,Qt::LeftButton,{},location-QPoint(16,15));
    QTest::mouseRelease(map,Qt::LeftButton,{},location+QPoint(16,15));
    CHECK(selectedLayer(win).selected.contains(0));
    click(&win,"识别");layerList->command("clear");
    auto& before=selectedLayer(win);
    const int n=int(before.data.features.size());
    click(&win,"属性表");QTest::qWait(75);
    auto* table=need(win.findChild<QTableView*>("attributes"));
    CHECK(table->isVisible()&&table->model()->rowCount()==n);
    auto* filter=need(win.findChild<QLineEdit*>("attributeFilter"));
    auto* field=need(win.findChild<QComboBox*>("attributeField"));
    auto* op=need(win.findChild<QComboBox*>("attributeOperator"));
    int type=field->findText("日客流");CHECK(type>0);
    field->setCurrentIndex(type);op->setCurrentIndex(4);filter->setText("1700");
    auto* model=table->model();table->sortByColumn(type,Qt::DescendingOrder);
    CHECK(model->rowCount()>0 && model->rowCount()<n);
    double prev=1e20;
    for(int i=0;i<model->rowCount();++i) {
        auto v=model->index(i,type).data(Qt::UserRole).toDouble();
        CHECK(v>1700 && v<=prev);prev=v;
    }
    click(&win,"选择结果");wait(map);
    CHECK(selectedLayer(win).selected.size()==model->rowCount());
    capture(&win,"attributes");
    QTimer::singleShot(120,qApp,[]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog){failure="missing selection";return;}
        try{
            auto* scope=need(dialog->findChild<QCheckBox*>("visibleOnly"));
            CHECK(scope->isChecked()&&scope->text().contains("19"));
            auto* col=need(dialog->findChild<QComboBox*>("conditionField"));
            auto* compare=need(dialog->findChild<QComboBox*>("conditionOp"));
            auto* value=need(dialog->findChild<QComboBox*>("conditionValue"));
            col->setCurrentText("日客流");compare->setCurrentText("大于");value->setEditText("1700");
            click(dialog,"添加条件");QTest::qWait(30);
            auto* second=dialog->findChildren<QComboBox*>("conditionField").last();
            second->setCurrentText("换乘");
            dialog->findChildren<QComboBox*>("conditionOp").last()->setCurrentText("等于");
            dialog->findChildren<QComboBox*>("conditionValue").last()->setEditText("是");
            auto* apply=need(byText(dialog,"应用选择"));
            CHECK(!apply->isEnabled());click(dialog,"预览匹配");
            CHECK(apply->isEnabled());
            auto* result=need(dialog->findChild<QTableWidget*>("selectionPreview"));
            CHECK(result->rowCount()==2);
            auto* mode=need(dialog->findChild<QComboBox*>("selectionMode"));
            mode->setCurrentIndex(1);CHECK(result->rowCount()==19);
            mode->setCurrentIndex(2);CHECK(result->rowCount()==17);
            mode->setCurrentIndex(3);CHECK(result->rowCount()==2);
            value->setEditText("0");CHECK(!apply->isEnabled()&&result->rowCount()==0);
            value->setEditText("1700");click(dialog,"预览匹配");
            capture(dialog,"query-attributes");apply->click();
        }catch(const std::exception& e){failure=e.what();dialog->reject();}
    });
    layerList->command("query");
    CHECK(failure.isEmpty()&&selectedLayer(win).selected.size()==2);
    QTimer::singleShot(120,qApp,[]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog){failure="missing spatial selection";return;}
        try{
            auto* ref=need(dialog->findChild<QComboBox*>("referenceLayer"));
            auto* choice=need(dialog->findChild<QComboBox*>("spatialRelation"));
            auto index=ref->findText("城市地块",Qt::MatchStartsWith);CHECK(index>=0);ref->setCurrentIndex(index);
            choice->setCurrentIndex(choice->findData("nearby"));
            click(dialog,"预览匹配");
            CHECK(need(dialog->findChild<QTableWidget*>("selectionPreview"))->rowCount()==19);
            capture(dialog,"query-location");click(dialog,"取消");
        }catch(const std::exception& e){failure=e.what();dialog->reject();}
    });
    layerList->command("queryLocation");CHECK(failure.isEmpty()&&selectedLayer(win).selected.size()==2);
    filter->setText("x");CHECK(!need(byText(&win,"选择结果"))->isEnabled());
    filter->setText("1700");click(&win,"选择结果");wait(map);
    CHECK(selectedLayer(win).selected.size()==19);
    const int originalRow=model->index(0,0).data().toInt()-1;
    const auto fid=selectedLayer(win).data.features.at(originalRow).fid;
    const auto name=selectedLayer(win).data.features.at(originalRow).values.first().toString();
    table->selectRow(0);
    CHECK(selectedLayer(win).selected==QSet<int>{originalRow});
    plan("delete-confirm","删除");
    layerList->command("delete");
    CHECK(selectedLayer(win).data.features.size()==n-1);
    CHECK(failure.isEmpty());
    layerList->command("undo");QTest::qWait(35);
    CHECK(selectedLayer(win).data.features.size()==n);
    auto idx=model->index(0,1);
    CHECK(idx.data().toString()==name);
    CHECK(model->setData(idx,"已编辑站点"));QTest::qWait(55);
    CHECK(selectedLayer(win).data.features.at(originalRow).fid==fid);
    CHECK(selectedLayer(win).data.features.at(originalRow).values.first().toString()=="已编辑站点");
    for(int i=0;i<n;++i)if(i!=originalRow)CHECK(selectedLayer(win).data.features.at(i).values.first().toString()!="已编辑站点");
    layerList->command("undo");QTest::qWait(45);
    CHECK(selectedLayer(win).data.features.at(originalRow).values.first().toString()==name);
    layerList->command("clear");click(&win,"属性表");wait(map);
    auto activeId=selectedLayer(win).id;
    auto savedLayers=win.state().layers.size();
    plan("tool-farther","运行并添加");
    tools->open("farther");wait(map);
    CHECK(failure.isEmpty() && win.state().layers.size()==savedLayers+1);
    CHECK(!selectedLayer(win).raster&&!selectedLayer(win).data.features.isEmpty());
    CHECK(win.state().history.size()==1);
    capture(&win,"result");
    layerList->command("undo");CHECK(win.state().active==activeId);
    layerList->command("redo");CHECK(win.state().layers.size()==savedLayers+1);
    layerList->command("undo");
    plan("tool-route","到地图选起终点");
    tools->open("route");wait(map);
    CHECK(map->currentMode()==Mode::Route);
    const auto& layers=win.state().layers;
    auto road=std::find_if(layers.begin(),layers.end(),[](const Layer& r){return r.name=="城市道路";});
    CHECK(road!=layers.end());
    const auto tx=toScreen(map->view(),map->size());
    QVector<QPoint> samples;
    for(const auto& f:road->data.features) {
        auto path=vertices(f.geom);
        for(auto xy:path) {
            auto screen=tx.map(xy).toPoint();
            if(map->rect().adjusted(70,70,-70,-70).contains(screen) &&
               (samples.isEmpty()||(samples.first()-screen).manhattanLength()>160))samples<<screen;
        }
        if(samples.size()>1)break;
    }
    CHECK(samples.size()>1);
    QTest::mouseClick(map,Qt::LeftButton,{},samples.first());
    QTest::mouseClick(map,Qt::LeftButton,{},samples.last());wait(map);
    CHECK(failure.isEmpty()&&win.state().layers.size()==savedLayers+2);
    CHECK(selectedLayer(win).name.startsWith("最短路径"));
    capture(&win,"result-route");
    layerList->command("undo");wait(map);
    CHECK(win.state().active==activeId);
    QTimer::singleShot(100,qApp,[]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog){failure="missing service";return;}
        try{
            auto* sites=need(dialog->findChild<QComboBox*>("serviceSites"));
            auto* places=need(dialog->findChild<QComboBox*>("serviceTargets"));
            CHECK(sites->currentText().startsWith("公交站点"));
            int index=places->findText("城市地块",Qt::MatchStartsWith);CHECK(index>0);places->setCurrentIndex(index);
            CHECK(need(dialog->findChild<QDoubleSpinBox*>("serviceBudget"))->value()==500.);
            QTest::qWait(20);capture(dialog,"tool-service");click(dialog,"计算可达范围");
        }catch(const std::exception& e){failure=e.what();dialog->reject();}
    });
    tools->open("service");wait(map);
    CHECK(failure.isEmpty()&&win.state().layers.size()==savedLayers+3);
    CHECK(selectedLayer(win).name.startsWith("路网可达")&&selectedLayer(win).data.features.size()>10);
    CHECK(win.state().layers[1].data.features.size()==810&&win.state().history.last().contains("149 / 810"));
    capture(&win,"result-service");
    layerList->command("undo");wait(map);CHECK(win.state().active==activeId);
    for(auto spectralOp:QStringList{"pca","kmeans"}) {
        plan("tool-"+spectralOp,"运行并添加");
        tools->open(spectralOp);wait(map);
        CHECK(failure.isEmpty()&&selectedLayer(win).raster);
        CHECK(selectedLayer(win).image.analysis.value("method").toString()==spectralOp);
        capture(&win,"result-"+spectralOp);
        plan("report-"+spectralOp,{},380);layerList->command("info");
        if(spectralOp=="kmeans"){
            plan("tool-polygonize","运行并添加");tools->open("polygonize");wait(map);
            CHECK(failure.isEmpty()&&!selectedLayer(win).raster&&selectedLayer(win).symbol.categories.size()>1);
            capture(&win,"result-polygonize");layerList->command("undo");wait(map);
        }
        layerList->command("undo");wait(map);
        CHECK(win.state().active==activeId);
    }
    plan("tool-ndvi","运行并添加");
    tools->open("ndvi");wait(map);
    CHECK(failure.isEmpty() && selectedLayer(win).raster);
    CHECK(selectedLayer(win).image.bands==1&&selectedLayer(win).image.type=="Float32");
    capture(&win,"result-ndvi");
    QTimer::singleShot(120,qApp,[]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog){failure="no comparison widget";return;}
        try{
            auto* view=need(dialog->findChild<Canvas*>("swipeCanvas"));
            auto* second=need(dialog->findChild<Canvas*>("secondFrame"));
            auto* slider=need(dialog->findChild<QSlider*>("comparisonDivider"));
            auto* mode=need(dialog->findChild<QComboBox*>("comparisonMode"));
            wait(view);wait(second);
            CHECK(view->currentFrame().view==second->currentFrame().view);
            CHECK(view->currentFrame().image!=second->currentFrame().image);
            auto p=view->rect().center();
            QTest::mousePress(view,Qt::LeftButton,{},p);
            QTest::mouseRelease(view,Qt::LeftButton,{},p-QPoint(110,0));
            CHECK(slider->value()<470);
            click(dialog,"交换");wait(view);wait(second);
            QTest::mouseClick(view,Qt::LeftButton,{},p+QPoint(33,41));QTest::qWait(80);
            auto* samples=need(dialog->findChild<QLineEdit*>("comparisonSamples"));
            CHECK(samples->isVisible()&&samples->text().contains("B4")&&samples->text().count("B1")==2);
            wait(view);wait(second);capture(dialog,"compare");
            mode->setCurrentIndex(1);slider->setValue(640);capture(dialog,"compare-h");
            mode->setCurrentIndex(2);slider->setValue(400);capture(dialog,"blend");
            click(dialog,"清除取样");click(dialog,"重叠范围");
            wait(view);wait(second);CHECK(view->currentFrame().view==second->currentFrame().view);
            click(dialog,"完成");
        }catch(const std::exception& e){failure=e.what();dialog->reject();}
    });
    tools->open("compare");CHECK(failure.isEmpty());
    auto sourceId=selectedLayer(win).id;
    layerList->command("duplicate");CHECK(selectedLayer(win).id!=sourceId);
    layerList->command("undo");CHECK(selectedLayer(win).id==sourceId);
    plan("stats",{},450);layerList->command("table");
    plan("style-raster",{},500);layerList->command("style");
    plan("info");layerList->command("info");
    layerList->command("undo");wait(map);
    auto blocks=std::find_if(win.state().layers.cbegin(),win.state().layers.cend(),[](const Layer& layer){return layer.name=="城市地块";});
    CHECK(blocks!=win.state().layers.cend());layerList->activate(blocks->id);
    plan("field-calculator","计算并添加",270);tools->open("calc");wait(map);
    CHECK(failure.isEmpty() && selectedLayer(win).data.fields.size()==5);
    CHECK(selectedLayer(win).data.fields.last().name.startsWith("人口密度"));
    CHECK(selectedLayer(win).data.features.first().values.last().isValid());
    capture(&win,"result-calculator");
    QTimer::singleShot(120,qApp,[]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog){failure="missing summary";return;}
        try {
            need(dialog->findChild<QComboBox*>("sourceField"))->setCurrentText("绿地率");
            need(dialog->findChild<QComboBox*>("groupField"))->setCurrentText("用地");
            capture(dialog,"field-summary");
            plan("result-summary","关闭",330);
            click(dialog,"查看统计");dialog->reject();
        }catch(const std::exception& e){failure=e.what();dialog->reject();}
    });
    tools->open("summary");CHECK(failure.isEmpty());
    layerList->command("undo");wait(map);CHECK(selectedLayer(win).data.fields.size()==4);
    QTimer::singleShot(110,qApp,[]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog){failure="missing field join";return;}
        try {
            need(dialog->findChild<QComboBox*>("lookupTable"))->setCurrentText("城市地块");
            capture(dialog,"field-match");
            plan("result-match","添加连接字段",310);
            click(dialog,"核对匹配");
            if(dialog->isVisible())dialog->reject();
        }catch(const std::exception& e){failure=e.what();dialog->reject();}
    });
    tools->open("match");wait(map);
    CHECK(failure.isEmpty()&&selectedLayer(win).data.fields.size()==7);
    CHECK(selectedLayer(win).data.features[3].values[1]==selectedLayer(win).data.features[3].values[4]);
    layerList->command("undo");wait(map);
    CHECK(selectedLayer(win).data.fields.size()==4);
    if(table->isVisible())click(&win,"属性表");
    plan("style-vector",{},450);layerList->command("style");
    plan("help");layerList->command("help");
    auto top=[](const QString& query){
        auto results=matchingTools(query);
        return results.isEmpty()?QString{}:results.first()->id;
    };
    CHECK(top("量地")=="@area"&&top("测距")=="@distance"&&top("定义投影")=="@assign");
    CHECK(top("栅格 投影")=="rproject"&&top("ENVI 转换")=="convert"&&top("ＤｉｊｋＳＴＲＡ")=="route");
    CHECK(top("KML")=="@export" &&top("导入表格")=="@import");
    CHECK(top("采样点提取")=="sample"&&top("练习地图")=="@sample");
    QTimer::singleShot(100,qApp,[]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog){failure="missing help";return;}
        try {
            auto* query=need(dialog->findChild<QLineEdit*>("guideQuery"));
            auto* items=need(dialog->findChild<QListWidget*>("guidePages"));
            auto* open=need(dialog->findChild<QPushButton*>("primary"));
            CHECK(items->count()>=catalog().size()+16);
            query->setText("第一张打印地图");
            CHECK(items->count()>=1&&open->isVisible()&&open->text().contains("地图排版"));
            capture(dialog,"help-first-map");
            query->setText("立体地形与晕渲");
            CHECK(items->count()>=1&&open->isVisible()&&open->text().contains("立体地形"));
            query->setText("a404-nohits");CHECK(items->count()==0&&open->isHidden());
            query->setText("途经点 路网");QTest::qWait(15);
            CHECK(items->count()>=1 && open->text().contains("最短路径"));
            capture(dialog,"help-route");
            query->setText("量地");CHECK(open->isVisible()&&open->text().contains("测面积"));
            open->click();
        }catch(const std::exception& e){failure=e.what();dialog->reject();}
    });
    layerList->command("help");CHECK(failure.isEmpty()&&map->currentMode()==Mode::Area);
    auto* quick=need(tools->findChild<QLineEdit*>("search"));
    quick->setText("测距");QTest::keyClick(quick,Qt::Key_Return);
    CHECK(map->currentMode()==Mode::Distance);click(&win,"识别");
    quick->setText("坐标系");QTest::qWait(30);capture(&win,"search-tools");quick->clear();
    plan("print",{},680);layerList->command("layout");
    plan("batch");layerList->command("batch");
    plan("history");layerList->command("history");
    QTimer::singleShot(90,qApp,[file]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog){failure="missing packaging dialog";return;}
        try {
            need(dialog->findChild<QLineEdit*>("packageParent"))->setText(QFileInfo(file).absolutePath());
            need(dialog->findChild<QLineEdit*>("packageName"))->setText("移动工程");
            need(dialog->findChild<QCheckBox*>("openPackage"))->setChecked(false);
            capture(dialog,"share");click(dialog,"开始打包");
        }catch(const std::exception& e){failure=e.what();dialog->reject();}
    });
    layerList->command("pack");
    CHECK(failure.isEmpty());
    auto share=readProject(QFileInfo(file).absoluteDir().filePath("移动工程/移动工程.mygis"));
    CHECK(share.layers.size()==layerCount &&share.sourceWarnings.isEmpty());
    plan("convert");tools->open("convert");
    QTimer::singleShot(100,qApp,[] {
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog){failure="missing coordinates";return;}
        try {
            auto* from=need(dialog->findChild<QComboBox*>("inputCRS"));
            auto* to=need(dialog->findChild<QComboBox*>("outputCRS"));
            setReferenceCode(from,"4490");
            setReferenceCode(to,"4547");
            need(dialog->findChild<QLineEdit*>("inputX"))->setText("114°00′00″E");
            need(dialog->findChild<QLineEdit*>("inputY"))->setText("30");
            click(dialog,"换算");
            CHECK(need(dialog->findChild<QLabel*>("coordinatesResult"))->text().contains("500000.0000"));
            capture(dialog,"coordinates");
            QTimer::singleShot(150,qApp,[] {
                auto* search=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if(!search){failure="missing CRS browser";return;}
                try{
                    auto* q=need(search->findChild<QLineEdit*>("referenceSearch"));q->setText("CGCS2000 三度带 114");
                    capture(search,"crs");search->reject();
                }catch(const std::exception& e){failure=e.what();search->reject();}
            });
            click(dialog,"查找");
            click(dialog,"反向换算");
            CHECK(targetReference(from)=="4547"&&targetReference(to)=="4490");
            click(dialog,"定位并标点");
        }catch(const std::exception& e){failure=e.what();dialog->reject();}
    });
    tools->open("coordinates");wait(map);
    CHECK(failure.isEmpty() && selectedLayer(win).name.startsWith("坐标定位"));
    layerList->command("undo");wait(map);
    CHECK(failure.isEmpty());
    layerList->activate(activeId);
    win.resize(1440,900);wait(map);
    layerList->command("append");CHECK(map->currentMode()==Mode::Point);
    QTest::mouseClick(map,Qt::LeftButton,{},map->rect().center());wait(map);
    CHECK(selectedLayer(win).data.features.size()==n+1);
    layerList->command("vertex");CHECK(map->currentMode()==Mode::Vertex);
    auto from=map->rect().center(),to=from+QPoint(46,12);
    QTest::mousePress(map,Qt::LeftButton,{},from);
    QTest::mouseRelease(map,Qt::LeftButton,{},to);wait(map);
    auto moved=vertices(selectedLayer(win).data.features.last().geom).first();
    CHECK((toScreen(map->view(),map->size()).map(moved)-QPointF(to)).manhattanLength()<.1);
    QTest::keyClick(map,Qt::Key_Escape);
    layerList->command("undo");layerList->command("undo");
    CHECK(selectedLayer(win).data.features.size()==n);
    wait(map);
    layerList->command("append");
    auto* snapping=need(map->findChild<QComboBox*>("snapMode"));
    CHECK(snapping->isVisible());snapping->setCurrentIndex(1);
    const auto firstStop=vertices(selectedLayer(win).data.features.first().geom).first();
    const auto stopTarget=toScreen(map->view(),map->size()).map(firstStop).toPoint()+QPoint(4,3);
    CHECK(map->rect().contains(stopTarget));
    QMouseEvent hover(QEvent::MouseMove,QPointF(stopTarget),QPointF(map->mapToGlobal(stopTarget)),Qt::NoButton,Qt::NoButton,{});
    QApplication::sendEvent(map,&hover);
    capture(&win,"snap");
    QTest::mouseClick(map,Qt::LeftButton,{},stopTarget);wait(map);
    CHECK(vertices(selectedLayer(win).data.features.last().geom).first()==firstStop);
    snapping->setCurrentIndex(0);QTest::keyClick(map,Qt::Key_Escape);layerList->command("undo");wait(map);
    plan("new-line","开始绘制");
    layerList->command("line");wait(map);CHECK(map->currentMode()==Mode::Line);
    auto start=from-QPoint(144,70);auto end=from+QPoint(144,70);
    QTest::mouseClick(map,Qt::LeftButton,{},start);QTest::mouseClick(map,Qt::LeftButton,{},end);
    QTest::keyClick(map,Qt::Key_Return);wait(map);
    auto countVertices=[&]{return vertices(selectedLayer(win).data.features.first().geom).size();};
    CHECK(countVertices()==2);layerList->command("vertex");
    QTest::mouseDClick(map,Qt::LeftButton,{},from);wait(map);
    CHECK(countVertices()==3);
    QTest::mousePress(map,Qt::LeftButton,{},from);
    auto newPoint=from+QPoint(-30,58);
    QTest::mouseRelease(map,Qt::LeftButton,{},newPoint);wait(map);capture(&win,"edit-line");
    QTest::mouseClick(map,Qt::RightButton,{},newPoint);wait(map);CHECK(countVertices()==2);
    layerList->command("undo");wait(map);CHECK(countVertices()==3);
    QTest::keyClick(map,Qt::Key_Escape);
    for(int i=0;i<4;++i)layerList->command("undo");
    wait(map);
    CHECK(selectedLayer(win).data.features.size()==n);
    click(&win,"测距");QTest::mouseClick(map,Qt::LeftButton,{},from);QTest::mouseClick(map,Qt::LeftButton,{},to);
    QTest::keyClick(map,Qt::Key_Return);capture(&win,"ruler");
    auto* units=need(map->findChild<QComboBox*>("measureUnit"));
    CHECK(units->isVisible()&&units->count()==4);
    units->setCurrentIndex(1);
    CHECK(need(map->findChild<QLabel*>("measureResult"))->text().contains("千米"));
    QTest::keyClick(map,Qt::Key_Escape);
    click(&win,"测面");
    for(auto point:{from,from+QPoint(135,0),from+QPoint(130,95),from+QPoint(-12,100)})
        QTest::mouseClick(map,Qt::LeftButton,{},point);
    QTest::keyClick(map,Qt::Key_Return);units->setCurrentIndex(2);QTest::qWait(60);
    CHECK(units->currentText()=="亩");capture(&win,"measure-area");
    click(map,"存为图层");wait(map);
    auto& area=selectedLayer(win).data;
    CHECK(area.features.size()==1&&area.fields.size()==4);
    CHECK(std::abs(area.features[0].values[1].toDouble()*.0015-area.features[0].values[3].toDouble())<1e-6);
    layerList->command("undo");wait(map);
    layerList->command("new");wait(map);CHECK(win.state().layers.isEmpty());capture(&win,"empty");
    win.close();
}
void verifyParameters(QWidget* host,Project project) {
    for(const QString& id:{"idw","density"}){
        ToolDialog surface(host,project,id);
        auto* field=need(surface.findChild<QComboBox*>("surfaceField"));
        CHECK(field->count()>0);
        if(id=="idw")CHECK(field->currentData().toInt()>=0);
        else CHECK(field->currentData().toInt()==-1);
        auto* estimate=need(surface.findChild<QPushButton*>("estimateSurface"));
        estimate->click();
        CHECK(!need(surface.findChild<QLabel*>("surfaceEstimate"))->text().isEmpty());
        plan("tool-"+id,"运行并添加");CHECK(surface.exec());
        auto output=execute(project,surface.request).layer;
        CHECK(output.raster&&output.image.analysis.value("method")==id);
        if(id=="density")CHECK(output.rasterStyle.hideZero&&output.rasterStyle.ramp=="thermal");
    }
    ToolDialog shading(host,project,"hillshade");
    plan("tool-shading","运行并添加");
    CHECK(shading.exec()&&shading.request.raster.azimuth==315&&shading.request.raster.altitude==45);
    CHECK(requireLayer(project,shading.request.first).image.bands==1);
    ToolDialog merge(host,project,"merge");
    auto* sources=need(merge.findChild<QListWidget*>("mergeLayers"));
    for(int i=0;i<sources->count();++i){
        auto& layer=requireLayer(project,sources->item(i)->data(Qt::UserRole).toUuid());
        sources->item(i)->setCheckState(wkbFlatten(layer.data.geometryType)==wkbPoint?Qt::Checked:Qt::Unchecked);
    }
    plan("merge","运行并添加");CHECK(merge.exec()&&merge.request.sources.size()==2);
    CHECK(execute(project,merge.request).layer.data.features.size()==50);
    ToolDialog quality(host,project,"quality");
    auto* qaMode=need(quality.findChild<QComboBox*>("qualityMode"));
    auto* codes=need(quality.findChild<QLineEdit*>("qualityCodes"));
    CHECK(codes->isHidden());
    choose(qaMode,"keep");CHECK(!codes->isHidden());codes->setText("4, 5, 6");
    choose(qaMode,"landsat89");CHECK(codes->isHidden());
    choose(qaMode,"scl");
    plan("tool-quality");quality.exec();
    ToolDialog convert(host,project,"convert");
    auto* fmt=need(convert.findChild<QComboBox*>("outputFormat"));
    auto* file=need(convert.findChild<QLineEdit*>("outputFile"));
    auto* order=need(convert.findChild<QLineEdit*>("bandOrder"));
    CHECK(file->text().endsWith(".tif") && order->text().isEmpty());
    file->setText("D:/test/自定.tif");
    choose(fmt,"PNG");CHECK(order->text()=="1,2,3" && file->text().endsWith("自定.png"));
    choose(fmt,"GTiff");CHECK(order->text().isEmpty()&&file->text().endsWith("自定.tif"));
    order->setText("4,3,2");
    choose(fmt,"ENVI");CHECK(order->text()=="4,3,2" && file->text().endsWith("自定.dat"));
    for(auto& l:project.layers)if(l.raster&&l.image.bands>=4) {
        l.image.scales.fill(.023,l.image.bands);l.image.scales[3]=.024;
        l.image.offsets.fill(-.1,l.image.bands);
    }
    ToolDialog index(host,project,"ndvi");
    auto* preset=need(index.findChild<QComboBox*>("calibration"));
    auto* a=need(index.findChild<QComboBox*>("bandA"));
    auto* b=need(index.findChild<QComboBox*>("secondaryLayer"));
    preset->setCurrentIndex(1);
    auto* fa=need(index.findChild<QDoubleSpinBox*>("factorA"));
    auto* fb=need(index.findChild<QDoubleSpinBox*>("factorB"));
    CHECK(fa->value()==.024 && fb->value()==.023);
    a->setCurrentIndex(1);CHECK(fa->value()==.023);
    auto* out=need(index.findChild<QLineEdit*>("outputFile"));
    out->setText("D:/test/自定.tif");
    b->setCurrentIndex((b->currentIndex()+1)%b->count());
    CHECK(a->currentIndex()==1 && out->text()=="D:/test/自定.tif");
    CHECK(fb->value()==1 && fa->value()==.023);
}
void checkNavigation(const QString& file){
    MainWindow win;win.resize(1280,800);win.show();win.start({file},false);
    auto* canvas=win.map();wait(canvas);
    auto* list=need(win.findChild<LayersPane*>());
    QTimer::singleShot(80,qApp,[]{
        auto* ask=qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        if(!ask){failure="no bookmark prompt";return;}
        ask->setTextValue("青屿湾全景");ask->accept();
    });
    list->command("bookmark");CHECK(win.state().bookmarks.size()==1);wait(canvas);
    auto start=canvas->view();canvas->zoom(3);wait(canvas);auto close=canvas->view();
    list->command("viewBack");wait(canvas);
    CHECK(std::abs(start.width()-canvas->view().width())<.01);
    list->command("viewNext");wait(canvas);CHECK(std::abs(close.width()-canvas->view().width())<.01);
    plan("bookmarks","定位");
    list->command("find");wait(canvas);CHECK(std::abs(start.width()-canvas->view().width())<.01);
    QTimer::singleShot(80,qApp,[]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog){failure="no search";return;}
        try{
            auto* query=need(dialog->findChild<QLineEdit*>("searchMap"));
            auto* hits=need(dialog->findChild<QTableWidget*>("searchResults"));
            query->setText("北");query->setText("青屿广场");
            CHECK(QTest::qWaitFor([&]{
                return hits->rowCount()>0&&hits->item(0,0)&&hits->item(0,0)->text().contains("青屿广场")&&
                    need(byText(dialog,"定位"))->isEnabled();},2300));
            capture(dialog,"search");click(dialog,"定位");
        }catch(const std::exception& e){failure=e.what();dialog->reject();}
    });
    list->command("find");wait(canvas);
    CHECK(failure.isEmpty()&&selectedLayer(win).selected.size()==1);
    CHECK(canvas->view().width()<start.width());capture(&win,"search-map");
    list->command("save");CHECK(readProject(file).bookmarks.size()==1);win.close();
}
void checkConcurrentEdits(const QDir& folder){
    Project base;
    Layer stops;stops.name="车站";stops.data=points();stops.data.geometryType=wkbPoint;stops.embedded=true;
    base.layers={stops};base.crs=stops.crs();base.active=stops.id;
    auto file=folder.filePath("车站工程.mygis");saveProject(base,file);
    MainWindow first,second;
    first.show();first.start({file},false);
    second.show();second.start({file},false);
    wait(first.map());wait(second.map());
    auto* firstLayers=need(first.findChild<LayersPane*>());
    auto* secondLayers=need(second.findChild<LayersPane*>());
    firstLayers->command("duplicate");
    firstLayers->command("save");
    CHECK(readProject(file).layers.size()==2);auto saved=read(file);
    secondLayers->command("duplicate");
    secondLayers->command("duplicate");
    QTimer::singleShot(120,qApp,[]{
        auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if(!box||!box->windowTitle().contains("其他版本")){failure="missing project conflict";return;}
        capture(box,"version-conflict");box->reject();
    });
    secondLayers->command("save");
    CHECK(failure.isEmpty()&&read(file)==saved&&second.state().layers.size()==3);
    secondLayers->command("undo");secondLayers->command("undo");second.close();first.close();
}
void run(QApplication& app) {
    QTemporaryDir temp;CHECK(temp.isValid());
    QStandardPaths::setTestModeEnabled(true);QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());QSettings().setValue("results",temp.path());
    Monitor monitor;app.installEventFilter(&monitor);
    QTimer watchdog;
    QObject::connect(&watchdog,&QTimer::timeout,qApp,[] {
        if(auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            static QPointer<QDialog> prior;static int times=0;
            if(dialog!=prior){prior=dialog;times=0;}
            if(++times>32) {
                failure="unexpected dialog "+dialog->windowTitle();
                if(auto* msg=qobject_cast<QMessageBox*>(dialog))failure+=" "+msg->text();
                dialog->reject();
            }
        }
    });watchdog.start(150);
    checkConcurrentEdits(QDir(temp.path()));
    auto project=sampleProject(temp.path());auto filename=temp.filePath("青屿湾 · 练习地图.mygis");
    saveProject(project,filename);
    auto navigation=temp.filePath("地图查找.mygis");saveProject(project,navigation);
    checkNavigation(navigation);
    MainWindow window;checkMainWindow(window,filename);
    auto points=temp.filePath("实测地名.csv");
    write(points,"编号,名称,经度,纬度,高程\r\n0001,青云路,114.234,30.5,12.34\r\n0002,松风路,114.238,30.52,15.57\r\n0003,校门,,30.45,10\r\n");
    plan("csv-import","添加到地图",350);
    auto imported=importTable(&window,project,points);
    CHECK(failure.isEmpty()&&imported.embedded&&imported.data.warnings.size()==1);
    CHECK(imported.data.features[0].values[0].toString()=="0001");
    bool doInfer=false;
    plan("table-link","用作连接表");
    auto source=importTable(&window,project,points,&doInfer);
    CHECK(doInfer && source.data.features.size()==3 && !source.data.features[0].geom);
    checkRegistration(&window,project,QDir(temp.path()));
    checkExport(&window,project,QDir(temp.path()));
    checkProfile(&window,project);
    verifyParameters(&window,project);
    for(auto& item:catalog()) {
        if(item.id=="calc"||item.id=="match"||item.id=="summary")continue;
        if(item.id=="georef"||item.id=="compare"||item.id=="profile")continue;
        if(item.id=="stats"||item.id=="batch"||item.id=="route"||item.id=="service"||item.id=="coordinates")continue;
        ToolDialog dialog(&window,project,item.id);
        CHECK(!dialog.windowTitle().isEmpty()&&byText(&dialog,"运行并添加"));
    }
    fprintf(stdout,"Verified %lld tool entries, canvas, table, editing, undo, dialogs and operations\n",qint64(catalog().size()));
}
}
int main(int argc,char** argv) {
    QApplication app(argc,argv);
    app.setApplicationName("MYGIS-UI-Test");app.setOrganizationName("MYGIS-Tests");app.setApplicationVersion(MYGIS_VERSION);
    captureFolder=app.arguments().value(1);if(!captureFolder.isEmpty())QDir().mkpath(captureFolder);
    initializeGis();theme();
    try{run(app);puts("OK");return 0;}
    catch(const std::exception& e){fprintf(stderr,"%s\n%s\n",e.what(),failure.toUtf8().constData());return 1;}
}
