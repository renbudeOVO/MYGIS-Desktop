#include "ui/layout_check_dialog.h"
#include "ui/widgets.h"
#include <QCheckBox>
#include <QDialog>
#include <QScreen>
#include <QScrollArea>
#include <QPainter>
#include <QPixmap>
#include <QMap>
#include <algorithm>

namespace mygis {
namespace {
QString labelFor(CheckLevel kind){
    if(kind==CheckLevel::Drawing)return "绘制提醒";
    if(kind==CheckLevel::Review)return "建议核对";
    return "可选";
}
QString colorFor(CheckLevel kind){
    if(kind==CheckLevel::Drawing)return "#a24124";
    if(kind==CheckLevel::Review)return "#905818";
    return "#34685e";
}
class Proof final:public QWidget{
    QImage original,mono;
    QVector<QPair<QRectF,QColor>> marks;
public:
    bool gray=false;
    Proof(const QImage& image,const QMap<QString,QRectF>& rects,const QVector<LayoutCheck>& items,
          QSizeF page):original(image),mono(image.convertToFormat(QImage::Format_Grayscale8)){
        setMinimumHeight(166);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        for(const auto& item:items){
            if(marks.size()>=9)break;
            auto r=rects.value(item.target);
            if(!r.isValid()||item.level==CheckLevel::Optional)continue;
            QRectF b(r.left()/page.width(),r.top()/page.height(),r.width()/page.width(),r.height()/page.height());
            if(std::any_of(marks.cbegin(),marks.cend(),[&](const auto& m){return m.first==b;}))continue;
            marks.append(qMakePair(b,QColor(colorFor(item.level))));
        }
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::SmoothPixmapTransform);p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),QColor("#e6eeee"));
        auto box=rect().adjusted(13,13,-13,-13);
        QRect target(QPoint{},original.size().scaled(box.size(),Qt::KeepAspectRatio));target.moveCenter(box.center());
        p.fillRect(target.translated(1,2),QColor("#b8c7c8"));
        p.drawImage(target,gray?mono:original);
        for(const auto& [r,tone]:marks){
            const QRectF item(target.x()+r.x()*target.width(),target.y()+r.y()*target.height(),r.width()*target.width(),r.height()*target.height());
            p.setPen(QPen(QColor(255,255,255,210),3.3));p.drawRect(item);
            p.setPen(QPen(tone,1.7,Qt::DashLine));p.drawRect(item);
        }
    }
};
}
QString reviewSheet(QWidget* host,const Layout& page,const QVector<LayoutCheck>& checks,const QImage& thumbnail){
    QString target;
    QDialog dlg(host);dlg.setWindowTitle("排版检查");dlg.setObjectName("sheetReview");
    QMap<QString,QString> names{{"marks","手工标注"},{"page","版式"},{"dpi","输出精度"}};
    QMap<QString,QRectF> rects;
    for(const auto& part:layoutParts(page)){
        names[part.key]=part.name;
        if(part.enabled)rects[part.key]=part.bounds;
    }
    const int count=int(std::count_if(checks.cbegin(),checks.cend(),[](const auto& item){
        return item.level!=CheckLevel::Optional;
    }));
    auto* layout=column(&dlg,0,0);
    auto* head=panel();auto* bar=row(head,14,9);bar->addWidget(glyph("check","#08796c",21));
    bar->addWidget(text("排版检查","heading"));
    bar->addWidget(text(count?QString("%1 项需留意").arg(count):"未发现明显问题","badge"));
    bar->addStretch();
    const auto mm=sheetMM(page);
    bar->addWidget(text(QString("%1  ·  %2 × %3 mm  ·  %4 dpi").arg(page.format.toUpper())
        .arg(mm.width()).arg(mm.height()).arg(page.dpi),"muted"));
    layout->addWidget(head);layout->addWidget(divider());
    auto* body=row(nullptr,0,0);layout->addLayout(body,1);
    auto* col=panel();auto* left=column(col,16,10);
    auto* caption=row();caption->addWidget(text("检查当前页","label"));caption->addStretch();
    auto* gray=new QCheckBox("灰度试看");gray->setObjectName("proofGray");
    gray->setChecked(page.grayscale);gray->setEnabled(!page.grayscale);
    caption->addWidget(gray);left->addLayout(caption);
    auto* picture=new Proof(thumbnail,rects,checks,sheetSize(page));picture->gray=page.grayscale;
    QObject::connect(gray,&QCheckBox::toggled,&dlg,[picture](bool v){picture->gray=v;picture->update();});
    left->addWidget(picture,1);
    left->addWidget(text("虚线提示相关元素。灰度试看只影响左图。打印有数字比例尺的地图时，请选「实际大小」。","muted",true));
    body->addWidget(col,43);body->addWidget(divider(true));
    auto* area=new QScrollArea;area->setWidgetResizable(true);area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* sheet=new QWidget;auto* list=column(sheet,14,10);
    if(!count){
        auto* pass=panel("hint");auto* inner=column(pass,13,7);
        inner->addWidget(text("本次预览未发现常见的排版问题","label",true));
        inner->addWidget(text("已检查文字和图例能否放下、元素是否相互遮挡，以及部分文字和底色的对比。","muted",true));
        list->addWidget(pass);
    }
    for(const auto& issue:checks){
        auto* card=panel("surface");auto* stack=column(card,12,4);
        auto* title=row();auto* flag=text(labelFor(issue.level),"badge");
        flag->setStyleSheet("color:"+colorFor(issue.level)+";background:"+
            (issue.level==CheckLevel::Optional?"#e6f3ef":"#fff1df")+";");
        title->addWidget(flag);title->addWidget(text(names.value(issue.target,"版式"),"label"));title->addStretch();
        auto* go=button("定位","right","link");go->setProperty("action","locate-"+issue.target);
        go->setAccessibleName("定位到"+names.value(issue.target));title->addWidget(go);
        QObject::connect(go,&QPushButton::clicked,&dlg,[&,where=issue.target]{target=where;dlg.accept();});
        stack->addLayout(title);stack->addWidget(text(issue.message,"",true));
        list->addWidget(card);
    }
    if(!count){
        list->addWidget(text("出图前再看一眼","label"));
        list->addWidget(text("用灰度看相邻类别能否分开，核对数据来源、坐标系和比例尺。发布前请用阅读器打开最终文件，放大地名和图例检查。","muted",true));
    }
    list->addStretch();area->setWidget(sheet);body->addWidget(area,57);
    auto* foot=panel("footer");auto* controls=row(foot,12,8);
    controls->addWidget(text("检查基于当前预览，数据精度与文字内容仍需人工核对。","muted",true),1);
    auto* close=button("返回排版",{},"primary");controls->addWidget(close);layout->addWidget(foot);
    QObject::connect(close,&QPushButton::clicked,&dlg,&QDialog::reject);
    dlg.resize(QSize(888,542).boundedTo(dlg.screen()->availableGeometry().size()-QSize(50,80)));
    dlg.exec();return target;
}
}
