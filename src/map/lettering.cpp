#include "map/lettering.h"
#include "core/context.h"
#include "core/geo.h"
#include <ogr_api.h>
#include <QPainter>
#include <QPainterPath>
#include <QHash>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace mygis {
QFont labelFont(const Lettering& t,double scale){
    QFont f(t.family);
    f.setPixelSize(std::max(2,qRound(t.size*scale)));
    f.setWeight(t.bold?QFont::DemiBold:QFont::Normal);f.setItalic(t.italic);return f;
}
bool letteringVisible(const Lettering& type,double denominator){
    return (type.minDenominator<=0||denominator>=type.minDenominator)
         &&(type.maxDenominator<=0||denominator<=type.maxDenominator);
}
QString labelText(const Symbol& s,const Feature& f){
    if(s.labelField<0||s.labelField>=f.values.size())return {};
    const auto& v=f.values.at(s.labelField);
    if(v.isNull())return {};
    const auto& t=s.lettering;
    QString text=v.toString().simplified().left(150);
    if(text.isEmpty())return {};
    if(t.decimals>=0){
        bool numeric=false;
        double x=v.toDouble(&numeric);
        if(numeric&&std::isfinite(x))text=QString::number(x,'f',t.decimals);
    }
    return t.prefix+text+t.suffix;
}
namespace {
const OGRLineString* longestLine(const OGRGeometry* geom){
    const auto type=wkbFlatten(geom->getGeometryType());
    if(type==wkbLineString)return geom->toLineString();
    const OGRLineString* best=nullptr;
    if(type==wkbMultiLineString||type==wkbGeometryCollection){
        for(auto* g:*geom->toGeometryCollection()){
            auto* candidate=longestLine(g);
            if(candidate&&(!best||candidate->get_Length()>best->get_Length()))best=candidate;
        }
    }
    return best;
}
// A sparse grid keeps collision checks local on point layers with thousands of labels.
class Occupied {
    QHash<qint64,QVector<QRectF>> bins;
    double cell;
public:
    explicit Occupied(double scale):cell(std::max(36.,56*scale)){}
    bool take(const QRectF& box,bool avoid){
        const int l=int(box.left()/cell),t=int(box.top()/cell),r=int(box.right()/cell),b=int(box.bottom()/cell);
        auto id=[](int x,int y){return (qint64(y)<<32)|quint32(x);};
        if(avoid)for(int y=t;y<=b;++y)for(int x=l;x<=r;++x){
            const auto it=bins.constFind(id(x,y));if(it==bins.constEnd())continue;
            for(const auto& item:it.value())if(item.intersects(box))return false;
        }
        for(int y=t;y<=b;++y)for(int x=l;x<=r;++x)bins[id(x,y)]<<box;
        return true;
    }
};
}
void queueLabel(QVector<Label>& queue,const Feature& feature,const Symbol& s,const QTransform& tx,
                const QFont& font,const QFontMetricsF& metrics,double opacity,const LabelEdit& edit){
    if(edit.hidden)return;
    const QString original=labelText(s,feature);
    QString text=edit.text.isEmpty()?original:edit.text;
    if(text.isEmpty())return;
    auto rect=metrics.boundingRect(text);
    const auto box=boundsOf(feature.geom);
    QPointF c=tx.map(QPointF((box.MinX+box.MaxX)*.5,(box.MinY+box.MaxY)*.5));
    const int dim=feature.geom->getDimension();
    double angle=s.lettering.angle+edit.angle;
    if(dim==1&&s.lettering.anchor=="along"){
        auto* line=longestLine(feature.geom.get());
        if(!line)return;
        auto half=line->get_Length()*.5;
        if(!edit.placed&&half*2*tx.m11()<rect.width()*.88)return;
        const double span=std::min(half,rect.width()*.42/tx.m11());
        auto at=[&](double d){
            OGRPoint position;line->Value(d,&position);
            return tx.map(QPointF(position.getX(),position.getY()));
        };
        auto tangent=at(half+span)-at(half-span);c=at(half);
        auto degrees=std::atan2(tangent.y(),tangent.x())*180./std::numbers::pi;
        angle+=std::remainder(degrees,180.);
    }else if(dim>0||wkbFlatten(feature.geom->getGeometryType())==wkbMultiPoint){
        if(!edit.placed&&dim==2&&s.lettering.avoid&&(box.MaxX-box.MinX)*tx.m11()<rect.width()*.80)return;
        Geometry anchor(OGRGeometry::FromHandle(OGR_G_PointOnSurface(OGRGeometry::ToHandle(feature.geom.get()))),
                        OGRGeometryFactory::destroyGeometry);
        if(present(anchor)&&wkbFlatten(anchor->getGeometryType())==wkbPoint)
            c=tx.map(QPointF(anchor->toPoint()->getX(),anchor->toPoint()->getY()));
    }
    queue.append({std::move(text),c,rect,&s,opacity,angle,dim==0,font,{},{},original,edit});
}
int drawLabels(QPainter& p,QVector<Label>& labels,double scale,QSize size,const QVector<QRectF>& reserved,LabelReport& report,bool collect){
    Occupied grid(scale);
    std::reverse(labels.begin(),labels.end());
    std::stable_sort(labels.begin(),labels.end(),[](const Label& a,const Label& b){
        if(a.edit.placed!=b.edit.placed)return a.edit.placed;
        if(a.edit.revision.isEmpty()!=b.edit.revision.isEmpty())return !a.edit.revision.isEmpty();
        return a.symbol->lettering.priority>b.symbol->lettering.priority;
    });
    const auto viewport=QRectF(QPointF{},size);
    for(const auto& obstacle:reserved)if(const auto box=obstacle.intersected(viewport);!box.isEmpty())grid.take(box,false);
    int placed=0,seen=0;
    for(const auto& label:std::as_const(labels)){
        if(++seen%128==0)progress();
        if(label.opacity<=0||!viewport.contains(label.anchor))continue;
        const auto& style=*label.symbol;
        const auto& t=style.lettering;
        QTransform rotation;rotation.rotate(label.rotation);
        const auto screen=rotation.mapRect(label.glyphs);
        const auto gap=(label.point?style.pointSize:style.outline*.5)+4.+t.haloWidth;
        const double dx=screen.width()*.5+gap*scale,dy=screen.height()*.5+gap*scale;
        const double top=(label.point&&style.marker=="pin")?dy+2*style.pointSize*scale:dy;
        const QPointF locations[]={{},{dx,0},{-dx,0},{0,-top},{0,dy}};
        auto index=t.anchor=="right"?1:t.anchor=="left"?2:t.anchor=="top"?3:t.anchor=="bottom"?4:0;
        const bool fixed=label.edit.placed;
        const bool movable=!fixed&&label.point&&t.anchor=="auto";
        const int first=movable?(style.pointSize>0?1:0):index;
        const double padding=(t.haloWidth+1.5)*scale;
        for(int i=first;i<=(movable?4:index);++i){
            const auto center=label.anchor+(fixed?label.edit.offset*scale:locations[i]+QPointF(t.dx*scale,t.dy*scale));
            auto bounds=screen.adjusted(-padding,-padding,padding,padding);
            bounds.moveCenter(center);
            if(!viewport.contains(bounds)){
                if(fixed)++report.outside;
                continue;
            }
            if(!grid.take(bounds,t.avoid||fixed)){
                if(!fixed)continue;
                ++report.overlaps;grid.take(bounds,false);
            }
            if(collect)report.spots.append({label.key,label.revision,label.original,label.text,label.anchor,bounds});
            const auto ink=label.edit.ink.isValid()?label.edit.ink:t.ink;
            if(fixed&&label.edit.leader){
                const QPointF end(std::clamp(label.anchor.x(),bounds.left(),bounds.right()),
                                  std::clamp(label.anchor.y(),bounds.top(),bounds.bottom()));
                QLineF leader(label.anchor,end);
                if(leader.length()>6*scale){
                    leader.setP1(leader.pointAt(std::min(.7,((label.point?style.pointSize:1.)+1.8)*scale/leader.length())));
                    p.save();p.setOpacity(label.opacity*.86);
                    p.setPen(QPen(t.halo,2.35*scale,Qt::SolidLine,Qt::RoundCap));p.drawLine(leader);
                    p.setPen(QPen(ink,.93*scale,Qt::SolidLine,Qt::RoundCap));p.drawLine(leader);
                    p.restore();
                }
            }
            QPainterPath glyph;
            glyph.addText(-label.glyphs.center(),label.font,label.text);
            p.save();p.translate(center);p.rotate(label.rotation);p.setOpacity(label.opacity);
            if(t.haloWidth>0)p.strokePath(glyph,QPen(t.halo,2.*t.haloWidth*scale,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.fillPath(glyph,ink);p.restore();++placed;
            break;
        }
    }
    return placed;
}
}
