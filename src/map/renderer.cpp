#include "map/renderer.h"
#include <ogr_api.h>
#include "core/geo.h"
#include "core/context.h"
#include "analysis/raster.h"
#include <QPainter>
#include <QPainterPath>
#include <QFontMetricsF>
#include <QStaticText>
#include <QPolygonF>
#include <QLocale>
#include <algorithm>
#include <cmath>

namespace mygis {
namespace {
OGREnvelope box(const QRectF& r) {
    OGREnvelope e;e.MinX=r.left();e.MinY=r.top();e.MaxX=r.right();e.MaxY=r.bottom();
    return e;
}
QPolygonF polyline(const OGRLineString& line,const QTransform& tx) {
    QPolygonF path;
    path.reserve(std::min(line.getNumPoints(),20000));
    const int count=line.getNumPoints();
    for(int i=0;i<count;++i) {
        QPointF current=tx.map(QPointF(line.getX(i),line.getY(i)));
        if (i==0 || i==count-1 || (current-path.back()).manhattanLength()>=.6) path.append(current);
    }
    return path;
}

void drawFeature(QPainter& p,const OGRGeometry& g,const QTransform& tx,const Symbol& s,QColor color,
                 bool selected,double scale) {
    if (g.IsEmpty()) return;
    const auto kind=wkbFlatten(g.getGeometryType());
    const QColor active("#e44f25");
    auto pen=QPen(selected?active:color,(selected?std::max(s.outline+1.,2.4):s.outline)*scale,
                  Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin);
    if (!selected && s.outline<=0) pen.setStyle(Qt::NoPen);
    if (kind==wkbPoint) {
        const auto* point=g.toPoint();
        const auto c=tx.map(QPointF(point->getX(),point->getY()));
        const double r=(s.pointSize+(selected?2:0))*scale;
        p.setPen(QPen(QColor(255,255,255,235),std::max(0.8,s.outline)*scale));
        p.setBrush(selected?active:color);
        p.drawEllipse(c,r,r);
        if (selected) {p.setBrush(Qt::NoBrush);p.setPen(pen);p.drawEllipse(c,r+2*scale,r+2*scale);}
    } else if(kind==wkbLineString || kind==wkbLinearRing) {
        auto line=polyline(*g.toLineString(),tx);
        if (line.size()<2) return;
        p.setPen(pen);p.setBrush(Qt::NoBrush);p.drawPolyline(line);
    } else if (kind==wkbPolygon || kind==wkbTriangle) {
        auto* polygon=g.toPolygon();
        auto* ring=polygon->getExteriorRing();
        if (!ring) return;
        QPainterPath path;
        path.setFillRule(Qt::OddEvenFill);
        path.addPolygon(polyline(*ring,tx));path.closeSubpath();
        for(int i=0;i<polygon->getNumInteriorRings();++i) {
            path.addPolygon(polyline(*polygon->getInteriorRing(i),tx));path.closeSubpath();
        }
        QColor fill=selected ? QColor("#ff9d52"):color;
        fill.setAlphaF(float(selected?.62:std::clamp(s.fill,0.,1.)));
        p.setBrush(fill);p.setPen(pen);p.drawPath(path);
    } else if (OGR_GT_IsSubClassOf(kind,wkbGeometryCollection)) {
        for(const auto* child:*g.toGeometryCollection()) drawFeature(p,*child,tx,s,color,selected,scale);
    } else if (g.hasCurveGeometry()) {
        auto geometry=owned(g.getLinearGeometry());
        if (geometry->getGeometryType()!=g.getGeometryType()) drawFeature(p,*geometry,tx,s,color,selected,scale);
    }
}

struct Label {
    QPointF origin;
    QString text;
    QRectF bounds;
    QPointF anchor;
    double opacity=1;
    bool point=false;
};

void queueLabel(QVector<Label>& queue,const Feature& feature,const Symbol& s,const QTransform& tx,
                double scale,const QFontMetricsF& metrics,double opacity) {
    if (s.labelField<0 || s.labelField>=feature.values.size() || queue.size()>=6000) return;
    QString text=feature.values[s.labelField].toString().trimmed().left(60);
    if (text.isEmpty()) return;
    const auto box=boundsOf(feature.geom);
    QPointF c=tx.map(QPointF((box.MinX+box.MaxX)*.5,(box.MinY+box.MaxY)*.5));
    auto rect=metrics.boundingRect(text);
    const bool isPoint=feature.geom->getDimension()==0;
    auto anchorPoint=c;
    if (isPoint) c.rx()+=s.pointSize*scale+5*scale+rect.width()/2;
    else {
        if (feature.geom->getDimension()==2 && (box.MaxX-box.MinX)*tx.m11()<rect.width()*.80) return;
        Geometry anchor(OGRGeometry::FromHandle(OGR_G_PointOnSurface(OGRGeometry::ToHandle(feature.geom.get()))),
                        OGRGeometryFactory::destroyGeometry);
        if (present(anchor) && wkbFlatten(anchor->getGeometryType())==wkbPoint)
            c=tx.map(QPointF(anchor->toPoint()->getX(),anchor->toPoint()->getY()));
    }
    auto origin=c-rect.center();rect.moveCenter(c);
    queue.append({origin,text,rect.adjusted(-4*scale,-3*scale,4*scale,3*scale),isPoint?anchorPoint:c,opacity,isPoint});
}

void drawLabels(QPainter& p,const QVector<Label>& labels,double scale) {
    QVector<QRectF> drawn;
    p.setOpacity(1.);
    p.setBrush(QColor("#33464e"));
    p.setPen(QPen(QColor(255,255,255,232),3.2*scale,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    for (auto it=labels.crbegin();it!=labels.crend();++it) {
        if(it->opacity<=0 || !QRectF(p.viewport()).contains(it->anchor))continue;
        const auto delta=it->bounds.center()-it->anchor;
        const double offset=it->bounds.height()/2+delta.x()-it->bounds.width()/2;
        const QPointF choices[]={{},{-delta.x()*2,0},{-delta.x(),-offset},{-delta.x(),offset}};
        for(int i=0;i<(it->point?4:1);++i) {
            const auto bounds=it->bounds.translated(choices[i]);
            if(!QRectF(p.viewport()).contains(bounds))continue;
            if(std::any_of(drawn.cbegin(),drawn.cend(),[&](const QRectF& r){return r.intersects(bounds);}))continue;
            QPainterPath path;path.addText(it->origin+choices[i],p.font(),it->text);
            p.setOpacity(it->opacity);
            p.strokePath(path,p.pen());p.fillPath(path,p.brush());drawn.append(bounds);
            break;
        }
    }
}

std::shared_ptr<const DisplayLayer> display(const Layer& l,const QString& crs,const DisplayCache& old) {
    auto prior=old.value(l.id);
    if (prior && prior->source.features.constData()==l.data.features.constData() &&
        prior->mapCrs==crs && prior->source.crs==l.data.crs) return prior;
    auto d=std::make_shared<DisplayLayer>();
    d->source=l.data;d->mapCrs=crs;
    d->map=sameCrs(l.crs(),crs)?l.data:project(l.data,parseCrs(crs));
    d->index=std::make_shared<SpatialIndex>(d->map);
    return d;
}
}

QRectF fitBounds(const QRectF& r,const QSize& size,double padding) {
    if (size.isEmpty()) return {};
    QRectF bounds=r;
    if(!bounds.isValid() || !std::isfinite(bounds.left()+bounds.top()+bounds.width()+bounds.height()))
        bounds={-180,-90,360,180};
    const double scale=std::max(bounds.width()/size.width(),bounds.height()/size.height())*(1+2*padding);
    const auto dim=QSizeF(size)*scale;
    QRectF result(QPointF(),dim);result.moveCenter(bounds.center());
    return result;
}
QRectF allBounds(const Project& p) {
    QRectF area;
    for (const auto& l:p.layers) if(l.visible) area|=layerExtent(l,p.crs);
    if (area.isEmpty()) for(const auto& l:p.layers) area|=layerExtent(l,p.crs);
    return area;
}
QTransform toScreen(const QRectF& r,const QSize& size) {
    if (r.isEmpty()) return {};
    const double sx=size.width()/r.width(),sy=size.height()/r.height();
    return QTransform(sx,0,0,-sy,-r.left()*sx,r.bottom()*sy);
}
int symbolClass(const Symbol& s,const Feature& f) {
    if (s.classifyField<0 || s.classifyField>=f.values.size() || s.palette.isEmpty()) return -1;
    const QVariant& val=f.values.at(s.classifyField);
    if (val.isNull()) return -2;
    int i=-1;
    if (s.scheme=="category") i=int(s.categories.indexOf(val.toString()));
    else {
        bool ok=false;auto x=val.toDouble(&ok);
        if (ok) i=int(std::lower_bound(s.breaks.cbegin(),s.breaks.cend(),x)-s.breaks.cbegin());
    }
    return i>=0&&i<s.palette.size()?i:-1;
}
QColor symbolColor(const Symbol& s,const Feature& f) {
    const int index=symbolClass(s,f);
    if(index==-2)return QColor("#9da8ad");
    return index>=0?s.palette.at(index):s.color;
}
QString legendCaption(const Layer& l,int i) {
    const auto& s=l.symbol;
    if(s.scheme=="category") return s.categories.value(i);
    if(s.breaks.isEmpty()) return l.name;
    auto fmt=[](double n){return QString::number(n,'g',5);};
    if(i<=0) return "≤ "+fmt(s.breaks.first());
    if (i>=s.breaks.size()) return "> "+fmt(s.breaks.last());
    return "("+fmt(s.breaks[i-1])+", "+fmt(s.breaks[i])+"]";
}

Frame render(const Project& project,const RenderOptions& opt,const DisplayCache& old) {
    if(opt.size.isEmpty() || qint64(opt.size.width())*opt.size.height()>65000000)
        problem("地图绘制尺寸无效。");
    Frame frame;
    frame.view=fitBounds(project.view,opt.size);
    frame.image=QImage(opt.size,QImage::Format_ARGB32_Premultiplied);
    if(frame.image.isNull()) problem("地图画布内存不足，请减小导出尺寸。");
    frame.image.fill(opt.background);
    auto tx=toScreen(frame.view,opt.size);
    QPainter painter(&frame.image);
    painter.setRenderHint(QPainter::Antialiasing,true);
    QFont font("Microsoft YaHei UI");
    font.setPixelSize(std::max(10,int(std::round(12.5*opt.scale))));
    font.setWeight(QFont::DemiBold);
    painter.setFont(font);
    QFontMetricsF metrics(font);
    QVector<Label> labels;
    for(auto it=project.layers.crbegin();it!=project.layers.crend();++it) {
        progress();
        const auto& l=*it;
        if(!l.visible) continue;
        painter.setOpacity(l.opacity);
        try {
            if (l.raster) {
                const auto image=renderRaster(l.image,l.rasterStyle,project.crs,frame.view,opt.size);
                painter.drawImage(0,0,image);
                // A later opaque image hides earlier labels. A transparent NoData pixel does not.
                for(auto& label:labels) {
                    auto xy=label.anchor.toPoint();
                    if(image.valid(xy))label.opacity*=1-l.opacity*qAlpha(image.pixel(xy))/255.;
                }
                labels.removeIf([](const Label& l){return l.opacity<.005;});
                continue;
            }
            auto cache=display(l,project.crs,old);
            frame.cache.insert(l.id,cache);
            const double margin=(l.symbol.pointSize+5)*opt.scale/tx.m11();
            auto hits=cache->index->query(box(frame.view.adjusted(-margin,-margin,margin,margin)));
            for (int row:hits) {
                progress();
                const auto& f=cache->map.features.at(row);
                if(!present(f.geom)) continue;
                drawFeature(painter,*f.geom,tx,l.symbol,symbolColor(l.symbol,f),false,opt.scale);
                if (opt.labels&&l.opacity>0) queueLabel(labels,f,l.symbol,tx,opt.scale,metrics,l.opacity);
            }
        } catch(const Cancelled&) { throw; }
          catch(const std::exception& e) {frame.errors<<l.name+" · "+QString::fromUtf8(e.what());}
    }
    painter.setOpacity(1);
    if (opt.selections) for(const auto& l:project.layers) {
        auto cached=frame.cache.value(l.id);
        if (!cached) continue;
        for (int row:l.selected) {
            if (row<0 || row>=cached->map.features.size()) continue;
            const auto& g=cached->map.features[row].geom;
            if (present(g) && boundsOf(g).Intersects(box(frame.view)))
                drawFeature(painter,*g,tx,l.symbol,l.symbol.color,true,opt.scale);
        }
    }
    if(opt.labels) drawLabels(painter,labels,opt.scale);
    painter.end();
    frame.trueNorth=northAngle(project.crs,frame.view.center());
    try { frame.metersPerPixel=metersPerUnit(project.crs,frame.view.center())/tx.m11(); }
    catch(const std::exception&) {frame.metersPerPixel=0;}
    return frame;
}


QVector<int> pick(const DisplayLayer& l,QPointF p,double radius) {
    const auto entries=l.index->query(box({p.x()-radius,p.y()-radius,radius*2,radius*2}));
    OGRPoint anchor(p.x(),p.y());
    QVector<std::pair<double,int>> scores;
    for (int row:entries) {
        double dist=l.map.features.at(row).geom->Distance(&anchor);
        if (dist>=0 && dist<=radius) scores.append({dist,-row});
    }
    std::sort(scores.begin(),scores.end());
    QVector<int> rows;
    for(const auto& [_,row]:scores) rows.append(-row);
    return rows;
}
QVector<int> selectBox(const DisplayLayer& l,const QRectF& area) {
    OGRLinearRing ring;
    ring.addPoint(area.left(),area.top());ring.addPoint(area.right(),area.top());
    ring.addPoint(area.right(),area.bottom());ring.addPoint(area.left(),area.bottom());ring.closeRings();
    OGRPolygon poly;poly.addRing(&ring);
    auto entries=l.index->query(box(area));
    QVector<int> hits;
    for(int row:entries)
        if (l.map.features.at(row).geom->Intersects(&poly)) hits.append(row);
    return hits;
}

QString readableDistance(double meters) {
    if(!std::isfinite(meters) || meters<0) return "—";
    if(meters>=1000) return QString::number(meters/1000.,'g',5)+" km";
    if(meters>0 && meters<1) return QString::number(meters*100,'g',4)+" cm";
    return QString::number(meters,'g',5)+" m";
}
QString readableArea(double area) {
    if(!std::isfinite(area) || area<0) return "—";
    if(area>=1e6) return QString::number(area/1e6,'g',6)+" km²";
    if(area>=1e4) return QString::number(area/1e4,'g',6)+" ha";
    return QString::number(area,'g',6)+" m²";
}
} // namespace mygis
