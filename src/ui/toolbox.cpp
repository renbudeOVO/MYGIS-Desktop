#include "ui/tool_finder.h"
#include "ui/task_cards.h"
#include "ui/task_data.h"
#include <QGridLayout>
#include "ui/widgets.h"
#include "core/model.h"
#include <QButtonGroup>
#include <QLineEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QPainter>
#include <QPainterPath>
#include <QKeyEvent>
#include <QSettings>
#include <QTimer>
#include <QMenu>
#include <algorithm>

namespace mygis {
namespace {
const Layer* selected(const Project& p) {
    for(const auto& l:p.layers)if(l.id==p.active)return &l;
    return nullptr;
}
QStringList suggestions(const Layer* l) {
    if(!l)return {"@import","@sample","coordinates"};
    if(l->raster) {
        if(elevationHint(*l))return {"@relief","profile","@style"};
        if(infraredHint(*l))return {"compare","ndvi","convert"};
        return {"@style","stats","convert"};
    }
    switch(wkbFlatten(l->data.geometryType)){
    case wkbPoint:case wkbMultiPoint:return {"buffer","nearby","density"};
    case wkbLineString:case wkbMultiLineString:return {"route","service","geometry"};
    default:return {"geometry","clip","count"};
    }
}
QString shortLabel(const ToolSpec& s) {
    static const QHash<QString,QString> names{
        {"@import","添加数据"},{"@sample","练习地图"},{"coordinates","换算坐标"},
        {"buffer","缓冲区"},{"nearby","找周边"},{"density","热力图"},
        {"route","最短路径"},{"service","可达范围"},{"geometry","算几何"},
        {"stats","统计"},{"profile","剖面"},{"@relief","立体地形"},{"@style","调色"},
        {"compare","卷帘对比"},{"convert","转格式"},{"ndvi","植被指数"},
        {"clip","裁剪"},{"count","点计数"}};
    return names.value(s.id,s.name);
}
QColor tint(const QString& ink,int alpha=23) {
    QColor color(ink);color.setAlpha(alpha);return color;
}
class Suggestion final:public QFrame {
public:
    explicit Suggestion(const Layer* l, const std::function<void(QString)>& use) {
        setObjectName("suggestBox");
        const QString title=l?l->name:"从一份数据开始";
        auto* body=column(this,8,5);
        auto* head=row(nullptr,0,5);
        head->addWidget(glyph(l?"spark":"maps","#11786e",16));
        head->addWidget(text(l?dataKind(*l):QString("开始"),"suggestLabel"));
        auto* caption=text("","suggestTitle");
        caption->setProperty("name",title);caption->setToolTip(title);
        caption->setMinimumWidth(10);caption->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        caption->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        head->addWidget(caption,1);body->addLayout(head);
        auto* choices=row(nullptr,0,4);
        for(const auto& id:suggestions(l))if(auto* s=findTool(id)) {
            auto* b=button(shortLabel(*s),{},"quickChoice");
            b->setToolTip(s->name+"\n"+s->description);b->setAccessibleName(s->name);
            b->setProperty("toolId",id);
            b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            choices->addWidget(b,1);
            connect(b,&QPushButton::clicked,this,[use,id]{use(id);});
        }
        body->addLayout(choices);
    }
    void resizeEvent(QResizeEvent* e) override {
        QFrame::resizeEvent(e);
        if(auto* l=findChild<QLabel*>("suggestTitle"))l->setText(l->fontMetrics().elidedText(
            l->property("name").toString(),Qt::ElideMiddle,std::max(30,width()-133)));
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        auto box=QRectF(rect()).adjusted(.5,.5,-.5,-.5);
        QPainterPath clip;clip.addRoundedRect(box,10,10);p.setClipPath(clip);
        QLinearGradient gradient(0,0,width(),height());
        gradient.setColorAt(0,QColor("#e6f5f1"));gradient.setColorAt(1,QColor("#d8eee7"));
        p.fillRect(rect(),gradient);
        p.setPen(QPen(tint("#64a89c",44),.9));
        for(int i=0;i<11;++i){
            QPainterPath curve;
            curve.moveTo(width()*.32+i*10,-6);
            curve.cubicTo(width()*.64+i*7,35,width()*.12+i*18,29,width()*.80+i*10,height()+9);
            p.drawPath(curve);
        }
    }
};

class Choice final:public QAbstractButton {
    QString label, detail, symbol, color;
    int total=0;
public:
    Choice(const QString& title,const QString& hint,const QString& image,const QString& ink,int count=0)
      :label(title),detail(hint),symbol(image),color(ink),total(count) {
        setAccessibleName(label);setToolTip(label+"\n"+detail);
        setCursor(Qt::PointingHandCursor);setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setFixedHeight(total<0?53:56);
    }
    void keyPressEvent(QKeyEvent* e) override {
        if(e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter)click();
        else QAbstractButton::keyPressEvent(e);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const bool hover=underMouse()||isDown()||hasFocus();
        p.setPen(Qt::NoPen);
        if(hover) {
            p.setBrush(tint(color,isDown()?28:14));
            if(hasFocus())p.setPen(QPen(tint(color,110),1));
            p.drawRoundedRect(rect().adjusted(1,1,-2,-2),8,8);
        }
        const int mid=height()/2;
        p.setPen(Qt::NoPen);
        p.setBrush(tint(color,total<0?15:24));
        p.drawRoundedRect(QRect(6,mid-17,34,34),10,10);
        mygis::icon(symbol,color).paint(&p,QRect(13,mid-10,20,20));
        auto f=font();f.setPixelSize(13);f.setWeight(QFont::DemiBold);p.setFont(f);
        p.setPen(QColor("#193743"));
        int w=std::max(10,width()-50-(total<0?35:(total?43:21)));
        p.drawText(QRect(50,mid-20,w,20),Qt::AlignVCenter,p.fontMetrics().elidedText(label,Qt::ElideRight,w));
        f.setPixelSize(11);f.setWeight(QFont::Normal);p.setFont(f);p.setPen(QColor("#657b83"));
        int hintWidth=std::max(16,width()-50-(total<0?36:18));
        p.drawText(QRect(50,mid+1,hintWidth,18),Qt::AlignVCenter,
                   p.fontMetrics().elidedText(detail,Qt::ElideRight,hintWidth));
        if(total>0){
            p.setPen(QColor("#65808a"));
            p.drawText(QRect(width()-46,mid-20,24,20),Qt::AlignVCenter|Qt::AlignRight,QString::number(total));
        }
        if(total>=0)mygis::icon("right",hover?color:"#93a5ab").paint(&p,QRect(width()-18,mid-8,15,15));
    }
    void resizeEvent(QResizeEvent* e) override {
        QAbstractButton::resizeEvent(e);
        if(auto* b=findChild<QToolButton*>())b->move(width()-32,(height()-b->height())/2);
    }
};
QString colorFor(const QString& id) {
    for(const auto& group:toolCategories())if(group.tools.contains(id))return group.color;
    return "#136f66";
}
} // namespace

Toolbox::Toolbox(const Project& p):project(p) {
    setObjectName("panel");setMinimumWidth(248);setMaximumWidth(480);
    auto* body=column(this,0,0);
    auto* top=column(nullptr,0,9);top->setContentsMargins(14,12,14,0);
    auto* title=row();
    title->addWidget(text("工具箱","heading"));title->addStretch();
    auto* shortcut=text("Ctrl K","keyCap");shortcut->setToolTip("按 Ctrl + K 搜索所有工具");
    auto* close=tool("remove",{},"收起工具箱");close->setFixedSize(24,24);
    title->addWidget(shortcut);title->addWidget(close);top->addLayout(title);
    connect(close,&QToolButton::clicked,this,&Toolbox::closePane);
    search=new QLineEdit;search->setPlaceholderText("描述需求，如「找附近的学校」");
    search->setObjectName("search");search->setMaxLength(160);search->installEventFilter(this);
    search->setClearButtonEnabled(true);search->addAction(icon("search","#54767d"),QLineEdit::LeadingPosition);
    top->addWidget(search);
    auto* segments=row(nullptr,0,0);
    filters=new QButtonGroup(this);
    int idx=0;
    for(auto name:{"按需求","工具分类","我的常用"}) {
        auto* b=button(name,{},"toolTab");b->setCheckable(true);
        b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        filters->addButton(b,idx++);segments->addWidget(b,1);
    }
    filters->button(0)->setChecked(true);
    top->addLayout(segments);body->addLayout(top);body->addWidget(divider());
    scroll=new QScrollArea;scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* content=panel();cards=column(content,0,1);cards->setContentsMargins(10,10,10,9);
    scroll->setWidget(content);body->addWidget(scroll,1);
    pins=QSettings().value("finder/pins").toStringList();
    recent=QSettings().value("finder/recent").toStringList();
    for(auto* list:{&pins,&recent}) {
        list->removeDuplicates();list->removeIf([](const QString& id){return !findTool(id);});
    }
    connect(filters,&QButtonGroup::idClicked,this,[this]{
        section.clear();
        {QSignalBlocker hold(search);search->clear();}
        rebuild();
    });
    connect(search,&QLineEdit::textChanged,this,[this]{rebuild();});
    connect(search,&QLineEdit::returnPressed,this,[this]{
        if(search->text().trimmed().isEmpty())return;
        const auto found=matchingTools(search->text());
        if(!found.isEmpty())activate(found.first()->id);
    });
    sync();
}
void Toolbox::sync() {
    QString key=project.mapId.toString()+project.active.toString();
    for(const auto& l:project.layers)key+=l.id.toString()+l.name+QString::number(l.image.bands)+
        (l.shown()&&l.opacity>0?"+":"-")+QString::number(qHash(l.crs()))+QString::number(int(l.data.geometryType));
    if(key==context)return;
    context=key;
    if(search->text().trimmed().isEmpty()&&filters->checkedId()==0)rebuild(false);
}
void Toolbox::activate(const QString& id) {
    recent.removeAll(id);recent.push_front(id);
    while(recent.size()>8)recent.pop_back();
    QSettings().setValue("finder/recent",recent);
    emit open(id);
    if(filters->checkedId()==2&&search->text().isEmpty())rebuild(false);
}
void Toolbox::detail(const QString& value) {
    if(!value.isEmpty())previousScroll=scroll->verticalScrollBar()->value();
    section=value;rebuild();
    if(value.isEmpty())QTimer::singleShot(0,this,[this]{scroll->verticalScrollBar()->setValue(previousScroll);});
}
bool Toolbox::eventFilter(QObject* obj,QEvent* e) {
    if(obj!=search&&e->type()==QEvent::KeyPress){
        const int code=static_cast<QKeyEvent*>(e)->key();
        if(code==Qt::Key_Escape){focusSearch();if(!search->text().isEmpty())search->clear();else detail({});return true;}
        if(code==Qt::Key_Up||code==Qt::Key_Down){
            QList<QAbstractButton*> buttons;
            for(auto* b:scroll->findChildren<QAbstractButton*>())
                if(b->isVisibleTo(scroll)&&b->objectName().startsWith("action-"))buttons<<b;
            auto* current=qobject_cast<QAbstractButton*>(obj);
            int row=int(buttons.indexOf(current))+(code==Qt::Key_Up?-1:1);
            if(row<0)focusSearch();
            else if(row<buttons.size()){buttons.at(row)->setFocus();scroll->ensureWidgetVisible(buttons.at(row));}
            return true;
        }
    }
    if(obj==search&&e->type()==QEvent::KeyPress) {
        const auto key=static_cast<QKeyEvent*>(e)->key();
        if(key==Qt::Key_Escape){
            if(!search->text().isEmpty())search->clear();
            else if(!section.isEmpty())detail({});
            else emit closePane();
            return true;
        }
        if(key==Qt::Key_Down){
            for(auto* btn:scroll->findChildren<QAbstractButton*>())
                if(!btn->isHidden()&&btn->objectName().startsWith("action-")){
                    btn->setFocus();scroll->ensureWidgetVisible(btn);return true;
                }
        }
    }
    return QFrame::eventFilter(obj,e);
}

void Toolbox::rebuild(bool reset) {
    const int old=scroll->verticalScrollBar()->value();
    while(auto* item=cards->takeAt(0)){
        if(auto* widget=item->widget()){widget->hide();widget->deleteLater();}
        delete item;
    }
    const int group=filters->checkedId();
    const auto q=search->text().trimmed();
    auto header=[&](const QString& t) {
        auto* l=text(t,"finderHeading");l->setContentsMargins(6,9,1,5);cards->addWidget(l);
    };
    auto note=[&](const QString& t) {
        auto* l=text(t,"finderNote",true);
        l->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        l->setContentsMargins(5,5,5,6);cards->addWidget(l);
    };
    auto entry=[&](const QString& id){
        const auto* t=findTool(id);if(!t)return;
        auto* b=new Choice(t->name,t->description,t->icon,colorFor(id),-1);
        b->setObjectName("action-"+t->id);b->installEventFilter(this);
        connect(b,&QAbstractButton::clicked,this,[this,id]{activate(id);});
        auto* fav=tool("star",{},"收藏","favorite");fav->setParent(b);fav->setFixedSize(29,29);
        auto refresh=[this,id,fav]{
            const bool pinned=pins.contains(id);
            fav->setIcon(icon("star",pinned?"#b97214":"#9bafb5"));
            fav->setToolTip(pinned?"取消收藏":"加入我的常用");
            fav->setAccessibleName(fav->toolTip()+findTool(id)->name);
            fav->setCheckable(true);fav->setChecked(pinned);
        };
        refresh();
        connect(fav,&QAbstractButton::clicked,this,[this,id,refresh]{
            if(pins.contains(id))pins.removeAll(id);else pins.prepend(id);
            QSettings().setValue("finder/pins",pins);refresh();
            if(filters->checkedId()==2)rebuild(false);
        });
        cards->addWidget(b);
    };
    auto back=[&](const QString& label){
        auto* b=button(label,"left","finderBack");
        b->setToolTip("返回上一级");connect(b,&QPushButton::clicked,this,[this]{detail({});});cards->addWidget(b);
    };
    if(!q.isEmpty()){
        const auto found=matchingTools(q);
        const auto hint=intentHint(q);
        if(!hint.isEmpty())note(hint);
        if(found.isEmpty()){
            header("换种说法试试");
            note("可以输入想做的事，或点击下方例子。按 Esc 清空关键词。");
            for(auto suggestion:{"数各区学校","去掉县界外的道路","把 Excel 坐标画到地图","哪里最陡","输出带图例的地图"}){
                auto* b=button(suggestion,"search","finderBack");
                connect(b,&QPushButton::clicked,this,[this,suggestion]{search->setText(suggestion);});
                cards->addWidget(b);
            }
        } else {
            header(QString("相关操作  ·  %1").arg(found.size()));
            for(auto* hit:found)entry(hit->id);
        }
    } else if(group==0) {
        if(section.isEmpty()){
            cards->addWidget(new Suggestion(selected(project),[this](QString id){activate(id);}));
            header("你想完成什么？");
            auto* tiles=panel();
            auto* grid=new QGridLayout(tiles);grid->setContentsMargins(0,0,0,0);
            grid->setHorizontalSpacing(7);grid->setVerticalSpacing(7);
            int index=0;
            for(const auto& id:QStringList{"xy","align","clip","near","route","terrain","satellite","design"}){
                for(const auto& task:taskPaths())if(task.id==id){
                    auto* b=taskCard(task);
                    connect(b,&QAbstractButton::clicked,this,[this,id]{detail(id);});
                    grid->addWidget(b,index/2,index%2);++index;
                }
            }
            cards->addWidget(tiles);
            header("更多常见问题");
            for(const auto& task:taskPaths())if(task.id=="count"||task.id=="convert"){
                auto* b=new Choice(task.title,task.subtitle,task.icon,task.color);
                b->setObjectName("path-"+task.id);
                connect(b,&QAbstractButton::clicked,this,[this,id=task.id]{detail(id);});
                cards->addWidget(b);
            }
            auto* help=button("打开中文教程","book","link");
            connect(help,&QPushButton::clicked,this,[this]{emit open("@help");});cards->addWidget(help);
        } else for(const auto& task:taskPaths())if(task.id==section){
            back("全部需求");header(task.title);note(task.intro);
            const auto needs=taskInputs(project,task.id);
            if(!needs.isEmpty()){
                auto* checkBox=new QFrame;checkBox->setObjectName("taskInputs");
                auto* results=column(checkBox,9,5);
                bool missing=false;
                auto* intro=row(nullptr,0,3);
                intro->addWidget(text("当前地图可选数据","suggestTitle"));intro->addStretch();
                intro->addWidget(text("点击选中","taskHint"));results->addLayout(intro);
                for(const auto& req:needs){
                    if(!req.layer.isNull()){
                        auto* rowBox=row(nullptr,0,4);
                        rowBox->addWidget(text(req.role,"taskHint"));
                        bool active=req.layer==project.active;
                        auto* pick=button("",active?"check":"layers","quickChoice");
                        pick->setProperty("requestId",req.id);
                        pick->setProperty("layer",req.layer);
                        pick->setText(pick->fontMetrics().elidedText(req.name,Qt::ElideMiddle,
                            std::max(84,width()-166)).replace("&","&&"));
                        pick->setAccessibleName("选中"+req.role+" "+req.name);
                        pick->setToolTip(req.name+(active?" · 当前图层":" · 点击选中此图层")+"\n类型与名称仅供参考，请核实数据内容。");
                        pick->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
                        rowBox->addWidget(pick,1);
                        connect(pick,&QAbstractButton::clicked,this,[this,id=req.layer]{emit chooseLayer(id);});
                        results->addLayout(rowBox);
                    } else missing=true;
                    if(!req.hint.isEmpty()){
                        auto* message=text((req.layer.isNull()?req.role+" · ":"")+req.hint,
                            req.layer.isNull()||req.caution?"taskWarning":"taskHint",true);
                        message->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
                        results->addWidget(message);
                    }
                }
                if(missing){
                    auto* actions=row(nullptr,0,5);
                    for(auto id:QStringList{"@import","@sample"}){
                        auto* b=button(id=="@import"?"添加数据":"打开练习地图",{},"quickChoice");
                        b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
                        b->setProperty("sourceAction",id);
                        connect(b,&QPushButton::clicked,this,[this,id]{activate(id);});actions->addWidget(b,1);
                    }
                    results->addLayout(actions);
                }
                cards->addWidget(checkBox);
            }
            const QHash<QString,QStringList> modes{
                {"near",{"直线距离","画覆盖区","生成代表点","沿道路"}},
                {"clip",{"裁矢量","裁影像","直接框选","保留整条"}},
                {"route",{"点到点","一片区域","查看结果"}},
                {"terrain",{"立体预览","平面阴影","地形分析","沿线起伏"}},
                {"satellite",{"预处理","看植被","找水体","分区汇总"}},
                {"align",{"先检查","缺定义","矢量换算","栅格换算","无定位"}},
                {"count",{"按位置","按字段","更多属性","结果制图"}},
                {"convert",{"单张","批量","波段顺序","像元大小"}}
            };
            int i=0;
            const auto labels=modes.value(task.id);
            header(labels.isEmpty()?"建议步骤":"按情况选用");
            for(const auto& step:task.steps){
                auto badge=labels.value(i,QString("%1").arg(i+1,2,10,QChar('0')));++i;
                auto* l=text(badge+"   "+step.instruction,"stepNote",true);
                l->setContentsMargins(6,8,5,2);l->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
                cards->addWidget(l);entry(step.id);cards->addWidget(divider());
            }
        }
    } else if(group==1){
        if(section.isEmpty()) {
            for(const auto& g:toolCategories()) {
                if(g.id=="prepare")header("开始工作");
                if(g.id=="distance")header("空间分析与编辑");
                if(g.id=="raster")header("遥感与地形");
                if(g.id=="design")header("完成地图");
                auto* b=new Choice(g.label,g.examples,g.icon,g.color,int(g.tools.size()));
                b->setObjectName("category-"+g.id);
                connect(b,&QAbstractButton::clicked,this,[this,id=g.id]{detail(id);});
                cards->addWidget(b);
            }
        } else for(const auto& g:toolCategories())if(g.id==section){
            back("全部分类");header(g.label+"  ·  "+QString::number(g.tools.size()));
            for(const auto& id:g.tools)entry(id);
        }
    } else {
        header("收藏  ·  "+QString::number(pins.size()));
        if(pins.isEmpty())note("在搜索结果或工具分类中点击星标，把常用工具留在这里。");
        for(const auto& id:pins)entry(id);
        cards->addSpacing(7);cards->addWidget(divider());header("最近打开");
        if(recent.isEmpty())note("最近打开的工具会出现在这里。");
        for(const auto& id:recent)entry(id);
        if(!recent.isEmpty()){
            auto* clear=button("清除最近记录",{},"link");cards->addWidget(clear);
            connect(clear,&QPushButton::clicked,this,[this]{
                recent.clear();QSettings().remove("finder/recent");rebuild();
            });
        }
    }
    cards->addStretch();
    scroll->verticalScrollBar()->setValue(reset?0:old);
}
void Toolbox::focusSearch() {search->setFocus();search->selectAll();}
void Toolbox::showGroup(int index) {if(auto* b=filters->button(index))b->click();}
} // namespace mygis
