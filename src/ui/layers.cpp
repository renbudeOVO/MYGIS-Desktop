#include "ui/layers.h"
#include "ui/widgets.h"
#include "core/project.h"
#include "core/geo.h"
#include <QSlider>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QMouseEvent>
#include <QLineEdit>
#include <QTimer>
#include <QScrollBar>
#include <QApplication>

namespace mygis {
namespace {
enum Roles {Id=Qt::UserRole+1, Visible, Kind, Color, Summary, Extra};
class RowPainter final : public QStyledItemDelegate {
public:
    explicit RowPainter(QObject* parent):QStyledItemDelegate(parent){}
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override {return {130,55};}
    void paint(QPainter* painter,const QStyleOptionViewItem& opt,const QModelIndex& idx) const override {
        auto& p=*painter;p.save();
        p.setRenderHint(QPainter::Antialiasing,true);
        const auto r=opt.rect;
        const bool checked=idx.data(Visible).toBool();
        const bool selected=opt.state.testFlag(QStyle::State_Selected);
        if(selected||opt.state.testFlag(QStyle::State_MouseOver)) {
            p.setPen(Qt::NoPen);
            p.setBrush(selected?QColor("#e1f3ee"):QColor("#f3f7f8"));
            p.drawRoundedRect(r.adjusted(6,1,-6,-1),7,7);
        }
        p.translate(r.topLeft());
        const QRectF cb(16,20,15,15);
        p.setPen(QPen(checked?QColor("#118577"):QColor("#aab9be"),1.2));
        p.setBrush(checked?QColor("#118577"):QColor("#ffffff"));
        p.drawRoundedRect(cb,3.5,3.5);
        if(checked) {
            p.setPen(QPen(Qt::white,1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.drawPolyline(QPolygonF{{19.5,27.4},{22.2,30.3},{27.8,24.4}});
        }
        if(!checked)p.setOpacity(.60);
        const auto color=idx.data(Color).value<QColor>();
        const auto kind=idx.data(Kind).toString();
        p.setPen(QPen(color,1.35));p.setBrush(color);
        if(kind=="point") {
            p.drawEllipse(QPointF(52,27.5),5.4,5.4);
            p.setPen(Qt::white);p.setBrush(Qt::NoBrush);p.drawEllipse(QPointF(52,27.5),4.2,4.2);
        } else if(kind=="line") {
            p.setPen(QPen(color,2.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.drawPolyline(QPolygonF{{43,32},{49,25},{55,29},{61,21}});
        } else if(kind=="raster") {
            for(int j=0;j<3;++j) for(int i=0;i<3;++i) {
                static const QColor palette[]={"#257677","#499c8c","#d0ad6b","#c4d696","#74ae8e","#41798c"};
                p.fillRect(43+6*i,19+6*j,5,5,palette[(i*2+j*3)%6]);
            }
        } else {
            QColor fill=color;fill.setAlphaF(.46f);
            p.setBrush(fill);p.setPen(QPen(color.darker(115),1.4));
            p.drawPolygon(QPolygonF{{44,23},{56,19},{61,30},{50,36},{43,31}});
        }
        auto font=opt.font;
        font.setPixelSize(13);font.setWeight(selected?QFont::DemiBold:QFont::Medium);p.setFont(font);
        p.setPen(selected?QColor("#075e54"):QColor("#263e47"));
        const int w=std::max(32,r.width()-86);
        p.drawText(QRect(70,7,w,21),Qt::AlignLeft|Qt::AlignVCenter,
            p.fontMetrics().elidedText(idx.data().toString(),Qt::ElideMiddle,w));
        font.setPixelSize(11);font.setWeight(QFont::Normal);p.setFont(font);
        p.setPen(QColor("#5c747d"));
        p.drawText(QRect(70,28,w,18),Qt::AlignLeft|Qt::AlignVCenter,
            p.fontMetrics().elidedText(idx.data(Summary).toString(),Qt::ElideRight,w));
        p.restore();
    }
};
class LayerList : public QListWidget {
public:
    std::function<void(QUuid)> eye;
    void mousePressEvent(QMouseEvent* e) override {
        auto* item=itemAt(e->pos());
        if (e->button()==Qt::LeftButton && e->pos().x()<39 && item) {
            eye(item->data(Id).toUuid());return;
        }
        QListWidget::mousePressEvent(e);
    }
    void keyPressEvent(QKeyEvent* e) override {
        if (e->key()==Qt::Key_Space && currentItem()) {eye(currentItem()->data(Id).toUuid());return;}
        QListWidget::keyPressEvent(e);
    }
};
}

LayersPane::LayersPane(Project& p):project(p) {
    setObjectName("panel");setMinimumWidth(210);setMaximumWidth(450);
    auto* body=column(this,0,0);
    auto* header=row();header->setContentsMargins(17,12,11,9);
    header->addWidget(text("图层","heading"));
    count=text("0","badge");count->setFixedHeight(22);header->addWidget(count,0,Qt::AlignVCenter);header->addStretch();
    auto* add=tool("plus","","添加数据");
    auto* more=tool("more","","图层操作");
    header->addWidget(add);header->addWidget(more);
    body->addLayout(header);
    auto* search=row();search->setContentsMargins(13,0,13,9);
    filter=new QLineEdit;filter->setPlaceholderText("筛选图层");filter->setObjectName("search");
    filter->setClearButtonEnabled(true);
    filter->addAction(icon("search","#7b9096"),QLineEdit::LeadingPosition);
    search->addWidget(filter);body->addLayout(search);
    auto* items=new LayerList;
    list=items;list->setObjectName("layers");
    list->setItemDelegate(new RowPainter(list));
    list->setUniformItemSizes(true);list->setMouseTracking(true);
    list->setDragDropMode(QAbstractItemView::InternalMove);
    list->setDefaultDropAction(Qt::MoveAction);list->setDragDropOverwriteMode(false);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    body->addWidget(list,1);
    body->addWidget(divider());
    auto* actions=row();actions->setContentsMargins(10,5,10,5);actions->setSpacing(1);
    for(const auto& v:QVector<QStringList>{{"up","上移","up"},{"down","下移","down"},{"zoom","缩放到图层","zoom"},
          {"style","设置样式与标注","style"},{"trash","移除图层","remove"}}) {
        auto* b=tool(v[0],{},v[1]);actions->addWidget(b,1);
        connect(b,&QToolButton::clicked,this,[this,v]{emit command(v[2]);});
    }
    body->addLayout(actions);
    body->addWidget(divider());
    auto* control=column(nullptr,14,7);
    auto* slide=row();
    slide->addWidget(text("不透明度","muted"));slide->addStretch();
    opacityText=text("100%","muted");slide->addWidget(opacityText);control->addLayout(slide);
    opacity=new QSlider(Qt::Horizontal);opacity->setRange(0,100);
    control->addWidget(opacity);
    description=text({},"muted",true);description->setMinimumHeight(20);control->addWidget(description);
    auto* bottom=row();
    auto* style=button("样式","style");
    auto* info=button("详情","info");
    bottom->addWidget(style,1);bottom->addWidget(info,1);control->addLayout(bottom);
    body->addLayout(control);
    connect(filter,&QLineEdit::textChanged,this,&LayersPane::filterItems);
    connect(add,&QToolButton::clicked,this,[this]{emit command("import");});
    connect(more,&QToolButton::clicked,this,[this,more]{menu(more->mapToGlobal(QPoint(0,more->height())));});
    connect(info,&QPushButton::clicked,this,[this]{emit command("info");});
    connect(style,&QPushButton::clicked,this,[this]{emit command("style");});
    connect(opacity,&QSlider::valueChanged,this,[this](int x) {
        opacityText->setText(QString::number(x)+"%");
        if (!updating) emit opacityChanged(x/100.);
    });
    connect(list,&QListWidget::currentItemChanged,this,[this](QListWidgetItem* item){
        if (!updating && item) emit activate(item->data(Id).toUuid());
    });
    connect(list,&QListWidget::itemDoubleClicked,this,[this]{emit command("zoom");});
    connect(list,&QListWidget::customContextMenuRequested,this,[this](QPoint pt){
        if (auto* item=list->itemAt(pt)) list->setCurrentItem(item);
        menu(list->viewport()->mapToGlobal(pt));
    });
    connect(list->model(),&QAbstractItemModel::rowsMoved,this,[this]{
        if(updating)return;
        QVector<QUuid> ids;
        for (int i=0;i<list->count();++i) ids<<list->item(i)->data(Id).toUuid();
        QTimer::singleShot(0,this,[this,ids]{emit orderChanged(ids);});
    });
    items->eye=[this](QUuid id){emit toggle(id);};
    refresh();
}
void LayersPane::filterItems() {
    const auto q=filter->text().trimmed();
    for(int i=0;i<list->count();++i) list->item(i)->setHidden(!list->item(i)->text().contains(q,Qt::CaseInsensitive));
    list->setDragEnabled(q.isEmpty());
}
void LayersPane::refresh() {
    updating=true;
    auto previous=list->currentItem()?list->currentItem()->data(Id).toUuid():QUuid{};
    const int scroll=list->verticalScrollBar()->value();
    list->clear();count->setText(QString::number(project.layers.size()));
    for(const auto& l:project.layers) {
        auto* item=new QListWidgetItem(l.name,list);
        item->setData(Id,l.id);item->setData(Visible,l.visible);
        item->setData(Color,l.symbol.palette.isEmpty()?l.symbol.color:l.symbol.palette.first());
        const auto kind=wkbFlatten(l.data.geometryType);
        item->setData(Kind,l.raster?"raster":(kind==wkbPoint||kind==wkbMultiPoint)?"point":
                      (kind==wkbLineString||kind==wkbMultiLineString)?"line":"area");
        item->setData(Summary,layerSummary(l)+(l.selected.isEmpty()?QString():QString(" · 选中 %1").arg(l.selected.size())));
        item->setToolTip(l.name+"\n"+(l.embedded?QString("随工程保存"):l.source));
        item->setFlags(item->flags()&~Qt::ItemIsDropEnabled);
    }
    filterItems();
    updating=false;
    syncSelection();
    list->verticalScrollBar()->setValue(scroll);
    if(previous!=project.active)revealActive();
}
void LayersPane::revealActive() {
    QTimer::singleShot(0,this,[this]{
        const auto* item=list->currentItem();
        if(item&&!item->isHidden())list->scrollToItem(item,QAbstractItemView::EnsureVisible);
    });
}
void LayersPane::syncSelection() {
    updating=true;
    int idx=-1;
    for(int i=0;i<project.layers.size();++i) if(project.layers.at(i).id==project.active) idx=i;
    list->setCurrentRow(idx);
    opacity->setEnabled(idx>=0);
    if(idx>=0) {
        const auto& l=project.layers.at(idx);
        opacity->setValue(int(std::round(l.opacity*100.)));
        description->setText(crsId(l.crs())+"   ·   "+(l.embedded?"随工程保存":(l.raster?l.image.driver:"外部数据")));
    } else {description->setText("未选择图层");opacity->setValue(100);}
    updating=false;
}
void LayersPane::menu(const QPoint& pos) {
    QMenu popup(this);
    for(const auto& item:QVector<QStringList>{{"zoom","缩放到图层","zoom"},{"table","属性表 / 像元统计","table"},
        {"style","样式与标注","style"},{"swap","卷帘对比","compare"},{"mountain","地形剖面","profile"},{"layers","复制图层","duplicate"},{"info","图层详情","info"},{"edit","重命名","rename"},
        {"search","条件选择","query"},{"globe","指定源坐标系","assign"},{"refresh","重新选择编码","encoding"},{"export","导出图层","export"},
        {"up","移到顶部","top"},{"down","移到底部","bottom"},{"trash","移除图层","remove"}}) {
        auto* a=popup.addAction(icon(item[0]),item[1]);a->setData(item[2]);
        a->setEnabled(!project.active.isNull());
    }
    popup.addSeparator();
    popup.addAction("全部显示")->setData("showall");popup.addAction("仅显示当前图层")->setData("isolate");
    if(auto* picked=popup.exec(pos)) emit command(picked->data().toString());
}
}
