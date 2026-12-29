#include "ui/window.h"
#include "ui/layers.h"
#include "ui/layer_key.h"
#include "core/maps.h"
#include "ui/catalog.h"
#include "ui/widgets.h"
#include "ui/jobs.h"
#include "ui/attributes.h"
#include "ui/dialogs.h"
#include "ui/tool_dialog.h"
#include "analysis/operation.h"
#include "core/geo.h"
#include "core/project.h"

#include <QApplication>
#include <QBoxLayout>
#include <QButtonGroup>
#include <QClipboard>
#include <QHeaderView>
#include <QTableWidget>
#include <QCloseEvent>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShortcut>
#include <QSplitter>
#include <QStandardPaths>
#include <QScreen>
#include <QSvgRenderer>
#include <QTextBrowser>

namespace mygis {
class HistoryCommand final: public QUndoCommand {
    MainWindow& win;
    Project before,after;
    int mergeId;
    bool changeView;
public:
    HistoryCommand(MainWindow& w,Project next,QString label,int merge,bool zoom)
        :QUndoCommand(label),win(w),before(w.project),after(std::move(next)),mergeId(merge),changeView(zoom) {}
    int id() const override{return mergeId;}
    bool mergeWith(const QUndoCommand* cmd) override {
        auto* next=dynamic_cast<const HistoryCommand*>(cmd);
        if(!next || mergeId<0 || next->after.mapId!=after.mapId || next->after.active!=after.active)return false;
        after=next->after;return true;
    }
    void undo() override {win.restore(before,after,changeView);}
    void redo() override {win.restore(after,before,changeView);}
};

MainWindow::MainWindow() {
    setMinimumSize(850,570);
    resize(screen()->availableGeometry().size().boundedTo({1510,960})-QSize(70,85));
    setAcceptDrops(true);undo.setUndoLimit(36);
    auto* root=panel();auto* main=column(root,0,0);setCentralWidget(root);
    setupHeader(main);setupToolbar(main);setupBody(main);setupFooter(main);
    signalsAndKeys();
    const auto drafts=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/恢复";
    QDir().mkpath(drafts);
    recoveryFile=drafts+"/"+QUuid::createUuid().toString(QUuid::WithoutBraces)+".mygis";
    sessionLock=std::make_unique<QLockFile>(recoveryFile+".lock");
    sessionLock->setStaleLockTime(0);
    if(!sessionLock->tryLock())recoveryFile.clear();
    autosave.setSingleShot(true);autosave.setInterval(30000);
    connect(&autosave,&QTimer::timeout,this,&MainWindow::autosaveDraft);
    refresh();
}
void MainWindow::menuActions(QMenu* menu,const QVector<QStringList>& items) {
    for(const auto& item:items) {
        if(item.isEmpty()){menu->addSeparator();continue;}
        auto* a=menu->addAction(icon(item[0]),item[1]);
        a->setData(item[2]);
        connect(a,&QAction::triggered,this,[this,action=item[2]]{command(action);});
    }
}
void MainWindow::setupHeader(QVBoxLayout* root) {
    auto* header=panel("brand");header->setFixedHeight(46);
    auto* line=row(header,0,7);line->setContentsMargins(15,0,14,0);
    auto* logo=new QLabel;logo->setPixmap(QIcon(":/brand.svg").pixmap(QSize(36,36),devicePixelRatioF()));
    line->addWidget(logo);line->addWidget(text("MYGIS","wordmark"));auto* version=text("2.1","version");version->setFixedHeight(21);line->addWidget(version,0,Qt::AlignVCenter);
    line->addSpacing(14);
    auto* file=tool("folder","工程","工程文件与最近记录","nav");
    auto* popup=new QMenu(file);
    menuActions(popup,{{"new","新建空白工程     Ctrl+N","new"},{"folder","打开工程             Ctrl+O","open"},
        {"layers","打开练习地图","sample"}});
    recent=popup->addMenu("最近打开");
    connect(recent,&QMenu::aboutToShow,this,&MainWindow::updateRecent);
    menuActions(popup,{{},{"save","保存工程             Ctrl+S","save"},{"save","工程另存为","saveas"},{"folder","打包工程与数据","pack"},
        {"search","查找要素与书签    Ctrl+F","find"},{"target","收藏当前位置        Ctrl+D","bookmark"},
        {"back","上一视图          Alt+←","viewBack"},{"forward","下一视图          Alt+→","viewNext"},{},
        {"target","坐标换算与定位    Ctrl+G","coordinates"},{"target","影像配准","georef"},{"export","导出当前图层","export"},{"print","地图排版与输出","layout"},{},{"remove","退出","quit"}});
    file->setMenu(popup);file->setPopupMode(QToolButton::InstantPopup);line->addWidget(file);
    saveAction=tool("save","保存","保存工程  Ctrl+S","nav");line->addWidget(saveAction);
    connect(saveAction,&QToolButton::clicked,this,[this]{command("save");});
    line->addStretch();
    title=text("未命名工程","project");title->setAlignment(Qt::AlignCenter);
    title->setMinimumWidth(110);title->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);
    line->addWidget(title,2);
    line->addStretch();
    auto action=[&](QString name,QString caption,QString cmd) {
        auto* b=tool(name,caption,caption,"nav");line->addWidget(b);
        connect(b,&QToolButton::clicked,this,[this,cmd]{command(cmd);});
    };
    action("search","查找","find");action("clock","历史","history");
    auto* output=tool("export","导出","导出图层或排版地图","nav");
    auto* options=new QMenu(output);
    menuActions(options,{{"export","导出当前图层","export"},{"layers","多个矢量图层存入 GeoPackage","multiExport"},
                          {"print","地图排版与输出","layout"},{"swap","批量格式转换","batch"}});
    output->setPopupMode(QToolButton::InstantPopup);output->setMenu(options);line->addWidget(output);
    action("help","帮助","help");
    root->addWidget(header);
}
void MainWindow::setupToolbar(QVBoxLayout* root) {
    auto* bar=panel("toolbar");bar->setFixedHeight(48);
    auto* line=row(bar,0,4);line->setContentsMargins(15,0,13,0);
    layersToggle=tool("panel","","显示或隐藏图层面板  Ctrl+L");
    layersToggle->setCheckable(true);layersToggle->setChecked(true);line->addWidget(layersToggle);
    connect(layersToggle,&QToolButton::clicked,this,[this](bool on){layers->setVisible(on);});
    auto* add=button("添加数据","plus","primary");
    add->setToolTip("导入一个或多个图层  Ctrl+I");line->addWidget(add);
    connect(add,&QPushButton::clicked,this,&MainWindow::chooseData);
    auto separator=[&]{line->addSpacing(5);line->addWidget(divider(true));line->addSpacing(5);};
    auto* group=new QButtonGroup(this);
    auto mode=[&](Mode kind,const QString& pic,const QString& label) {
        auto* b=tool(pic,label,label+" · "+instruction(kind));
        line->addWidget(b);b->setCheckable(true);group->addButton(b);modes[kind]=b;toolbar<<b;
        connect(b,&QToolButton::clicked,this,[this,kind]{setMode(kind);});
    };
    separator();
    mode(Mode::Explore,"pointer","识别");mode(Mode::Pan,"pan","平移");mode(Mode::Select,"select","框选");
    modes[Mode::Explore]->setChecked(true);
    separator();
    mode(Mode::Distance,"ruler","测距");mode(Mode::Area,"area","测面");
    separator();
    auto* edit=tool("edit","编辑","创建要素、编辑顶点或删除选择");
    auto* popup=new QMenu(edit);
    menuActions(popup,{{"point","新建点图层","point"},{"line","新建线图层","line"},{"polygon","新建面图层","polygon"},
       {},{"plus","向当前图层追加要素","append"},{"edit","编辑顶点 · 增删与移动","vertex"},
       {},{"search","按属性选择   Ctrl+Shift+F","query"},{"select","按空间位置选择","queryLocation"},
       {"trash","删除选中要素     Del","delete"},{"remove","清除选择","clear"}});
    edit->setMenu(popup);edit->setPopupMode(QToolButton::InstantPopup);line->addWidget(edit);toolbar<<edit;
    auto* back=tool("undo",{},"撤销  Ctrl+Z");auto* forward=tool("redo",{},"重做  Ctrl+Y");
    line->addWidget(back);line->addWidget(forward);back->setEnabled(false);forward->setEnabled(false);
    connect(back,&QToolButton::clicked,&undo,&QUndoStack::undo);connect(forward,&QToolButton::clicked,&undo,&QUndoStack::redo);
    connect(&undo,&QUndoStack::canUndoChanged,back,&QToolButton::setEnabled);
    connect(&undo,&QUndoStack::canRedoChanged,forward,&QToolButton::setEnabled);
    line->addStretch();
    auto* attr=tool("table","属性表","属性表 / 像元统计  F6");line->addWidget(attr);toolbar<<attr;
    connect(attr,&QToolButton::clicked,this,[this]{command("table");});
    auto* layout=tool("print","制图","地图排版与输出  Ctrl+P");line->addWidget(layout);toolbar<<layout;
    connect(layout,&QToolButton::clicked,this,[this]{command("layout");});
    separator();
    toolboxToggle=tool("tools","工具箱","分析工具  Ctrl+K");toolboxToggle->setCheckable(true);
    toolboxToggle->setChecked(true);line->addWidget(toolboxToggle);
    connect(toolboxToggle,&QToolButton::clicked,this,&MainWindow::showTools);
    root->addWidget(bar);
}

void MainWindow::setupBody(QVBoxLayout* root) {
    vertical=new QSplitter(Qt::Vertical);vertical->setHandleWidth(3);vertical->setChildrenCollapsible(false);
    horizontal=new QSplitter(Qt::Horizontal);horizontal->setChildrenCollapsible(false);horizontal->setHandleWidth(2);
    layers=new LayersPane(project);tools=new Toolbox(project);
    canvas=new Canvas(project);canvas->buildEditTools();
    horizontal->addWidget(layers);horizontal->addWidget(mapPanel());horizontal->addWidget(tools);
    horizontal->setStretchFactor(1,1);horizontal->setSizes({257,900,308});
    table=new AttributePane;
    vertical->addWidget(horizontal);vertical->addWidget(table);vertical->setStretchFactor(0,1);table->hide();
    root->addWidget(vertical,1);
    welcome=panel("floating");welcome->setParent(canvas);
    auto* welcomeBox=column(welcome,22,13);
    welcomeBox->addWidget(glyph("layers","#168778",34),0,Qt::AlignHCenter);
    welcomeBox->addWidget(text("从一份数据开始","heading"),0,Qt::AlignHCenter);
    welcomeBox->addWidget(text("把文件拖到地图上，或选择本地数据","muted"),0,Qt::AlignHCenter);
    auto* add=button("添加数据","plus","primary");
    auto* sample=button("打开练习地图","layers");welcomeBox->addWidget(add);welcomeBox->addWidget(sample);
    connect(add,&QPushButton::clicked,this,&MainWindow::chooseData);
    connect(sample,&QPushButton::clicked,this,[this]{command("sample");});
    notification=text("","notice",true);notification->setParent(canvas);
    notification->setStyleSheet("background:#123c42;color:white;border-radius:7px;padding:9px 13px;");
    notification->hide();toastTimer.setSingleShot(true);
    connect(&toastTimer,&QTimer::timeout,notification,&QWidget::hide);
    canvas->installEventFilter(this);
}

void MainWindow::setupFooter(QVBoxLayout* root) {
    auto* bar=panel("footer");bar->setFixedHeight(34);
    auto* line=row(bar,0,12);line->setContentsMargins(15,0,12,0);
    line->addWidget(glyph("info","#608089",15));
    status=text({},"status");status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    line->addWidget(status,1);
    coords=text("—","status");line->addWidget(coords);line->addWidget(divider(true));
    scale=text({},"status");line->addWidget(scale);
    reference=tool("globe","坐标系","切换地图显示坐标系");
    line->addWidget(reference);connect(reference,&QToolButton::clicked,this,[this]{command("crs");});
    root->addWidget(bar);
}


void MainWindow::signalsAndKeys() {
    connect(layers,&LayersPane::command,this,&MainWindow::command);
    connect(layers,&LayersPane::activate,this,&MainWindow::setActive);
    connect(layers,&LayersPane::manage,this,&MainWindow::groupAction);
    connect(layers,&LayersPane::keyRequested,this,[this](QUuid id,QPoint point){
        if(!active()||active()->id!=id)return;
        const auto mapId=project.mapId;
        const Layer source=*active();
        const auto result=viewLayerKey(this,source,point);
        if(result.action.isEmpty()||mapId!=project.mapId||!active()||id!=active()->id||
           source.data.features.constData()!=active()->data.features.constData())return;
        if(result.action=="select"||result.action=="append"){
            if(!active()->shown()||active()->opacity<=0)return;
            select(id,result.rows);
            notify(QString("「%1」已选 %2 个要素   Ctrl+J 定位   Ctrl+Shift+A 清空")
                   .arg(source.name).arg(result.rows.size()),4600);
        }else if(result.action=="color"){
            if(result.classIndex<0||result.classIndex>=active()->symbol.palette.size())return;
            changeLayer("修改分类颜色",[&](Layer& l){l.symbol.palette[result.classIndex]=result.color;});
        }else command(result.action);
    });
    connect(layers,&LayersPane::orderChanged,this,[this](LayerTree order) {
        guard(this,[&]{
            if(order==layerTree(project))return;
            auto next=project;applyTree(next,order);commit(std::move(next),"调整图层及分组顺序");
        });
        layers->refresh();
    });
    connect(layers,&LayersPane::toggle,this,[this](QUuid id){
        auto next=project;
        for(auto& l:next.layers)if(l.id==id){
            if(!l.groupEnabled)revealLayer(next,id);else l.visible=!l.visible;
            break;
        }
        commit(std::move(next),"显示或隐藏图层");
    });
    connect(layers,&LayersPane::opacityChanged,this,[this](double v){
        changeLayer("图层不透明度",[v](Layer& l){l.opacity=v;},1);
    });
    connect(tools,&Toolbox::open,this,&MainWindow::openTool);
    connect(tools,&Toolbox::chooseLayer,this,[this](QUuid id){setActive(id);layers->revealActive();});
    connect(tools,&Toolbox::closePane,this,[this]{showTools(false);});
    connect(table,&AttributePane::closePane,table,&QWidget::hide);
    connect(table,&AttributePane::mark,this,[this](QUuid id,QVector<int> rows){select(id,rows);});
    connect(table,&AttributePane::change,this,[this](QUuid id,int row,int column,QVariant v){
        if(!active() || active()->id!=id)return;
        // End QAbstractItemView's editor before refreshing the model. Hold the
        // original data revision so a queued change can never hit a different row.
        auto features=active()->data.features;
        QTimer::singleShot(0,this,[this,id,row,column,v,features] {
            if(!active() || active()->id!=id || features.constData()!=active()->data.features.constData()) {
                notify("图层已发生变化，本次编辑未写入。请重新选择记录。");return;
            }
            editField(id,row,column,v);
        });
    });
    connect(table,&AttributePane::command,this,&MainWindow::command);
    connect(canvas,&Canvas::positionChanged,this,[this](QPointF p){
        int n=canvas->view().width()<500?6:2;
        coords->setText(QString("X  %1     Y  %2").arg(p.x(),0,'f',n).arg(p.y(),0,'f',n));
    });
    connect(canvas,&Canvas::scaleChanged,this,[this](double v){
        scale->setText(v>0?"约 1∶"+QLocale(QLocale::Chinese).toString(qMax<qint64>(1,qRound64(v*logicalDpiX()/.0254))):QString{});
        scale->setToolTip("按屏幕逻辑分辨率与地图中心水平距离估算");
    });
    connect(canvas,&Canvas::extentChanged,this,[this]{
        viewChanged=true;
        if(!walking){
            viewTrail.visit(canvas->view(),trailClock.isValid()&&trailClock.elapsed()<320);
            trailClock.restart();
        }
        if(!undo.isClean() && !autosave.isActive())autosave.start();
    });
    connect(canvas,&Canvas::drawError,this,[this](const QString& msg){
        if(!msg.isEmpty() && lastError!=msg) notify(msg,8500);
        lastError=msg;
        if(!lastError.isEmpty())hint("部分图层无法显示  ·  "+msg);
    });
    connect(canvas,&Canvas::message,this,&MainWindow::hint);
    connect(canvas,&Canvas::selection,this,&MainWindow::select);
    connect(canvas,&Canvas::sample,this,&MainWindow::inspectPixel);
    connect(canvas,&Canvas::sketch,this,&MainWindow::newFeature);
    connect(canvas,&Canvas::vertexEdit,this,&MainWindow::editVertex);
    connect(canvas,&Canvas::vertexMove,this,&MainWindow::moveVertex);
    connect(canvas,&Canvas::measurementLayer,this,[this](VectorData measured,QString label){
        guard(this,[&] {
            Layer l;l.embedded=true;l.name=label;l.data=std::move(measured);
            l.symbol.color=QColor("#d66027");l.symbol.fill=.26;l.symbol.outline=2.7;
            auto next=project;next.active=l.id;next.layers.prepend(std::move(l));
            setMode(Mode::Explore);commit(std::move(next),"保存测量结果");
            notify("测量已添加到图层。可在属性表查看数值，保存工程后保留。");
        });
    });
    connect(canvas,&Canvas::routePoints,this,[this](QPolygonF pts){
        guard(this,[&]{finishRoute(pts);});
    });
    connect(canvas,&Canvas::clipRect,this,[this](QRectF area) {
        setMode(Mode::Explore);guard(this,[&]{process("rclip",area);});
    });
    connect(canvas,&Canvas::escape,this,[this] {
        if(inspector)inspector->hide();
        setMode(Mode::Explore);
    });
    connect(&undo,&QUndoStack::indexChanged,this,[this]{
        updateTitle();
        if(!undo.isClean() && !autosave.isActive())autosave.start();
    });
    connect(&undo,&QUndoStack::cleanChanged,this,[this](bool clean){
        updateTitle();if(clean)clearDraft();
    });
    auto bind=[&](const QString& keys,const QString& code) {
        auto* shortcut=new QShortcut(QKeySequence(keys),this);
        connect(shortcut,&QShortcut::activated,this,[this,code]{command(code);});
    };
    bind("Ctrl+O","open");bind("Ctrl+I","import");bind("Ctrl+N","new");
    bind("Ctrl+F","find");bind("Ctrl+D","bookmark");bind("Alt+Left","viewBack");bind("Alt+Right","viewNext");
    bind("Ctrl+G","coordinates");bind("Ctrl+S","save");bind("Ctrl+Shift+S","saveas");bind("Ctrl+P","layout");bind("Ctrl+E","export");
    bind("Ctrl+Z","undo");bind("Ctrl+Y","redo");bind("Ctrl+Shift+Z","redo");
    bind("Ctrl+K","tools");bind("F6","table");bind("F1","help");bind("Del","delete");
    bind("Ctrl+Shift+A","clear");bind("Ctrl+J","zoomSelection");bind("F2","rename");
    bind("Ctrl+Shift+F","query");bind("Ctrl+L","layers");bind("Ctrl+Tab","nextMap");bind("Ctrl+Shift+Tab","previousMap");
}
void MainWindow::notify(const QString& msg,int ms) {
    notification->setText(msg.left(240));notification->setToolTip(msg);
    notification->show();notification->raise();updateFloating();toastTimer.start(ms);
}
void MainWindow::hint(const QString& msg) {
    status->setText(msg.simplified());status->setToolTip(msg);
}
void MainWindow::updateTitle() {
    const auto name=filename.isEmpty()?(demo?"青屿湾  ·  练习地图":"未命名工程"):QFileInfo(filename).completeBaseName();
    const auto full=(undo.isClean()?QString{}:"•  ")+name;
    title->setText(title->fontMetrics().elidedText(full,Qt::ElideMiddle,std::max(150,width()-795)));
    title->setToolTip(filename.isEmpty()?full:QDir::toNativeSeparators(filename));
    setWindowTitle(full+" — MYGIS 2.1");
}
void MainWindow::showTools(bool visible) {
    tools->setVisible(visible);toolboxToggle->setChecked(visible);
}
Layer* MainWindow::active() {
    int i=activeRow();return i>=0?&project.layers[i]:nullptr;
}
int MainWindow::activeRow() const {
    for(int i=0;i<project.layers.size();++i) if(project.layers.at(i).id==project.active)return i;
    return -1;
}
void MainWindow::refresh(bool reset) {
    syncTabs();
    if(activeRow()<0)project.active=project.layers.isEmpty()?QUuid{}:project.layers.constFirst().id;
    const auto* l=active();
    layers->refresh();
    tools->sync();
    if(inspector)inspector->hide();
    if(!l || l->raster)table->hide();
    if(!table->isHidden())table->setLayer(l);
    welcome->setVisible(project.layers.isEmpty());
    if(reset)canvas->reset();else canvas->redraw();
    updateFloating();updateTitle();
    reference->setText(project.crs.isEmpty()?"坐标系":crsId(project.crs).left(20));
    reference->setToolTip(project.crs.isEmpty()?"设置地图坐标系":crsName(project.crs)+"\n单击切换地图显示坐标系");
    hint(!l?"点击添加数据，或拖动文件到地图":instruction(canvas->currentMode()));
}
void MainWindow::commit(Project next,const QString& label,int merge,bool changeView) {
    syncGroups(next);
    undo.push(new HistoryCommand(*this,std::move(next),label,merge,changeView));
}
void MainWindow::restore(const Project& next,const Project& from,bool changeView) {
    // The history stores edits. Panning another tab, or folding a folder
    // after an edit, should survive subsequent undo even if tabs are reordered.
    auto previous=project;
    const bool switching=project.mapId!=next.mapId;
    bool changeTarget=switching||project.active!=next.active;
    if(switching){
        changeView=true;
        table->hide();if(inspector)inspector->hide();notification->hide();
    }
    bool newReference=project.crs!=next.crs||project.layers.isEmpty()||next.layers.isEmpty();
    project=next;
    const auto findMap=[](const Project& p,QUuid id)->const MapState*{
        for(int i=0;i<p.mapCount();++i)if(mapAt(p,i).mapId==id)return &mapAt(p,i);
        return nullptr;
    };
    for(int i=0;i<project.mapCount();++i){
        auto& map=mapAt(project,i);
        const auto* live=findMap(previous,map.mapId);
        const auto* old=findMap(from,map.mapId);
        if(!live||!old)continue;
        if(old->view==map.view&&!map.layers.isEmpty()&&live->crs==map.crs&&live->view.isValid())
            map.view=live->view;
        if(i!=project.mapIndex){
            QHash<QUuid,const Layer*> revisions;
            for(const auto& l:live->layers)revisions.insert(l.id,&l);
            for(int k=0;k<map.layers.size();++k){
                const auto& l=map.layers.at(k);
                const auto* src=revisions.value(l.id);
                if(!src)continue;
                if(src->id==live->active&&old->active==map.active)map.active=live->active;
                if(src->data.features.constData()==l.data.features.constData()&&src->selected!=l.selected)
                    map.layers[k].selected=src->selected;
            }
        }
        if(map.groups!=live->groups){
            QHash<QUuid,bool> previousFold,currentFold;
            for(const auto& g:old->groups)previousFold[g.id]=g.folded;
            for(const auto& g:live->groups)currentFold[g.id]=g.folded;
            for(auto& g:map.groups)
                if(previousFold.contains(g.id)&&previousFold.value(g.id)==g.folded)
                    g.folded=currentFold.value(g.id,g.folded);
        }
    }
    if(changeTarget || project.layers.isEmpty())setMode(Mode::Explore);
    refresh(changeView);
    if(switching){resetTrail();notify("已切换到「"+project.mapName+"」");}
    else if(newReference)resetTrail();
    else if(changeView){viewTrail.visit(canvas->view());trailClock.invalidate();}
}
void MainWindow::changeLayer(const QString& label,const std::function<void(Layer&)>& mutate,int merge) {
    auto i=activeRow();
    if(i<0)return;
    auto next=project;
    mutate(next.layers[i]);
    commit(std::move(next),label,merge);
}
void MainWindow::setMode(Mode mode) {
    if(mode==Mode::Select && (!active()||active()->raster)) {
        notify("请先在左侧选中一个矢量图层，再进行框选。");
        mode=Mode::Explore;
    }
    if(inspector)inspector->hide();
    if(modes.contains(mode))modes[mode]->setChecked(true);
    else {
        auto* group=modes[Mode::Explore]->group();
        group->setExclusive(false);
        if(group->checkedButton())group->checkedButton()->setChecked(false);
        group->setExclusive(true);
    }
    canvas->setMode(mode);
}
void MainWindow::setActive(QUuid id) {
    if(project.active==id)return;
    if(std::none_of(project.layers.cbegin(),project.layers.cend(),[id](const Layer& l){return id==l.id;}))return;
    project.active=id;
    if(canvas->currentMode()>=Mode::Point || (active()->raster&&canvas->currentMode()==Mode::Select))setMode(Mode::Explore);
    if(inspector)inspector->hide();
    layers->syncSelection();
    tools->sync();
    if(!table->isHidden()) {
        if(active()->raster)table->hide();else table->setLayer(active());
    }
    canvas->update();hint(active()->name+"   ·   "+layerSummary(*active()));
}
void MainWindow::select(QUuid id,QVector<int> rows,bool toggle,bool inspect) {
    if(id.isNull())return;
    setActive(id);
    auto* l=active();
    if(!l||l->id!=id||l->raster)return;
    auto& set=l->selected;
    if(!toggle)set.clear();
    for(auto i:rows)if(i>=0 && i<l->data.features.size()) {
        if(toggle&&set.contains(i))set.remove(i);else set.insert(i);
    }
    if(inspector)inspector->hide();
    if(inspect && !rows.isEmpty() && set.contains(rows.first())) {
        QVector<QPair<QString,QString>> values;
        const auto& f=l->data.features.at(rows.first());
        values.append({"要素序号",QString::number(rows.first()+1)});
        for(int j=0;j<l->data.fields.size();++j) {
            const auto& v=f.values.value(j);
            values.append({l->data.fields[j].name,v.isNull()?QString("（空值）"):v.toString()});
        }
        showValues(l->name,values);
    }
    layers->refresh();
    if(!table->isHidden())table->setLayer(l);
    canvas->redraw(true);
    hint(QString("%1   ·   已选 %2 / %3   ·   Ctrl+J 缩放到选择").arg(l->name).arg(set.size()).arg(l->data.features.size()));
}
void MainWindow::inspectPixel(QUuid id,QPointF pos) {
    guard(this,[&] {
        setActive(id);
        const auto* l=active();if(!l||l->id!=id||!l->raster)return;
        auto point=Transform(project.crs,l->crs())(pos);
        QVector<double> samples;
        if(!tryTask(this,"读取像元",[&]{samples=sampleRaster(l->image,point);}))return;
        if(samples.isEmpty()) {notify("当前位置在影像范围外。");return;}
        QVector<QPair<QString,QString>> values;
        for(int i=0;i<samples.size();++i) {
            auto val=samples[i];
            QString v=std::isfinite(val)?QString::number(val,'g',12):"无数据";
            values.append({QString("波段 %1").arg(i+1),v});
        }
        showValues(l->name,values);
    });
}
void MainWindow::showValues(const QString& name,const QVector<QPair<QString,QString>>& rows) {
    if(inspector) {inspector->hide();inspector->deleteLater();}
    inspector=panel("floating");inspector->setParent(canvas);
    auto* body=column(inspector,11,6);
    auto* header=row();
    auto* label=text(fontMetrics().elidedText(name,Qt::ElideMiddle,180),"subheading");label->setToolTip(name);
    header->addWidget(label);header->addStretch();
    auto* close=tool("remove",{},"关闭");header->addWidget(close);body->addLayout(header);
    connect(close,&QToolButton::clicked,inspector,&QWidget::hide);
    auto* grid=new QTableWidget(int(rows.size()),2);grid->setObjectName("inspectorValues");
    grid->horizontalHeader()->hide();grid->verticalHeader()->hide();
    grid->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Fixed);
    grid->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);
    grid->setColumnWidth(0,99);grid->setShowGrid(false);
    grid->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    grid->setSelectionMode(QAbstractItemView::SingleSelection);
    grid->setEditTriggers(QAbstractItemView::NoEditTriggers);
    grid->setWordWrap(true);grid->setAlternatingRowColors(true);
    grid->setToolTip("单击后可按 Ctrl+C 复制一个单元格。");
    int widest=0;
    for(int i=0;i<rows.size();++i){
        auto* key=new QTableWidgetItem(rows[i].first);
        auto* value=new QTableWidgetItem(rows[i].second);
        key->setForeground(QColor("#526a75"));
        key->setToolTip(rows[i].first.toHtmlEscaped());
        value->setToolTip(rows[i].second.toHtmlEscaped());
        grid->setItem(i,0,key);grid->setItem(i,1,value);
        widest=std::max(widest,grid->fontMetrics().horizontalAdvance(rows[i].first.left(20)));
    }
    grid->setColumnWidth(0,std::clamp(widest+19,82,109));
    grid->verticalHeader()->setMinimumSectionSize(29);
    grid->verticalHeader()->setMaximumSectionSize(120);
    grid->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    body->addWidget(grid,1);
    auto* copy=button("复制全部属性");body->addWidget(copy);
    connect(copy,&QPushButton::clicked,this,[this,name,rows]{
        QStringList lines{name};
        for(auto& item:rows)lines<<item.first+"    "+item.second;
        QApplication::clipboard()->setText(lines.join("\n"));notify("已复制当前内容。");
    });
    inspector->setProperty("naturalHeight",int(120+rows.size()*31));
    notification->hide();inspector->show();updateFloating();
}
bool MainWindow::eventFilter(QObject* obj,QEvent* e) {
    if(obj==canvas && e->type()==QEvent::Resize)updateFloating();
    return QMainWindow::eventFilter(obj,e);
}
void MainWindow::updateFloating() {
    if(!canvas || !welcome)return;
    if(!welcome->isHidden()) {
        welcome->adjustSize();
        welcome->move(qMax(0,(canvas->width()-welcome->width())/2),qMax(0,(canvas->height()-welcome->height())/2));
    }
    if(!notification->isHidden()) {
        int w=qMin(qMax(160,canvas->width()-42),qMin(540,notification->fontMetrics().horizontalAdvance(notification->text())+32));
        notification->setFixedWidth(w);notification->adjustSize();
        notification->move((canvas->width()-w)/2,qMax(3,canvas->height()-notification->height()-47));
    }
    if(inspector&&!inspector->isHidden()) {
        inspector->setGeometry(12,12,qMin(295,canvas->width()-26),std::min({inspector->property("naturalHeight").toInt(),420,canvas->height()-32}));
    }
}
void MainWindow::resizeEvent(QResizeEvent* e) {
    QMainWindow::resizeEvent(e);
    for(auto* b:toolbar)b->setToolButtonStyle(width()<1080?Qt::ToolButtonIconOnly:Qt::ToolButtonTextBesideIcon);
    if(title)updateTitle();
}
void MainWindow::tableToggle(bool force) {
    if(!active()){notify("先从左侧选择或添加一个图层。");return;}
    if(active()->raster){statistics(this,*active());return;}
    if(!force && !table->isHidden()){table->hide();return;}
    table->setLayer(active());table->show();
    int h=qBound(170,vertical->height()/3,285);
    vertical->setSizes({vertical->height()-h,h});
    layers->revealActive();
}
void MainWindow::openTool(const QString& id) {
    if(id.isEmpty())return;
    if(id.startsWith('@'))command(id.mid(1));
    else guard(this,[&]{process(id);});
}
void MainWindow::command(const QString& action) {
    guard(this,[&] {
        if(mapCommand(action))return;
        if(action=="quit"){close();return;}
        if(action=="new"){newProject();return;}
        if(action=="sample"){newProject(true);return;}
        if(action=="open"){chooseProject();return;}
        if(action=="import"){chooseData();return;}
        if(action=="pack"){pack();return;}
        if(action=="save" || action=="saveas"){save(action=="saveas");return;}
        if(action=="help"){help();return;}
        if(action=="undo"){undo.undo();return;}
        if(action=="redo"){undo.redo();return;}
        if(action=="georef"){georeference();return;}
        if(action=="find"){findOnMap();return;}
        if(action=="bookmark"){bookmark();return;}
        if(action=="viewBack"){travel(-1);return;}
        if(action=="viewNext"){travel(1);return;}
        if(action=="coordinates"){coordinates();return;}
        if(action=="crs"){mapCrs();return;}
        if(action=="tools"){showTools(true);tools->focusSearch();return;}
        if(action=="batch"){batchConvert(this);return;}
        if(action=="history"){showHistory();return;}
        if(action=="point"){beginDraw(Mode::Point);return;}
        if(action=="line"){beginDraw(Mode::Line);return;}
        if(action=="polygon"){beginDraw(Mode::Polygon);return;}
        if(!active()){notify("请先添加数据，或从工程菜单打开练习地图。");return;}
        auto i=activeRow();
        if(action=="area"||action=="distance"){
            setMode(action=="area"?Mode::Area:Mode::Distance);canvas->setFocus();return;
        }
        if(action=="compare"||action=="profile"){process(action);return;}
        if(action=="duplicate"){
            auto next=project;
            auto copy=*active();copy.id=QUuid::createUuid();copy.selected.clear();
            copy.name+=" · 副本";
            next.active=copy.id;next.layers.insert(i,copy);
            commit(std::move(next),"复制图层");
            notify("已添加副本，样式可独立调整。原始文件仍由两层共用。");
            return;
        }
        if(action=="table"){tableToggle();return;}
        if(action=="info"){info();return;}
        if(action=="style"){style();return;}
        if(action=="assign"){assignCrs();return;}
        if(action=="encoding"){encoding();return;}
        if(action=="export"){exportData();return;}
        if(action=="multiExport"){
            const auto path=vectorExportDialog(this,project,nullptr);
            if(!path.isEmpty())notify("多个图层已保存到 "+path,6500);
            return;
        }
        if(action=="layout"){exportMap();return;}
        if(action=="append"){beginDraw(Mode::Explore);return;}
        if(action=="vertex"){beginDraw(Mode::Vertex);return;}
        if(action=="query"||action=="queryLocation"){selectByCondition(action=="queryLocation");return;}
        if(action=="delete"){deleteSelection();return;}
        if(action=="calc"||action=="summary"||action=="match"){attributeTool(action);return;}
        if(action=="addField"){addField();return;}
        if(action=="clear"){select(project.active,{});return;}
        if(action=="zoomSelection"){zoomSelection();return;}
        if(action=="zoom"){canvas->fit(layerExtent(*active(),project.crs));return;}
        if(action=="rename") {
            bool ok;
            QString v=QInputDialog::getText(this,"重命名","图层名称",QLineEdit::Normal,active()->name,&ok).trimmed();
            if(ok && !v.isEmpty() && v!=active()->name) changeLayer("重命名",[&](Layer& l){l.name=v;});
            return;
        }
        auto next=project;
        if(action=="remove") {
            next.layers.removeAt(i);
            next.active=next.layers.isEmpty()?QUuid{}:next.layers[qMin(i,int(next.layers.size())-1)].id;
            if(next.layers.isEmpty()){next.view={};next.crs={};}
            commit(std::move(next),"移除图层",-1,project.layers.size()==1);
            notify("图层已移除，原文件保持不变。按 Ctrl+Z 撤销。");
        } else if(action=="isolate"){
            isolateLayers(next,{next.active});commit(std::move(next),"单独查看图层");
        } else if(action=="restoreSolo"){
            if(next.priorLayers.isEmpty())return;
            restoreVisibility(next);commit(std::move(next),"恢复原先可见性");
        } else if(action=="showall") {
            next.priorLayers.clear();next.priorGroups.clear();
            for(auto& g:next.groups)g.visible=true;
            for(auto& l:next.layers)l.visible=true;
            commit(std::move(next),"全部显示");
        } else {
            int to=i;
            if(action=="up")to=i-1;
            if(action=="down")to=i+1;
            if(action=="top")to=0;
            if(action=="bottom")to=int(next.layers.size())-1;
            if(to!=i && to>=0 && to<next.layers.size()) {
                moveLayer(next,project.active,action);
                commit(std::move(next),"图层排序");
            }
        }
    });
}
}
