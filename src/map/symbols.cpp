#include "map/symbols.h"
#include <QPainter>
#include <QPainterPath>
#include <numbers>
#include <cmath>
#include <array>

namespace mygis {
namespace {
QPolygonF offsetCurve(const QPolygonF& path,double shift){
    QPolygonF out;out.reserve(path.size());
    const auto normal=[](QPointF v){
        auto len=std::hypot(v.x(),v.y());
        return len<.00001?QPointF{}:QPointF(-v.y()/len,v.x()/len);
    };
    for(int i=0;i<path.size();++i){
        QPointF a=i?normal(path[i]-path[i-1]):QPointF{};
        QPointF b=i+1<path.size()?normal(path[i+1]-path[i]):QPointF{};
        const auto d=std::max(.35,1+QPointF::dotProduct(a,b));
        out.append(path[i]+shift*(a+b)/d);
    }
    return out;
}
Qt::PenStyle dash(const Symbol& s){return static_cast<Qt::PenStyle>(std::clamp(s.dash,1,5));}
}
void paintPoint(QPainter& p,QPointF c,const Symbol& s,QColor color,double scale){
    const double r=s.pointSize*scale;
    if(r<=0)return;
    if(s.outline<=0)p.setPen(Qt::NoPen);
    else p.setPen(QPen(s.stroke.isValid()?s.stroke:QColor(255,255,255,235),s.outline*scale,
                       Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    p.setBrush(color);
    if(s.marker=="square")p.drawRect(QRectF(c.x()-r,c.y()-r,2*r,2*r));
    else if(s.marker=="diamond")p.drawPolygon(QPolygonF{c+QPointF(0,-1.2*r),c+QPointF(r,0),
                                                          c+QPointF(0,1.2*r),c+QPointF(-r,0)});
    else if(s.marker=="triangle")p.drawPolygon(QPolygonF{c+QPointF(0,-1.25*r),c+QPointF(1.13*r,.8*r),c+QPointF(-1.13*r,.8*r)});
    else if(s.marker=="star"){
        QPolygonF star;
        for(int i=0;i<10;++i){
            const double t=i*std::numbers::pi/5.;
            star<<c+r*(i%2?.54:1.24)*QPointF(std::sin(t),-std::cos(t));
        }
        p.drawPolygon(star);
    }else if(s.marker=="pin"){
        QPainterPath pin;
        pin.moveTo(c);
        pin.cubicTo(c+QPointF(-.66*r,-1.1*r),c+QPointF(-r,-1.34*r),c+QPointF(-r,-2*r));
        pin.arcTo(QRectF(c.x()-r,c.y()-3*r,2*r,2*r),180,-180);
        pin.cubicTo(c+QPointF(r,-1.34*r),c+QPointF(.66*r,-1.1*r),c);pin.closeSubpath();
        p.drawPath(pin);p.setBrush(s.stroke.isValid()?s.stroke:Qt::white);p.setPen(Qt::NoPen);
        p.drawEllipse(c+QPointF(0,-2*r),.34*r,.34*r);
    }else if(s.marker=="ring"){
        p.setBrush(Qt::NoBrush);p.setPen(QPen(color,std::max(1.3*scale,r*.45)));
        p.drawEllipse(c,r*.82,r*.82);
    }else p.drawEllipse(c,r,r);
}
void paintLine(QPainter& p,const QPolygonF& line,const Symbol& s,QColor color,double scale){
    if(line.size()<2||s.outline<=0)return;
    const auto path=s.lineOffset==0?line:offsetCurve(line,s.lineOffset*scale);
    p.setBrush(Qt::NoBrush);
    if(s.casing>0){
        p.setPen(QPen(s.stroke.isValid()?s.stroke:Qt::white,(s.outline+2*s.casing)*scale,
                      Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.drawPolyline(path);
    }
    p.setPen(QPen(color,s.outline*scale,dash(s),Qt::RoundCap,Qt::RoundJoin));p.drawPolyline(path);
}
void paintArea(QPainter& p,const QPainterPath& path,const Symbol& s,QColor color,double scale){
    const auto border=s.stroke.isValid()?s.stroke:color;
    color.setAlphaF(float(std::clamp(s.fill,0.,1.)*color.alphaF()));
    if(s.outline>0)p.setPen(QPen(border,s.outline*scale,dash(s),Qt::RoundCap,Qt::RoundJoin));
    else p.setPen(Qt::NoPen);
    p.setBrush(color);p.drawPath(path);
    if(s.hatch!=0){
        static const auto patterns=std::array<Qt::BrushStyle,6>{
            Qt::SolidPattern,Qt::BDiagPattern,Qt::FDiagPattern,Qt::DiagCrossPattern,Qt::HorPattern,Qt::Dense6Pattern};
        auto ink=border;ink.setAlphaF(.63f);
        QBrush pattern(ink,patterns[std::clamp(s.hatch,0,5)]);
        pattern.setTransform(QTransform::fromScale(scale,scale));
        p.fillPath(path,pattern);
    }
}
void paintKey(QPainter& p,const QRectF& r,int kind,const Symbol& input,QColor color){
    p.save();p.setRenderHint(QPainter::Antialiasing,true);
    Symbol s=input;
    const double f=r.height()/14.;
    if(kind==1){
        s.pointSize=std::clamp(s.pointSize,3.,5.3);s.outline=std::min(1.5,s.outline);
        if(s.marker=="pin")s.pointSize=4.1;
        paintPoint(p,r.center()+QPointF(0,s.marker=="pin"?6*f:0),s,color,f);
    }else if(kind==2){
        s.lineOffset=0;s.outline=std::clamp(s.outline,1.4,3.5);s.casing=std::min(1.3,s.casing);
        auto center=r.center();const auto dx=r.width()*.45;
        paintLine(p,{center+QPointF(-dx,3*f),center+QPointF(-dx*.24,-3*f),
                     center+QPointF(dx*.24,2*f),center+QPointF(dx,-3*f)},s,color,f);
    }else {
        s.outline=std::min(1.5,s.outline);
        QPainterPath path;path.addRoundedRect(r.adjusted(f,f,-f,-f),f*1.3,f*1.3);
        paintArea(p,path,s,color,f);
    }
    p.restore();
}
}
