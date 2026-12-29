#include "ui/window.h"
#include "ui/dialogs.h"
#include "ui/attributes.h"
#include "ui/layers.h"
#include "ui/jobs.h"
#include "ui/widgets.h"
#include "core/maps.h"
#include "core/geo.h"
#include "core/context.h"
#include <QTabBar>
#include <QInputDialog>
#include <QMenu>
#include <QLineEdit>
#include <QSignalBlocker>

namespace mygis {
QWidget* MainWindow::mapPanel() {
    auto* body=panel();auto* layout=column(body,0,0);
    auto* strip=panel("mapStrip");strip->setFixedHeight(36);
    auto* bar=row(strip,0,1);bar->setContentsMargins(5,3,5,0);
    mapTabs=new QTabBar;mapTabs->setObjectName("mapTabs");mapTabs->setDrawBase(false);mapTabs->setDocumentMode(true);
    mapTabs->setExpanding(false);mapTabs->setUsesScrollButtons(true);
    mapTabs->setElideMode(Qt::ElideRight);mapTabs->setMovable(true);
    mapTabs->setIconSize({15,15});mapTabs->setMinimumWidth(60);
    mapTabs->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Expanding);bar->addWidget(mapTabs);
    auto* plus=tool("plus",{},"新建地图 · 同一工程里可同时保存多张地图");
    plus->setObjectName("newMapButton");plus->setFixedSize(28,28);bar->addWidget(plus);
    bar->addStretch(1);
    auto* colors=tool("palette","配色","整图配色 · 统一道路、水系、文字与建筑样式");
    colors->setObjectName("mapPaletteButton");colors->setFixedHeight(28);bar->addWidget(colors);
    connect(colors,&QToolButton::clicked,this,[this]{command("mapPalette");});
    auto* relief=tool("cube","立体地形","从高程栅格打开立体地形");
    relief->setObjectName("reliefButton");relief->setFixedHeight(28);
    relief->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);bar->addWidget(relief);
    auto* more=tool("more",{},"管理地图");more->setFixedSize(30,28);bar->addWidget(more);
    layout->addWidget(strip);layout->addWidget(canvas,1);
    auto menu=[this](QPoint where){
        QMenu popup(this);
        menuActions(&popup,{{"plus","新建空白地图","newMap"},{"maps","复制当前地图","copyMap"},
            {"edit","重命名地图","renameMap"},{"trash","移除当前地图","removeMap"},{},
            {"group","新建图层组","newGroup"},{"layers","自动整理图层","autoGroup"},{},
            {"palette","地图配色","mapPalette"},{"print","地图排版与输出","layout"}});
        popup.actions().at(3)->setEnabled(project.mapCount()>1);
        if(project.mapCount()>1){
            popup.addSeparator();
            auto* see=popup.addMenu(icon("zoom"),"在另一张地图查看此范围");
            for(int i=0;i<project.mapCount();++i){
                if(i==project.mapIndex)continue;
                const auto& other=mapAt(std::as_const(project),i);
                auto* a=see->addAction(other.mapName);
                a->setEnabled(!project.crs.isEmpty()&&!other.crs.isEmpty()&&!other.layers.isEmpty()&&canvas->view().isValid());
                connect(a,&QAction::triggered,this,[this,i]{groupAction("matchView",{},{},i);});
            }
        }
        popup.exec(where);
    };
    connect(plus,&QToolButton::clicked,this,[this]{command("newMap");});
    connect(relief,&QToolButton::clicked,this,[this]{command("relief");});
    connect(more,&QToolButton::clicked,this,[menu,more]{menu(more->mapToGlobal(QPoint{0,more->height()}));});
    mapTabs->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(mapTabs,&QTabBar::customContextMenuRequested,this,[this,menu](QPoint p){
        const auto index=mapTabs->tabAt(p);if(index>=0)mapTabs->setCurrentIndex(index);
        menu(mapTabs->mapToGlobal(p));
    });
    connect(mapTabs,&QTabBar::tabBarDoubleClicked,this,[this](int i){
        if(i>=0){changeMap(i);command("renameMap");}
    });
    connect(mapTabs,&QTabBar::tabMoved,this,[this](int from,int to){
        if(from==to||from<0||to<0||from>=project.mapCount()||to>=project.mapCount())return;
        auto next=project;moveMap(next,from,to);commit(std::move(next),"调整地图顺序");
    });
    connect(mapTabs,&QTabBar::currentChanged,this,&MainWindow::changeMap);
    return body;
}

void MainWindow::syncTabs() {
    QSignalBlocker lock(mapTabs);
    while(mapTabs->count()>project.mapCount())mapTabs->removeTab(mapTabs->count()-1);
    for(int i=0;i<project.mapCount();++i) {
        const auto& map=mapAt(std::as_const(project),i);
        if(i>=mapTabs->count())mapTabs->addTab(icon("maps","#327165"),map.mapName);
        auto name=mapTabs->fontMetrics().elidedText(map.mapName,Qt::ElideRight,117);
        name.replace("&","&&");
        if(mapTabs->tabText(i)!=name)mapTabs->setTabText(i,name);
        mapTabs->setTabData(i,map.mapId);
        mapTabs->setTabToolTip(i,QString("%1  ·  %2 个图层\n双击改名，拖动排序，右键管理地图").arg(map.mapName).arg(map.layers.size()));
    }
    mapTabs->setCurrentIndex(project.mapIndex);
}
void MainWindow::changeMap(int index) {
    if(index<0||index>=project.mapCount()||index==project.mapIndex)return;
    setMode(Mode::Explore);table->hide();
    if(inspector)inspector->hide();notification->hide();
    switchMap(project,index);viewChanged=true;
    refresh(true);resetTrail();
    hint(QString("%1  ·  %2 个图层   双击地图标签改名，右键查看更多操作").arg(project.mapName).arg(project.layers.size()));
}
bool MainWindow::mapCommand(const QString& action) {
    if(action=="mapPalette"){
        auto next=project;
        if(mapPaletteDialog(this,next)){
            const auto copy=next.mapCount()>project.mapCount();
            commit(std::move(next),copy?"制作配色副本":"调整整图配色",-1,copy);
        }
        return true;
    }
    if(action=="relief"){
        if(std::none_of(project.layers.cbegin(),project.layers.cend(),[](const Layer& l){return l.raster;})){
            if(confirm(this,"需要高程栅格","请添加一份有坐标的高程栅格，例如 DEM.tif。也可打开练习地图试用立体地形。","添加数据"))
                chooseData();
            if(std::none_of(project.layers.cbegin(),project.layers.cend(),[](const Layer& l){return l.raster;}))return true;
        }
        auto next=project;
        if(reliefDialog(this,next)){
            bool created=next.layers.size()>project.layers.size();
            commit(std::move(next),created?"添加高程晕渲图层":"保存立体地形视角");
            notify(created?"已加入晕渲图层，原始高程保持不变":"此地图的地形视角将在保存工程后保留");
        }
        return true;
    }
    if(action=="layers"){layersToggle->click();return true;}
    if(action=="nextMap"||action=="previousMap"){
        int n=project.mapCount();
        changeMap((project.mapIndex+(action=="nextMap"?1:n-1))%n);return true;
    }
    if(action=="newMap"||action=="copyMap"||action=="renameMap"){
        const bool copy=action=="copyMap",rename=action=="renameMap";
        auto suggested=rename?project.mapName:availableMapName(project,copy?project.mapName+" · 副本":QString{});
        bool ok=false;
        auto label=copy?"复制地图":rename?"重命名地图":"新建地图";
        QString enteredName=QInputDialog::getText(this,label,copy?"副本的样式、视野与编辑独立，原始文件仍然共用。":"地图名称",
                                            QLineEdit::Normal,suggested,&ok);
        if(!ok||(rename&&enteredName.simplified()==project.mapName))return true;
        auto next=project;
        if(rename)renameMap(next,next.mapIndex,enteredName);else appendMap(next,enteredName,copy);
        commit(std::move(next),label,-1,!rename);
        return true;
    }
    if(action=="removeMap"){
        if(project.mapCount()<2)problem("请至少保留一张地图。");
        if(confirm(this,"移除地图","移除「"+project.mapName+"」及其图层和布局？原始文件将保留。可用 Ctrl+Z 撤销。","移除")){
            auto next=project;eraseMap(next,next.mapIndex);commit(std::move(next),"移除地图",-1,true);
        }
        return true;
    }
    if(action=="newGroup"||action=="autoGroup"){
        if(layers->isHidden())layersToggle->click();
        groupAction(action,{},layers->selectedIds(),-1);return true;
    }
    return false;
}
void MainWindow::groupAction(QString action,QUuid group,QVector<QUuid> ids,int index) {
    guard(this,[&]{
        auto next=project;
        QString label;
        if(action=="newGroup"||action=="groupSelection"||action=="renameGroup"){
            const bool rename=action=="renameGroup";
            QString initial="新图层组";int n=1;
            if(rename){
                for(const auto& g:project.groups)if(g.id==group)initial=g.name;
            }else while(std::any_of(project.groups.cbegin(),project.groups.cend(),
                                    [&](const auto& g){return g.name==initial;}))initial="新图层组 "+QString::number(++n);
            const bool withLayers=action=="groupSelection";
            bool ok=false;
            const auto enteredName=QInputDialog::getText(this,rename?"重命名图层组":"新建图层组",
                withLayers?QString("将选中的 %1 个图层放在一起。相邻图层的遮盖关系可能改变。").arg(ids.size()):"图层组名称",
                QLineEdit::Normal,initial,&ok);
            if(!ok)return;
            if(rename){renameGroup(next,group,enteredName);label="重命名图层组";}
            else {newGroup(next,enteredName,withLayers?ids:QVector<QUuid>{});label="新建图层组";}
        }else if(action=="autoGroup"){
            if(next.layers.isEmpty())problem("先添加图层，再选择自动整理。");
            if(!next.groups.isEmpty()&&!confirm(this,"自动整理图层","按相邻图层的数据类型重新分组，保留地图绘制顺序和当前可见性。现有分组会被替换，可撤销。","整理"))return;
            organizeLayers(next);label="自动整理图层";
        }else if(action=="toggleGroup"){
            for(const auto& g:project.groups)if(g.id==group)setGroupEnabled(next,group,!g.visible);
            label="切换图层组可见性";
        }else if(action=="ungroup"){
            ungroup(next,group);label="解散图层组";
        }else if(action=="move"){
            assignGroup(next,ids,group);label=group.isNull()?"移到最外层":"移动到图层组";
        }else if(action=="matchView"){
            if(index==next.mapIndex)return;
            auto extent=canvas->view();
            const auto crs=next.crs;
            switchMap(next,index);
            if(crs.isEmpty()||next.crs.isEmpty()||!extent.isValid()||next.layers.isEmpty())
                problem("请选择带有坐标系和数据的地图。");
            if(!sameCrs(crs,next.crs))extent=Transform(crs,next.crs)(extent);
            if(!extent.isValid()||!extent.intersects(allBounds(next)))
                problem("当前范围与目标地图中的可见数据没有重叠。可以先切换过去并缩放至全图。");
            next.view=fitBounds(extent,canvas->size());
            commit(std::move(next),"在另一张地图查看此范围",-1,true);
            return;
        }else if(action=="copyNewMap"){
            bool ok=false;
            const auto enteredName=QInputDialog::getText(this,"复制到新地图","新地图名称",
                QLineEdit::Normal,availableMapName(project),&ok);
            if(!ok)return;
            const int origin=next.mapIndex;
            appendMap(next,enteredName,false);
            switchMap(next,origin);
            copyLayersToMap(next,next.mapCount()-1,ids);
            switchMap(next,next.mapCount()-1);
            label="复制图层到新地图";
        }else if(action=="copyToMap"){
            copyLayersToMap(next,index,ids);label="复制图层到其他地图";
        }else if(action=="solo"){
            isolateLayers(next,ids);label="单独查看所选图层";
        }else if(action=="multiToggle"){
            bool show=false;
            for(const auto& l:project.layers)if(ids.contains(l.id)&&!l.shown())show=true;
            for(const auto& id:ids)if(show)revealLayer(next,id);
            if(!show)for(auto& l:next.layers)if(ids.contains(l.id))l.visible=false;
            label="批量切换显示";
        }else if(action=="removeLayers"){
            if(ids.isEmpty()||!confirm(this,"移除图层",QString("从当前地图移除 %1 个图层？原始文件保留，可撤销。").arg(ids.size()),"移除"))return;
            next.layers.removeIf([&](const Layer& l){return ids.contains(l.id);});
            if(next.layers.isEmpty()){next.view={};next.crs={};next.active={};}
            label="移除多个图层";
        }else return;
        const bool empty=next.layers.isEmpty();
        commit(std::move(next),label,-1,empty);
        if(action=="copyToMap")notify(QString("已将 %1 个图层复制到「%2」").arg(ids.size()).arg(mapAt(project,index).mapName));
    });
}
} // namespace mygis
