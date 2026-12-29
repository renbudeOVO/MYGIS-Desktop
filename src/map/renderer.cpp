#include "map/renderer.h"
#include "map/lettering.h"
#include "map/symbols.h"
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
        if(!selected){paintPoint(p,c,s,color,scale);return;}
        const double r=(s.pointSize+2)*scale;
        p.setPen(QPen(QColor(255,255,255,235),std::max(0.8,s.outline)*scale));
        p.setBrush(selected?active:color);
        p.drawEllipse(c,r,r);
        if (selected) {p.setBrush(Qt::NoBrush);p.setPen(pen);p.drawEllipse(c,r+2*scale,r+2*scale);}
    } else if(kind==wkbLineString || kind==wkbLinearRing) {
        auto line=polyline(*g.toLineString(),tx);
        if (line.size()<2) return;
        if(!selected){paintLine(p,line,s,color,scale);return;}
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
        if(!selected){paintArea(p,path,s,color,scale);return;}
        QColor fill("#ff9d52");
        fill.setAlphaF(float(selected?.62:std::clamp(s.fill,0.,1.)));
        p.setBrush(fill);p.setPen(pen);p.drawPath(path);
    } else if (OGR_GT_IsSubClassOf(kind,wkbGeometryCollection)) {
        for(const auto* child:*g.toGeometryCollection()) drawFeature(p,*child,tx,s,color,selected,scale);
    } else if (g.hasCurveGeometry()) {
        auto geometry=owned(g.getLinearGeometry());
        if (geometry->getGeometryType()!=g.getGeometryType()) drawFeature(p,*geometry,tx,s,color,selected,scale);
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
    for (const auto& l:p.layers) if(l.shown()) area|=layerExtent(l,p.crs);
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
    if(!s.captions.value(i).trimmed().isEmpty())return s.captions.at(i);
    if(s.scheme=="category") return s.categories.value(i);
    if(s.breaks.isEmpty()) return l.name;
    auto fmt=[](double n){return QString::number(n,'g',5);};
    if(i<=0) return "≤ "+fmt(s.breaks.first());
    if (i>=s.breaks.size()) return "> "+fmt(s.breaks.last());
    return "("+fmt(s.breaks[i-1])+", "+fmt(s.breaks[i])+"]";
}

static Frame drawScene(const Project& project,const RenderOptions& opt,const DisplayCache& old,QPainter* target) {
    if(opt.size.isEmpty() || qint64(opt.size.width())*opt.size.height()>65000000)
        problem("地图绘制尺寸无效。");
    Frame frame;
    frame.view=fitBounds(project.view,opt.size);
    QPainter local;
    if(!target){
        frame.image=QImage(opt.size,QImage::Format_ARGB32_Premultiplied);
        if(frame.image.isNull())problem("地图画布内存不足，请减小导出尺寸。");
        frame.image.fill(opt.background);local.begin(&frame.image);
    }else target->fillRect(QRect(QPoint(),opt.size),opt.background);
    auto tx=toScreen(frame.view,opt.size);
    QPainter& painter=target?*target:local;
    painter.setRenderHint(QPainter::Antialiasing,true);
    try { frame.metersPerPixel=metersPerUnit(project.crs,frame.view.center())/tx.m11(); }
    catch(const std::exception&) {frame.metersPerPixel=0;}
    const double denominator=opt.paperWidthMM>0?
        frame.metersPerPixel*opt.size.width()*1000./opt.paperWidthMM:
        frame.metersPerPixel*opt.scale*96./.0254;
    QVector<Label> labels;
    for(auto it=project.layers.crbegin();it!=project.layers.crend();++it) {
        progress();
        const auto& l=*it;
        if(!l.shown()) continue;
        painter.setOpacity(l.opacity);
        try {
            if (l.raster) {
                auto image=renderRaster(l.image,l.rasterStyle,project.crs,frame.view,opt.size);
                if(opt.grayRaster){
                    image=image.convertToFormat(QImage::Format_ARGB32);
                    if(image.isNull())problem("无法为灰度影像分配内存。");
                    for(int y=0;y<image.height();++y){
                        if(y%256==0)progress();
                        auto* scan=reinterpret_cast<QRgb*>(image.scanLine(y));
                        for(int x=0;x<image.width();++x){
                            const int n=qGray(scan[x]);scan[x]=qRgba(n,n,n,qAlpha(scan[x]));
                        }
                    }
                }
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
            const auto& sym=l.symbol;
            const auto font=labelFont(sym.lettering,opt.scale);
            const QFontMetricsF metrics(font);
            const bool textVisible=opt.labels&&l.opacity>0&&sym.labelField>=0&&letteringVisible(sym.lettering,denominator);
            int remaining=std::min(10000,60000-int(labels.size()));
            const double margin=(std::max(sym.pointSize*3,sym.outline+sym.casing+std::abs(sym.lineOffset))+5)*opt.scale/tx.m11();
            auto hits=cache->index->query(box(frame.view.adjusted(-margin,-margin,margin,margin)));
            for (int row:hits) {
                progress();
                const auto& f=cache->map.features.at(row);
                if(!present(f.geom)) continue;
                drawFeature(painter,*f.geom,tx,l.symbol,symbolColor(l.symbol,f),false,opt.scale);
                if(textVisible&&remaining>0){
                    auto count=labels.size();
                    LabelEdit edit;
                    QString key,revision;
                    if(opt.keepLabelLocations||!opt.edits.isEmpty()){
                        key=l.id.toString(QUuid::WithoutBraces)+"/"+QString::number(row);
                        auto modification=opt.edits.constFind(key);
                        if(modification!=opt.edits.constEnd()){
                            revision=labelRevision(l,row);
                            if(!revision.isEmpty()&&revision==modification->revision)edit=modification.value();
                            else ++frame.annotation.stale;
                        }
                    }
                    if(edit.size>0){
                        auto lettering=sym.lettering;lettering.size=edit.size;
                        const auto adjusted=labelFont(lettering,opt.scale);
                        queueLabel(labels,f,sym,tx,adjusted,QFontMetricsF(adjusted),l.opacity,edit);
                    }else queueLabel(labels,f,sym,tx,font,metrics,l.opacity,edit);
                    if(count!=labels.size()){
                        if(opt.keepLabelLocations){
                            auto& last=labels.last();
                            last.key=key;last.revision=revision.isEmpty()?labelRevision(l,row):revision;
                        }
                        --remaining;
                    }
                }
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
    if(opt.labels)frame.labelCount=drawLabels(painter,labels,opt.scale,opt.size,opt.reserved,frame.annotation,opt.keepLabelLocations);
    if(!target)painter.end();
    frame.trueNorth=northAngle(project.crs,frame.view.center());
    return frame;
}


Frame render(const Project& project,const RenderOptions& options,const DisplayCache& old){
    return drawScene(project,options,old,nullptr);
}
Frame paintMap(QPainter& target,const Project& project,const RenderOptions& options){
    target.save();target.setClipRect(QRect(QPoint(),options.size),Qt::IntersectClip);
    try{
        auto frame=drawScene(project,options,{},&target);
        target.restore();return frame;
    }catch(...){target.restore();throw;}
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
