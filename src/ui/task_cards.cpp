#include "ui/task_cards.h"
#include "ui/tool_finder.h"
#include <QAbstractButton>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>

namespace mygis {
namespace {
// Diagrams use a 136 × 36 coordinate system so they stay crisp at all Windows display scales.
QColor wash(QColor base, int amount) {
    return QColor::fromRgbF(1-(1-base.redF())*amount/100,1-(1-base.greenF())*amount/100,
                             1-(1-base.blueF())*amount/100);
}
void sketch(QPainter& p, const QString& id, QColor ink) {
    const QColor light=wash(ink,15), mid=wash(ink,37), deep=wash(ink,64);
    const QColor paper("#ffffff"), gold("#ea953b");
    p.fillRect(QRectF(0,0,136,36),light);
    auto line=[&](QColor c,qreal w) {p.setPen(QPen(c,w,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));};
    auto dot=[&](double x,double y,QColor c,double r=2.7){
        line(paper,1.3);p.setBrush(c);p.drawEllipse(QPointF(x,y),r,r);
    };
    auto shape=[&](QColor c,QPolygonF poly) {p.setBrush(c);p.setPen(Qt::NoPen);p.drawPolygon(poly);};
    auto street=[&](int dx){
        p.save();p.translate(dx,0);p.rotate(-15);p.setBrush(Qt::NoBrush);
        line(paper,1.7);
        for(int i=-1;i<11;++i)p.drawLine(i*17,-10,i*17,100);
        for(int i=0;i<8;++i)p.drawLine(-15,i*12,165,i*12);
        p.restore();
    };
    auto pin=[&](double x,double y,QColor c){
        p.save();p.translate(x,y);
        p.setBrush(c);line(paper,1.25);
        QPainterPath a;a.moveTo(0,0);a.cubicTo(-1,-2,-7.4,-7.8,-7.4,-12);
        a.cubicTo(-7.4,-22,7.4,-22,7.4,-12);a.cubicTo(7.4,-7.8,1,-2,0,0);p.drawPath(a);
        p.setBrush(paper);p.setPen(Qt::NoPen);p.drawEllipse(QPointF(0,-12),2.65,2.65);p.restore();
    };
    if(id=="xy"){
        street(58);
        p.setPen(Qt::NoPen);p.setBrush(paper);p.drawRoundedRect(QRectF(13,5,39,26),3,3);
        p.setBrush(ink);p.drawRoundedRect(QRectF(13,5,39,7),2,2);
        line(mid,1.35);
        for(int i: {17,23,28}){
            p.drawLine(17,i,22,i);p.drawLine(27,i,34,i);p.drawLine(39,i,47,i);
        }
        line(ink,2);p.drawLine(59,18,75,18);p.drawLine(71,14,75,18);p.drawLine(71,22,75,18);
        dot(91,25,ink);dot(116,15,ink);pin(103,26,gold);
    } else if(id=="align"){
        p.save();p.translate(45,21);p.rotate(-16);
        p.setBrush(wash(ink,6));line(deep,1);
        p.drawRect(QRectF(-22,-12,44,24));
        for(int i=0;i<4;++i)p.drawLine(i*11-22,-12,i*11-22,12);
        p.drawLine(-22,0,22,0);p.restore();
        p.setBrush(QColor(255,255,255,190));line(ink,1.5);p.drawRect(QRectF(66,4,45,25));
        line(mid,1);p.drawLine(81,5,81,28);p.drawLine(96,5,96,28);p.drawLine(67,17,110,17);
        line(ink,1.7);p.drawLine(48,17,73,17);p.drawLine(69,13,73,17);p.drawLine(69,21,73,17);
        p.setBrush(Qt::NoBrush);line(gold,1.8);p.drawEllipse(QPointF(96,17),6.6,6.6);
        p.drawLine(96,8,96,26);p.drawLine(87,17,105,17);
    } else if(id=="clip"){
        street(2);
        QPolygonF area{{20,17},{44,2},{66,11},{85,4},{113,13},{103,28},{80,34},{59,25},{39,36}};
        shape(mid,area);
        p.save();p.setClipRect(QRectF(47,5,47,26),Qt::IntersectClip);
        shape(deep,area);line(paper,1.6);p.drawLine(24,34,104,5);p.drawLine(48,2,86,35);p.restore();
        p.setBrush(Qt::NoBrush);p.setPen(QPen(ink,1.5,Qt::DashLine));p.drawRect(QRectF(47,5,47,26));
        for(int x:{47,94})for(int y:{5,31})dot(x,y,ink,2.4);
    } else if(id=="near"){
        street(5);
        p.setBrush(QColor(56,165,145,63));line(deep,1.1);
        for(auto c:{QPointF(29,15),QPointF(53,20),QPointF(107,10)})p.drawEllipse(c,15.5,15.5);
        for(auto c:{QPointF(29,15),QPointF(53,20),QPointF(107,10)})dot(c.x(),c.y(),ink,3.5);
        pin(82,29,gold);
    } else if(id=="route"){
        street(5);line(paper,4);
        p.drawLine(-2,34,137,9);p.drawLine(30,-1,61,37);p.drawLine(58,40,84,-2);
        QPolygonF way{{19,27},{44,21},{55,29},{66,26},{78,9},{93,6},{104,20},{117,17}};
        p.setBrush(Qt::NoBrush);line(paper,5.8);p.drawPolyline(way);line(ink,3);p.drawPolyline(way);
        dot(19,27,ink,4.6);dot(66,26,deep,3.2);dot(117,17,gold,4.6);
    } else if(id=="terrain"){
        p.setBrush(QColor("#f8c976"));p.setPen(Qt::NoPen);p.drawEllipse(QPointF(101,11),6,6);
        shape(mid,{{-2,30},{25,17},{36,20},{50,12},{77,30},{109,19},{139,29},{139,39},{-2,39}});
        shape(deep,{{8,36},{36,14},{63,36}});
        shape(ink,{{36,14},{43,29},{51,36},{63,36}});
        shape(wash(ink,55),{{23,36},{71,3},{116,36}});
        shape(ink,{{71,3},{82,28},{77,36},{116,36}});
        shape(paper,{{51,17},{71,3},{88,16},{78,13},{74,17},{68,12},{63,16},{61,13}});
        shape(QColor("#498a7a"),{{78,36},{105,24},{118,28},{136,20},{136,36}});
    } else if(id=="satellite"){
        shape(mid,{{0,0},{47,0},{14,36},{0,36}});
        shape(deep,{{54,0},{84,0},{46,36},{21,36}});
        shape(QColor("#d5bc73"),{{82,0},{118,0},{136,17},{136,36},{43,36}});
        shape(QColor("#75a665"),{{75,8},{112,0},{129,17},{105,27}});
        shape(ink,{{115,36},{136,26},{136,36}});
        line(light,1.2);
        for(int i=0;i<4;++i)p.drawLine(21+6*i,0, 0+6*i,22);
        QPainterPath river;river.moveTo(110,-10);river.cubicTo(127,18,54,5,71,25);river.cubicTo(80,36,31,30,42,44);
        p.setBrush(Qt::NoBrush);line(paper,8);p.drawPath(river);line(QColor("#5299b6"),5.3);p.drawPath(river);
    } else {
        for(int x:{17,24,31}){p.setBrush(wash(ink,30+(x-17)*4));p.setPen(Qt::NoPen);p.drawRoundedRect(QRectF(x,8,5,20),2,2);}
        line(mid,1);p.setBrush(paper);p.drawRoundedRect(QRectF(45,3,50,30),2,2);
        line(ink,1.9);p.drawLine(51,8,70,8);p.fillRect(QRectF(50,12,26,16),QColor("#bfd9c1"));
        shape(QColor("#88b5a4"),{{50,12},{67,12},{58,28},{50,28}});
        line(paper,2);p.drawLine(50,26,76,14);line(QColor("#5a96b4"),2);p.drawLine(56,12,69,28);
        for(int i=0;i<3;++i){line(i==1?gold:ink,1.5);p.drawLine(80,14+6*i,82,14+6*i);line(mid,1.4);p.drawLine(85,14+6*i,90,14+6*i);}
        line(ink,5);p.drawLine(105,24,119,8);
        shape(gold,{{101,29},{103,22},{107,26}});
    }
}

class TaskCard final:public QAbstractButton {
    QString id,title,sub;
    QColor ink;
public:
    explicit TaskCard(const TaskPath& path):id(path.id),title(path.title),sub(path.subtitle),ink(path.color) {
        setObjectName("path-"+id);setAccessibleName(title);setAccessibleDescription(path.intro);
        setToolTip(title+"\n"+path.intro);setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        setFixedHeight(85);
    }
    QSize sizeHint()const override{return QSize(133,85);}
    void keyPressEvent(QKeyEvent* e) override{
        if(e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter)click();
        else QAbstractButton::keyPressEvent(e);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const bool on=underMouse()||hasFocus()||isDown();
        const QRectF area=QRectF(rect()).adjusted(1,1,-1,-1);
        QPainterPath rim;rim.addRoundedRect(area,9,9);
        p.save();p.setClipPath(rim);
        p.fillRect(area,isDown()?wash(ink,12):on?wash(ink,5):QColor(Qt::white));
        p.save();p.setClipRect(QRectF(0,0,width(),37),Qt::IntersectClip);
        p.scale(width()/136.,37./36);sketch(p,id,ink);p.restore();
        auto caption=[&](const QString& text,int y,int px,bool bold,QColor c){
            auto f=font();f.setPixelSize(px);f.setWeight(bold?QFont::DemiBold:QFont::Normal);
            p.setFont(f);p.setPen(c);const int w=std::max(10,width()-16);
            p.drawText(QRect(8,y,w,19),Qt::AlignVCenter,p.fontMetrics().elidedText(text,Qt::ElideRight,w));
        };
        caption(title,41,width()<119?12:13,true,on?ink:QColor("#183846"));
        caption(sub,60,11,false,QColor("#536d79"));
        p.restore();p.setPen(QPen(on?ink:QColor("#dfe9e9"),hasFocus()?2:1));p.setBrush(Qt::NoBrush);p.drawPath(rim);
    }
};
} // namespace
QAbstractButton* taskCard(const TaskPath& t) {return new TaskCard(t);}
} // namespace mygis
