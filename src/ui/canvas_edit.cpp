#include "ui/canvas.h"
#include "ui/widgets.h"
#include <QPainter>

namespace mygis {
void Canvas::buildEditTools(){
    editAssist=panel("floating");editAssist->setParent(this);
    auto* actions=row(editAssist,5,5);
    editCaption=text("绘制","label");actions->addSpacing(4);actions->addWidget(editCaption);
    snapMode=new QComboBox;snapMode->setObjectName("snapMode");
    snapMode->addItem("捕捉关闭",int(Snap::Off));
    snapMode->addItem("本层顶点",int(Snap::ActiveVertices));
    snapMode->addItem("可见顶点",int(Snap::VisibleVertices));
    snapMode->addItem("可见顶点与边",int(Snap::VisibleEdges));
    snapMode->setAccessibleName("捕捉范围");
    snapMode->setToolTip("优先捕捉 9 个屏幕像素内的顶点，按住 Ctrl 临时捕捉可见顶点与边。坐标系未知时只在本层捕捉。");
    snapMode->setFixedWidth(138);actions->addWidget(snapMode);
    finishPath=tool("check",{},"完成本次绘制    Enter");actions->addWidget(finishPath);
    auto* stop=tool("remove",{},"退出当前工具    Esc");actions->addWidget(stop);
    for(auto* b:{finishPath,stop})b->setFixedSize(30,32);
    connect(finishPath,&QToolButton::clicked,this,[this]{acceptSketch();setFocus();});
    connect(stop,&QToolButton::clicked,this,[this]{clearSketch();emit escape();});
    connect(snapMode,&QComboBox::activated,this,[this]{snapped.reset();setFocus();update();});
    editAssist->move(12,12);editAssist->hide();
}
void Canvas::syncEditTools(){
    if(!editAssist)return;
    QString caption;
    switch(mode){
    case Mode::Vertex:caption="顶点";break;
    case Mode::Point:caption="添点";break;
    case Mode::Line:caption="画线";break;
    case Mode::Polygon:caption="画面";break;
    case Mode::Distance:caption="测距";break;
    case Mode::Area:caption="测面";break;
    default:break;
    }
    if(caption.isEmpty()||finished){editAssist->hide();return;}
    editCaption->setText(caption);
    editCaption->setVisible(width()>355);
    finishPath->setVisible(mode!=Mode::Vertex&&mode!=Mode::Point&&width()>280);
    editAssist->show();editAssist->adjustSize();editAssist->raise();
}
void Canvas::updateSnap(Qt::KeyboardModifiers keys){
    snapped.reset();
    if(!editAssist||editAssist->isHidden()||panning||space||project.layers.isEmpty())return;
    auto scope=keys.testFlag(Qt::ControlModifier)?Snap::VisibleEdges:Snap(snapMode->currentData().toInt());
    if(scope==Snap::Off || (mode==Mode::Vertex&&!dragging))return;
    snapped=snapTo(project,frame.cache,world(mouse),view().width()*9/width(),scope,mode==Mode::Vertex);
}
QPointF Canvas::cursorPoint()const{
    return snapped?snapped->position:world(mouse);
}
void Canvas::paintSnap(QPainter& p)const{
    if(!snapped||panning||finished)return;
    auto xy=toScreen(view(),size()).map(snapped->position);
    p.save();p.setBrush(Qt::NoBrush);
    for(int i=0;i<2;i++) {
        p.setPen(i?QPen(QColor("#a62a87"),2.4):QPen(Qt::white,5));
        if(snapped->edge)p.drawEllipse(xy,6.5,6.5);
        else p.drawRect(QRectF(xy-QPointF(6,6),QSizeF(12,12)));
    }
    auto font=p.font();font.setPixelSize(12);font.setWeight(QFont::DemiBold);p.setFont(font);
    QString title=(snapped->edge?"边线  ·  ":"顶点  ·  ")+snapped->layer;
    title=p.fontMetrics().elidedText(title,Qt::ElideRight,std::min(208,width()-36));
    int w=p.fontMetrics().horizontalAdvance(title)+20;
    double x=std::clamp(xy.x()+13,5.,double(std::max(5,width()-w-7)));
    QRectF label(x,xy.y()<45?xy.y()+12:xy.y()-38,w,25);
    p.setPen(QPen(Qt::white,1));p.setBrush(QColor("#7e256c"));p.drawRoundedRect(label,6,6);
    p.setPen(Qt::white);p.drawText(label,Qt::AlignCenter,title);p.restore();
}
}
