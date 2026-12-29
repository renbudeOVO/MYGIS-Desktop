#include "ui/layers.h"
#include "ui/widgets.h"
#include "core/project.h"
#include "core/geo.h"
#include "analysis/raster.h"
#include <QSlider>
#include <QTreeWidget>
#include <QMenu>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QMouseEvent>
#include <QLineEdit>
#include <QTimer>
#include <QScrollBar>
#include <QApplication>
#include <QHeaderView>
#include <QSignalBlocker>
#include <QDropEvent>

namespace mygis {
namespace {
enum Role {Id=Qt::UserRole+1, IsGroup, Visible, Kind, Color, Summary, ParentEnabled, Palette, Current, Tags};
QUuid key(QTreeWidgetItem* item){return item?item->data(0,Id).toUuid():QUuid{};}
bool group(QTreeWidgetItem* item){return item&&item->data(0,IsGroup).toBool();}
void checkbox(QPainter& p,int x,int y,bool checked,bool subdued) {
    p.save();p.translate(x,y);
    const QColor ink=subdued?"#90a4a8":"#108374";
    p.setPen(QPen(checked?ink:QColor("#adbec1"),1.2));p.setBrush(checked?ink:QColor("#ffffff"));
    p.drawRoundedRect(QRectF(.5,.5,13,13),3.5,3.5);
    if(checked){
        p.setPen(QPen(Qt::white,1.65,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.drawPolyline(QPolygonF{{3.4,7.1},{6.1,9.4},{10.7,4.6}});
    }
    p.restore();
}
class Painter final:public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem&,const QModelIndex& index)const override {
        return {130,index.data(IsGroup).toBool()?36:34};
    }
    void paint(QPainter* painter,const QStyleOptionViewItem& opt,const QModelIndex& idx)const override {
        auto& p=*painter;p.save();p.setRenderHint(QPainter::Antialiasing);
        p.translate(opt.rect.topLeft());
        const bool header=idx.data(IsGroup).toBool(),on=idx.data(Visible).toBool();
        const bool active=idx.data(Current).toBool();
        const bool selected=opt.state.testFlag(QStyle::State_Selected);
        const bool hover=opt.state.testFlag(QStyle::State_MouseOver);
        const bool muted=!header&&!idx.data(ParentEnabled).toBool();
        const int w=opt.rect.width(),h=opt.rect.height(),m=h/2;
        auto ft=opt.font;ft.setPixelSize(12);
        p.setPen(Qt::NoPen);
        if(header){
            p.setBrush(hover?QColor("#e8f1f0"):QColor("#f2f6f6"));
            p.drawRoundedRect(QRect(4,2,w-8,h-4),7,7);
            const bool open=opt.state.testFlag(QStyle::State_Open);
            icon(open?"chevron":"right","#5d777e").paint(&p,QRect(9,m-7,14,14));
            icon("folder",on?"#24746a":"#859a9e").paint(&p,QRect(27,m-8,16,16));
            ft.setWeight(QFont::DemiBold);p.setFont(ft);
            p.setPen(on?QColor("#294b53"):QColor("#86999d"));
            const int span=std::max(w-116,14);
            p.drawText(QRect(49,0,span,h),Qt::AlignVCenter,p.fontMetrics().elidedText(idx.data().toString(),Qt::ElideRight,span));
            ft.setPixelSize(11);ft.setWeight(QFont::Medium);p.setFont(ft);p.setPen(QColor("#617b82"));
            p.drawText(QRect(w-66,0,30,h),Qt::AlignCenter,QString::number(idx.model()->rowCount(idx)));
            checkbox(p,w-28,m-7,on,false);
            p.restore();return;
        }
        if(active||selected||hover){
            p.setBrush(active?QColor("#dff2ec"):selected?QColor("#e4f0f6"):QColor("#f3f7f8"));
            p.drawRoundedRect(QRect(4,1,w-9,h-2),6,6);
        }
        checkbox(p,10,m-7,on,muted);
        if(!on||muted)p.setOpacity(.52);
        const auto ink=idx.data(Color).value<QColor>();
        const auto colors=idx.data(Palette).value<QVector<QColor>>();
        const auto shape=idx.data(Kind).toString();
        p.setPen(QPen(ink,1.5));p.setBrush(ink);
        if(!colors.isEmpty()){
            const int n=std::min(5,int(colors.size()));
            for(int i=0;i<n;++i){
                int a=18*i/n,b=18*(i+1)/n;
                p.fillRect(32+a,m-6,b-a,12,colors.at(n==1?0:i*(colors.size()-1)/(n-1)));
            }
        } else if(shape=="point"){
            p.drawEllipse(QPoint(41,m),5,5);
            p.setPen(Qt::white);p.setBrush(Qt::NoBrush);p.drawEllipse(QPoint(41,m),4,4);
        }else if(shape=="line"){
            p.setPen(QPen(ink,2.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.drawPolyline(QPolygonF{{32.,m+4.},{37.,m-3.},{44.,m+2.},{50.,m-5.}});
        }else if(shape=="raster"){
            for(int y=0;y<3;++y)for(int x=0;x<3;++x){
                static const QColor palette[]={"#47889b","#78a694","#dcb876","#90be8c","#598767","#517c8a"};
                p.fillRect(33+x*5,m-7+y*5,4,4,palette[(x+3*y)%6]);
            }
        }else if(shape=="label"){
            ft.setPixelSize(14);ft.setBold(true);p.setFont(ft);
            p.drawText(QRect(30,0,22,h),Qt::AlignCenter,"T");
        }else{
            auto fill=ink;fill.setAlphaF(.45f);p.setBrush(fill);p.setPen(QPen(ink.darker(110),1.3));
            p.drawPolygon(QPolygonF{{33.,m-4.},{45.,m-7.},{49.,m+4.},{38.,m+7.},{33.,m+3.}});
        }
        const auto info=idx.data(Summary).toString();
        ft.setPixelSize(11);ft.setWeight(QFont::Normal);p.setFont(ft);
        int sw=p.fontMetrics().horizontalAdvance(info)+4;
        if(sw>w-135)sw=0;
        p.setPen(active?QColor("#258477"):QColor("#768c92"));
        if(sw)p.drawText(QRect(w-sw-13,0,sw,h),Qt::AlignRight|Qt::AlignVCenter,info);
        ft.setPixelSize(13);ft.setWeight(active?QFont::DemiBold:QFont::Normal);p.setFont(ft);
        p.setPen(active?QColor("#075f56"):QColor("#263f4a"));
        const int span=std::max(20,w-sw-72);
        p.drawText(QRect(58,0,span,h),Qt::AlignVCenter,p.fontMetrics().elidedText(idx.data().toString(),Qt::ElideMiddle,span));
        p.restore();
    }
};
class LayerTreeWidget final:public QTreeWidget {
public:
    std::function<void(QTreeWidgetItem*)> toggle;
    std::function<void()> changed;
    bool moving=false;
    void mousePressEvent(QMouseEvent* e)override{
        auto* item=itemAt(e->pos());
        if(e->button()==Qt::LeftButton&&item){
            const int x=e->pos().x()-visualItemRect(item).left();
            if(group(item)){
                if(e->pos().x()>=viewport()->width()-36){toggle(item);return;}
                if(x<26){item->setExpanded(!item->isExpanded());return;}
            }else if(x<28){toggle(item);return;}
        }
        QTreeWidget::mousePressEvent(e);
    }
    void keyPressEvent(QKeyEvent* e) override {
        if (e->key()==Qt::Key_Space&&currentItem()){toggle(currentItem());return;}
        QTreeWidget::keyPressEvent(e);
    }
    void dropEvent(QDropEvent* e)override {
        if(e->source()!=this){e->ignore();return;}
        auto* target=itemAt(e->position().toPoint());
        for(auto* source:selectedItems())if(group(source)){
            // A group is always a root. Reject drops that create an invisible
            // level, including a group dropped on its own child.
            if(target&&(target->parent()||dropIndicatorPosition()==OnItem)){e->ignore();return;}
        }
        moving=true;
        {QSignalBlocker lock(this);QTreeWidget::dropEvent(e);}
        moving=false;
        if(e->isAccepted())changed();
    }
};
} // namespace

LayersPane::LayersPane(Project& p):project(p) {
    setObjectName("panel");setMinimumWidth(216);setMaximumWidth(455);
    auto* body=column(this,0,0);
    auto* header=row();header->setContentsMargins(15,10,9,6);
    header->addWidget(text("图层","heading"));
    count=text("0","badge");count->setFixedHeight(21);header->addWidget(count,0,Qt::AlignVCenter);header->addStretch();
    auto* create=tool("group","","新建或整理图层组");create->setObjectName("layerGroups");
    auto* add=tool("plus","","添加数据");
    auto* more=tool("more","","图层操作");
    for(auto* item:{create,add,more}){item->setFixedSize(28,28);header->addWidget(item);}
    body->addLayout(header);
    auto* search=row();search->setContentsMargins(12,0,12,8);
    filter=new QLineEdit;filter->setPlaceholderText("筛选图层或分组");filter->setObjectName("search");
    filter->setClearButtonEnabled(true);filter->addAction(icon("search","#7b9096"),QLineEdit::LeadingPosition);
    search->addWidget(filter);body->addLayout(search);
    auto* tree=new LayerTreeWidget;
    list=tree;list->setObjectName("layers");
    list->setItemDelegate(new Painter(list));list->setHeaderHidden(true);
    list->setRootIsDecorated(false);list->setIndentation(15);
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);list->setMouseTracking(true);
    list->setDragDropMode(QAbstractItemView::InternalMove);list->setDefaultDropAction(Qt::MoveAction);
    list->setDragDropOverwriteMode(false);list->setDropIndicatorShown(true);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    list->setExpandsOnDoubleClick(false);list->setFocusPolicy(Qt::StrongFocus);
    body->addWidget(list,1);
    body->addWidget(divider());
    auto* actions=row();actions->setContentsMargins(10,4,10,4);actions->setSpacing(1);
    for(const auto& v:QVector<QStringList>{{"up","上移一层","up"},{"down","下移一层","down"},
          {"zoom","缩放到图层","zoom"},{"maps","复制图层到其他地图","copyToMap"},
          {"trash","移除图层","remove"}}){
        auto* b=tool(v[0],{},v[1]);actions->addWidget(b,1);
        connect(b,&QToolButton::clicked,this,[this,v,b]{
            const auto ids=selectedIds();
            if(v[2]=="copyToMap"){
                if(ids.isEmpty())return;
                QMenu popup(this);
                for(int i=0;i<project.mapCount();++i)if(i!=project.mapIndex){
                    auto* a=popup.addAction(icon("maps"),mapAt(std::as_const(project),i).mapName);
                    connect(a,&QAction::triggered,this,[this,i,ids]{emit manage("copyToMap",{},ids,i);});
                }
                popup.addAction(icon("plus"),"复制到新地图",this,[this,ids]{emit manage("copyNewMap",{},ids,-1);});
                popup.exec(b->mapToGlobal(QPoint{0,b->height()}));return;
            }
            if(v[2]=="remove"&&ids.size()>1){emit manage("removeLayers",{},ids,-1);return;}
            emit command(v[2]);
        });
    }
    body->addLayout(actions);body->addWidget(divider());
    auto* control=column(nullptr,0,6);control->setContentsMargins(14,9,14,12);
    auto* slide=row();slide->addWidget(text("不透明度","muted"));slide->addStretch();
    opacityText=text("100%","muted");slide->addWidget(opacityText);control->addLayout(slide);
    opacity=new QSlider(Qt::Horizontal);opacity->setRange(0,100);control->addWidget(opacity);
    description=text({},"muted");description->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    description->setMinimumHeight(19);control->addWidget(description);
    auto* bottom=row();
    auto* style=button("样式与标注","palette");auto* info=button("详情","info");
    style->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    info->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    bottom->addWidget(style,3);bottom->addWidget(info,2);control->addLayout(bottom);body->addLayout(control);

    connect(add,&QToolButton::clicked,this,[this]{emit command("import");});
    connect(style,&QPushButton::clicked,this,[this]{emit command("style");});
    connect(info,&QPushButton::clicked,this,[this]{emit command("info");});
    connect(more,&QToolButton::clicked,this,[this,more]{menu(more->mapToGlobal(QPoint{0,more->height()}));});
    connect(create,&QToolButton::clicked,this,[this,create]{
        QMenu popup(this);
        const auto ids=selectedIds();
        popup.addAction(icon("group"),"新建空白组",this,[this]{emit command("newGroup");});
        if(!ids.isEmpty())popup.addAction(icon("layers"),QString("将所选 %1 个图层编组").arg(ids.size()),
            this,[this,ids]{emit manage("groupSelection",{},ids,-1);});
        popup.addAction(icon("spark"),"按数据类型自动整理",this,[this]{emit command("autoGroup");});
        popup.addSeparator();
        popup.addAction("展开所有分组",list,&QTreeWidget::expandAll);
        popup.addAction("折叠所有分组",list,&QTreeWidget::collapseAll);
        popup.exec(create->mapToGlobal(QPoint{0,create->height()}));
    });
    connect(filter,&QLineEdit::textChanged,this,[this]{filterItems();});
    connect(opacity,&QSlider::valueChanged,this,[this](int v){
        opacityText->setText(QString::number(v)+"%");if(!updating)emit opacityChanged(v/100.);
    });
    connect(list,&QTreeWidget::itemDoubleClicked,this,[this](auto* item,int){
        if(!group(item))emit command("zoom");
    });
    connect(list,&QTreeWidget::itemClicked,this,[this](auto* item,int){
        if(group(item))item->setExpanded(!item->isExpanded());
    });
    connect(list,&QTreeWidget::currentItemChanged,this,[this,tree](auto* item,auto*){
        if(!updating&&!tree->moving&&item&&!group(item))emit activate(key(item));
    });
    connect(list,&QTreeWidget::customContextMenuRequested,this,[this](QPoint pos){
        auto* item=list->itemAt(pos);
        if(item&&!group(item)&&!item->isSelected())list->setCurrentItem(item);
        menu(list->viewport()->mapToGlobal(pos),item);
    });
    tree->toggle=[this](auto* item){
        if(group(item))emit manage("toggleGroup",key(item),{},-1);
        else if(item->isSelected()&&selectedIds().size()>1)emit manage("multiToggle",{},selectedIds(),-1);
        else emit toggle(key(item));
    };
    tree->changed=[this]{QTimer::singleShot(0,this,[this]{orderFromTree();});};
    auto fold=[this](QTreeWidgetItem* item){
        if(updating||!filter->text().trimmed().isEmpty())return;
        for(auto& g:project.groups)if(g.id==key(item)){g.folded=!item->isExpanded();break;}
    };
    connect(list,&QTreeWidget::itemCollapsed,this,fold);connect(list,&QTreeWidget::itemExpanded,this,fold);
}
QVector<QUuid> LayersPane::selectedIds() const {
    QVector<QUuid> ids;
    for(auto* item:list->selectedItems())if(!group(item)&&!item->isHidden())ids<<key(item);
    if(ids.isEmpty()&&!project.active.isNull())ids<<project.active;
    return ids;
}
void LayersPane::orderFromTree() {
    LayerTree order;
    for(int i=0;i<list->topLevelItemCount();++i) {
        auto* item=list->topLevelItem(i);
        if(!group(item)){order<<LayerBranch{{},{key(item)}};continue;}
        LayerBranch branch{key(item),{}};
        for(int j=0;j<item->childCount();++j) {
            if(group(item->child(j))){refresh();return;}
            branch.children<<key(item->child(j));
        }
        order<<branch;
    }
    emit orderChanged(order);
}
void LayersPane::filterItems(){
    QSignalBlocker blocked(list);
    auto q=filter->text().trimmed();
    list->setDragEnabled(q.isEmpty());
    list->setAcceptDrops(q.isEmpty());
    for(int i=0;i<list->topLevelItemCount();++i){
        auto* root=list->topLevelItem(i);
        bool match=root->data(0,Tags).toString().contains(q,Qt::CaseInsensitive);
        bool show=match;
        for(int j=0;j<root->childCount();++j){
            auto* leaf=root->child(j);
            const bool keep=match||leaf->data(0,Tags).toString().contains(q,Qt::CaseInsensitive);
            leaf->setHidden(!keep);show|=keep;
        }
        root->setHidden(!show);
        if(group(root)){
            bool expanded=true;
            if(q.isEmpty())for(const auto& g:std::as_const(project.groups))
                if(g.id==key(root))expanded=!g.folded;
            root->setExpanded(expanded);
        }
    }
}

void LayersPane::refresh() {
    const bool mapChanged=displayedMap!=project.mapId;
    const QUuid previous=mapChanged?QUuid{}:key(list->currentItem());
    const int scroll=mapChanged?0:list->verticalScrollBar()->value();
    displayedMap=project.mapId;
    QSignalBlocker block(list);
    updating=true;
    if(mapChanged)filter->clear();
    list->clear();rows.clear();
    count->setText(QString::number(project.layers.size()));
    QHash<QUuid,const Layer*> byId;
    QHash<QUuid,const LayerGroup*> groups;
    for(const auto& l:std::as_const(project.layers))byId.insert(l.id,&l);
    for(const auto& g:std::as_const(project.groups))groups.insert(g.id,&g);
    for(const auto& branch:layerTree(project)){
        QTreeWidgetItem* parent=nullptr;
        if(!branch.group.isNull()){
            const auto& g=*groups[branch.group];
            parent=new QTreeWidgetItem(list,{g.name});
            parent->setData(0,Id,g.id);parent->setData(0,IsGroup,true);parent->setData(0,Visible,g.visible);
            parent->setData(0,Tags,g.name);parent->setToolTip(0,g.name+"\n单击展开，右侧控制显示，右键管理分组。");
            parent->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable|Qt::ItemIsDragEnabled|Qt::ItemIsDropEnabled);
        }
        for(auto id:branch.children) {
            const auto& l=*byId[id];
            auto* item=parent?new QTreeWidgetItem(parent):new QTreeWidgetItem(list);
            rows[id]=item;item->setText(0,l.name);
            item->setData(0,Id,l.id);item->setData(0,Visible,l.visible);item->setData(0,ParentEnabled,l.groupEnabled);
            item->setData(0,Color,l.symbol.color);
            const auto kind=wkbFlatten(l.data.geometryType);
            const QString shape=l.raster?"raster":(kind==wkbPoint||kind==wkbMultiPoint)?
                (l.symbol.pointSize==0&&l.symbol.labelField>=0?"label":"point"):
                (kind==wkbLineString||kind==wkbMultiLineString)?"line":"area";
            item->setData(0,Kind,shape);
            const QString summary=layerSummary(l);
            item->setData(0,Tags,l.name+" "+summary+" "+(l.raster?"栅格 影像 "+l.image.driver:QString("矢量")));
            const QString n=l.raster?QString("%1 波段").arg(l.image.bands):
                !l.selected.isEmpty()?QString("已选 %1").arg(l.selected.size()):QLocale(QLocale::Chinese).toString(l.data.features.size());
            item->setData(0,Summary,n);
            auto colors=l.symbol.palette;
            if(l.raster&&(l.rasterStyle.mode=="pseudo"||l.rasterStyle.mode=="relief")){
                const auto ramp=colorTable(l.rasterStyle.ramp,l.rasterStyle.reversed);
                for(int i=0;i<5;++i)colors<<QColor::fromRgb(ramp[i*255/4]);
            }
            item->setData(0,Palette,QVariant::fromValue(colors));
            item->setToolTip(0,l.name+"\n"+summary+"\n"+(l.groupEnabled?"":"分组已隐藏 · ")+
                (l.embedded?QString("随工程保存"):l.source));
            item->setFlags(Qt::ItemIsSelectable|Qt::ItemIsEnabled|Qt::ItemIsDragEnabled);
        }
    }
    filterItems();updating=false;syncSelection();
    list->verticalScrollBar()->setValue(scroll);
    if(!mapChanged&&previous!=project.active&&previous!=QUuid{})revealActive();
}
void LayersPane::revealActive() {
    QTimer::singleShot(0,this,[this]{
        auto* item=rows.value(project.active);if(!item)return;
        if(item->isHidden())filter->clear();
        if(item->parent())item->parent()->setExpanded(true);
        list->scrollToItem(item,QAbstractItemView::EnsureVisible);
    });
}
void LayersPane::syncSelection() {
    updating=true;
    QSignalBlocker block(list);
    for(auto it=rows.constBegin();it!=rows.constEnd();++it)it.value()->setData(0,Current,it.key()==project.active);
    auto* active=rows.value(project.active);
    if(active&&active!=list->currentItem())list->setCurrentItem(active,0,QItemSelectionModel::ClearAndSelect);
    opacity->setEnabled(active);
    if(active) {
        for(const auto& l:std::as_const(project.layers))if(l.id==project.active){
            opacity->setValue(int(std::round(l.opacity*100.)));
            const auto label=layerSummary(l)+"   ·   "+crsId(l.crs());
            description->setText(description->fontMetrics().elidedText(label,Qt::ElideMiddle,
                std::max(170,width()-29)));description->setToolTip(label+"\n"+l.name);
            break;
        }
    }else {description->setText("未选择图层");opacity->setValue(100);}
    list->viewport()->update();updating=false;
}
void LayersPane::menu(const QPoint& pos,QTreeWidgetItem* target) {
    QMenu popup(this);
    auto ids=selectedIds();
    const auto origin=target?key(target):project.active;
    if(group(target)){
        popup.addAction(icon("edit"),"重命名组",this,[this,origin]{emit manage("renameGroup",origin,{},-1);});
        popup.addAction(icon("layers"),"解散分组，保留图层",this,[this,origin]{emit manage("ungroup",origin,{},-1);});
        popup.addAction(target->data(0,Visible).toBool()?"隐藏整组":"显示整组",this,[this,origin]{emit manage("toggleGroup",origin,{},-1);});
        popup.addSeparator();ids.clear();
        for(int i=0;i<target->childCount();++i)ids<<key(target->child(i));
    }else if(!ids.isEmpty()){
        popup.addAction(icon("group"),QString("将所选 %1 个图层编组").arg(ids.size()),this,[this,ids]{emit manage("groupSelection",{},ids,-1);});
        if(!project.groups.isEmpty()){
            auto* move=popup.addMenu(icon("folder"),"移至图层组");
            for(const auto& g:std::as_const(project.groups))move->addAction(g.name,this,[this,ids,id=g.id]{emit manage("move",id,ids,-1);});
            move->addSeparator();
            move->addAction("移出分组并置顶",this,[this,ids]{emit manage("move",{},ids,-1);});
        }
        if(ids.size()>1){
            popup.addAction("批量显示 / 隐藏",this,[this,ids]{emit manage("multiToggle",{},ids,-1);});
            popup.addAction("移除所选图层",this,[this,ids]{emit manage("removeLayers",{},ids,-1);});
        }
    }
    if(!ids.isEmpty()){
        auto* copy=popup.addMenu(icon("maps"),"复制到其他地图");
        for(int i=0;i<project.mapCount();++i)if(i!=project.mapIndex)
            copy->addAction(mapAt(std::as_const(project),i).mapName,this,[this,ids,i]{emit manage("copyToMap",{},ids,i);});
        copy->addAction("新建地图并复制",this,[this,ids]{emit manage("copyNewMap",{},ids,-1);});
    }
    if(group(target)){popup.exec(pos);return;}
    popup.addSeparator();
    if(ids.size()==1){
        for(const auto& item:QVector<QStringList>{{"zoom","缩放到图层","zoom"},{"table","属性表 / 像元统计","table"},
             {"palette","样式与标注","style"},{"swap","卷帘对比","compare"},{"cube","立体地形","relief"},
             {"mountain","地形剖面","profile"},{"layers","复制图层","duplicate"},{"info","图层详情","info"},
             {"edit","重命名","rename"},{"search","条件选择","query"},{"globe","指定源坐标系","assign"},
             {"refresh","重新选择编码","encoding"},{"export","导出图层","export"},{"up","移到顶部","top"},
             {"down","移到底部","bottom"},{"trash","移除图层","remove"}}) {
            const auto code=item[2];
            auto it=std::find_if(project.layers.cbegin(),project.layers.cend(),[&](const auto& l){return l.id==project.active;});
            if(it==project.layers.cend())break;
            if(!it->raster&&(code=="relief"||code=="profile"||code=="compare"))continue;
            if(it->raster&&(code=="query"||code=="encoding"))continue;
            popup.addAction(icon(item[0]),item[1],this,[this,code]{emit command(code);});
        }
    }
    popup.addSeparator();
    popup.addAction("全部显示",this,[this]{emit command("showall");});
    popup.addAction("仅显示当前图层",this,[this]{emit command("isolate");});
    popup.addAction("自动整理图层",this,[this]{emit command("autoGroup");});
    popup.exec(pos);
}
} // namespace mygis
