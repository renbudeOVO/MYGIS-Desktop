#include "map/layout.h"
#include "map/symbols.h"
#include "map/layout_check.h"
#include "core/geo.h"
#include "core/context.h"
#include "core/maps.h"
#include "core/output.h"
#include <QDataStream>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QSvgGenerator>
#include <QTemporaryFile>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QPageSize>
#include <QFile>
#include <QFileInfo>
#include <QImageWriter>
#include <QLocale>
#include <gdal_priv.h>
#include <cmath>
#include <array>
#include <limits>

namespace mygis {
namespace {
struct Page {
    QSizeF units;
    QSize pixels,primarySize,secondarySize;
    double factor=1,denominator=0;
    QMap<QString,QRectF> rects;
    QRectF map,inset;
    Project main,second;
    Frame drawn,detail;
    TerrainPlate plate;
    QVector<LegendRow> rows,entries;
    QString crs,insetTitle;
    QStringList warnings;
    QVector<LayoutCheck> checks;
    QMap<QString,QRectF> textBounds;
    QColor accent,ink,paper,legendColor;
    bool direct=false;
    void warning(const QString& s,const QString& key){
        if(!warnings.contains(s))warnings<<s;
        for(const auto& item:std::as_const(checks))if(item.target==key&&item.message==s)return;
        checks.append(LayoutCheck{key,s,CheckLevel::Drawing});
    }
    bool shown(const QString& key)const{return rects.contains(key);}
};
struct Colors {QColor accent,ink,paper,legend;};
Colors colors(const Layout& o){
    static const std::array<Colors,5> themes{{
        {"#08796c","#1d383f","#ffffff","#f0f5f2"},{"#215f98","#183653","#ffffff","#edf3f9"},
        {"#a85229","#493425","#fefbf4","#f2ebe0"},{"#64d2bb","#f1f5f5","#162831","#233b45"},
        {"#262a2c","#202426","#ffffff","#f2f2f2"}
    }};
    auto t=themes[std::clamp(o.theme,0,4)];
    if(o.accent.isValid())t.accent=o.accent;
    if(o.paperColor.isValid())t.paper=o.paperColor;
    if(o.ink.isValid())t.ink=o.ink;
    if(o.legendColor.isValid())t.legend=o.legendColor;
    return t;
}
QColor tint(QColor a,double opacity){
    a.setAlphaF(float(std::clamp(opacity,0.,1.)));return a;
}
QFont fontAt(double size,bool bold=false,QString family="Microsoft YaHei UI"){
    QFont font(family);font.setPixelSize(std::max(1,qRound(size)));
    font.setWeight(bold?QFont::DemiBold:QFont::Normal);return font;
}
void rounded(QPainter& p,QRectF rc,QColor color,double radius=4.){
    p.setPen(Qt::NoPen);p.setBrush(color);p.drawRoundedRect(rc,radius,radius);
}
bool hasLayers(const MapState& scene){
    return std::any_of(scene.layers.cbegin(),scene.layers.cend(),[](const Layer& l){return l.shown()&&l.opacity>0;});
}
QRectF locateInset(const Page& p){
    const auto& main=p.drawn.view;
    const auto& detail=p.detail.view;
    if(!main.isValid()||!detail.isValid())return {};
    const auto m=p.map;
    return m.intersected({m.x()+(detail.left()-main.left())/main.width()*m.width(),
                          m.y()+(main.bottom()-detail.bottom())/main.height()*m.height(),
                          detail.width()/main.width()*m.width(),detail.height()/main.height()*m.height()});
}
QLineF connector(QRectF where,QRectF area){
    if(where.isEmpty()||area.isEmpty()||where.intersects(area))return {};
    auto closest=[](QRectF r,QPointF c){
        return QPointF(std::clamp(c.x(),r.left(),r.right()),std::clamp(c.y(),r.top(),r.bottom()));
    };
    return {closest(where,area.center()),closest(area,where.center())};
}
RenderOptions frameOptions(const Page& page,const Layout& o,bool second){
    const auto area=second?page.inset:page.map;
    const auto size=second?page.secondarySize:page.primarySize;
    const auto& scene=second?page.second:page.main;
    RenderOptions options{size,page.factor,scene.background,o.selected,o.labels};
    if(o.plain)return options;
    options.grayRaster=page.direct&&o.grayscale;
    if(!second){
        options.keepLabelLocations=!page.direct&&o.labels;
        options.edits=o.labelEdits;
    }
    options.paperWidthMM=sheetMM(o).width()*area.width()/page.units.width();
    if(!o.labels||area.isEmpty())return options;
    auto reserve=[&](QRectF obstacle){
        auto box=obstacle.adjusted(-1.5,-1.5,1.5,1.5).intersected(area);
        if(box.isEmpty())return;
        double sx=size.width()/area.width(),sy=size.height()/area.height();
        options.reserved.append(QRectF((box.x()-area.x())*sx,(box.y()-area.y())*sy,
                                       box.width()*sx,box.height()*sy));
    };
    for(auto it=page.rects.constBegin();it!=page.rects.constEnd();++it){
        const auto& key=it.key();
        if(key=="map"||(key=="inset"&&second))continue;
        if(key!="north"&&key!="scale"&&key!="legend"&&key!="inset"&&key!="crs"&&
           itemText(o,key).trimmed().isEmpty())continue;
        reserve(it.value());
    }
    if(!second&&page.shown("inset")&&o.locator&&(o.insetTerrain||o.insetMap.isNull()||o.insetMap==scene.mapId)){
        const auto box=locateInset(page);
        if(box.isValid()){
            // Keep text inside the rectangle when it fits, only occupy its four edges.
            reserve({box.topLeft(),QSizeF(box.width(),.8)});
            reserve({box.bottomLeft(),QSizeF(box.width(),.8)});
            reserve({box.topLeft(),QSizeF(.8,box.height())});
            reserve({box.topRight(),QSizeF(.8,box.height())});
            const auto line=connector(box,page.rects.value("inset"));
            if(!line.isNull()){
                const int pieces=std::max(1,qCeil(line.length()/9));
                for(int i=0;i<pieces;++i)
                    reserve(QRectF(line.pointAt(double(i)/pieces),line.pointAt(double(i+1)/pieces)).normalized());
            }
        }
    }
    if(second&&o.preset=="compare")reserve({area.left(),area.bottom()-25,area.width(),25});
    return options;
}
Frame drawFrame(const Project& scene,const Layout& o,const RenderOptions& ro,LayoutCache* cache,bool second){
    QByteArray key;
    QDataStream ds(&key,QIODevice::WriteOnly);
    ds<<scene.mapId<<ro.size<<scene.view<<ro.scale<<o.selected<<o.labels<<ro.paperWidthMM<<ro.reserved<<labelEditsJson(ro.edits);
    if(cache&&key==(second?cache->secondaryKey:cache->primaryKey))return second?cache->secondary:cache->primary;
    DisplayCache prior;
    if(cache)prior=(second?cache->secondary:cache->primary).cache;
    auto result=render(scene,ro,prior);
    if(result.image.isNull()||!result.errors.isEmpty())problem("部分内容绘制失败。\n"+result.errors.join("\n"));
    if(cache){
        if(second){cache->secondaryKey=key;cache->secondary=result;}
        else{cache->primaryKey=key;cache->primary=result;}
    }
    return result;
}
void prepareInset(Page& p,const Project& project,const Layout& o,LayoutCache* cache){
    if(!p.shown("inset"))return;
    const auto area=p.rects.value("inset");
    if(o.insetTerrain){
        const MapState* map=nullptr;
        for(int i=0;i<project.mapCount();++i){
            const auto& item=mapAt(project,i);
            if(item.mapId==(o.insetMap.isNull()?project.mapId:o.insetMap)){map=&item;break;}
        }
        if(!map)problem("地形插图来源已移除，请选择另一张保存了立体视角的地图。");
        p.inset=area.adjusted(2,2,-2,-43);
        p.secondarySize=(p.inset.size()*p.factor).toSize();
        QByteArray key;QDataStream ds(&key,QIODevice::WriteOnly);ds<<map->mapId<<p.secondarySize<<map->relief;
        if(cache&&cache->terrainKey==key)p.plate=cache->plate;
        else{
            p.plate=terrainPlate(*map,p.secondarySize);
            if(cache){cache->plate=p.plate;cache->terrainKey=key;}
        }
        if(p.plate.assumedMetres)p.warning("立体插图未标注高度单位，暂按米换算。建议核对并重新保存视角。","inset");
        if(o.locator){
            if(p.main.crs.isEmpty())p.warning("主图缺少坐标系，无法绘制立体插图的高程来源范围。","inset");
            else{
                p.detail.view=Transform(p.plate.crs,p.main.crs)(p.plate.extent);
                if(!p.detail.view.intersects(p.drawn.view))p.warning("立体插图数据与主图范围不相交。","inset");
                if(p.detail.view.contains(p.drawn.view))p.detail.view={};
            }
        }
        p.insetTitle=o.insetTitle.trimmed().isEmpty()?(p.plate.texture.isEmpty()?p.plate.source:p.plate.texture):o.insetTitle.trimmed();
        return;
    }
    p.inset=o.preset=="compare"?area:area.adjusted(3,3,-3,-26);
    p.secondarySize=(p.inset.size()*p.factor).toSize();
    if(!o.insetMap.isNull()&&o.insetMap!=project.mapId){
        bool found=false;
        for(int i=0;i<project.mapCount();++i){
            const auto& sheet=mapAt(project,i);
            if(sheet.mapId!=o.insetMap)continue;
            static_cast<MapState&>(p.second)=sheet;found=true;break;
        }
        if(!found)problem("副图所引用的地图已移除。请在「副图」里另选一张地图或改用局部放大。");
        if(!hasLayers(p.second))problem("副图中没有可见图层。请先打开要显示的图层，或选择其他地图。");
        if(o.matchExtent){
            if(p.main.crs.isEmpty()||p.second.crs.isEmpty())problem("关联主副图范围需要两个地图都具有坐标系。");
            p.second.view=Transform(p.main.crs,p.second.crs)(p.drawn.view);
        }
        p.insetTitle=p.second.mapName;
    }else{
        p.second=p.main;
        auto b=p.drawn.view;
        const QPointF c(b.left()+b.width()*o.insetCenter.x(),b.bottom()-b.height()*o.insetCenter.y());
        const double f=std::max(1.,o.insetZoom)*p.map.width()/std::max(1.,p.inset.width());
        p.second.view=QRectF({},QSizeF(b.width()/f,b.width()/f*p.inset.height()/p.inset.width()));
        p.second.view.moveCenter(c);
        p.insetTitle="局部放大  ·  "+QString::number(o.insetZoom,'g',4)+"×";
    }
    if(!o.insetTitle.trimmed().isEmpty())p.insetTitle=o.insetTitle.trimmed();
    if(!p.direct)p.detail=drawFrame(p.second,o,frameOptions(p,o,true),cache,true);
    else p.detail.view=fitBounds(p.second.view,p.secondarySize);
}
Page prepare(const Project& scene,const Layout& o,int edge,LayoutCache* cache=nullptr,bool direct=false){
    if(edge<180||edge>10000)problem("地图输出尺寸无效。");
    if(!hasLayers(scene))problem("请先显示要输出的图层。");
    Page p;p.main=scene;p.direct=direct;p.factor=edge/1200.;
    if(o.whole)p.main.view=allBounds(scene);
    else if(o.fixedView.isValid()){
        if(o.fixedCrs==scene.crs)p.main.view=o.fixedView;
        else if(!o.fixedCrs.isEmpty()&&!scene.crs.isEmpty())
            p.main.view=Transform(o.fixedCrs,scene.crs)(o.fixedView);
        else problem("锁定范围的坐标系已变。请重新选择当前视野。");
    }
    if(!p.main.view.isValid())p.main.view=allBounds(scene);
    if(o.plain){
        const double ratio=p.main.view.isValid()?p.main.view.width()/p.main.view.height():1.;
        p.units=ratio>1?QSizeF(1200,1200/ratio):QSizeF(1200*ratio,1200);
        p.pixels=ratio>1?QSize(edge,std::max(1,qRound(edge/ratio))):QSize(std::max(1,qRound(edge*ratio)),edge);
        p.map=QRectF(QPointF{},p.units);p.primarySize=p.pixels;
    }else{
        p.units=sheetSize(o);p.pixels=(p.units*p.factor).toSize();
        if(o.legend||cache){
            if(cache&&cache->haveLegend)p.rows=cache->rows;
            else{
                p.rows=layoutRows(scene);
                if(cache){cache->haveLegend=true;cache->rows=p.rows;}
            }
            if(o.legend)p.entries=arrangeLegend(p.rows,o);
        }
        auto layout=o;layout.entryCount=int(p.entries.size());
        for(const auto& part:layoutParts(layout))if(part.enabled)p.rects.insert(part.key,part.bounds);
        p.map=p.rects.value("map");p.primarySize=(p.map.size()*p.factor).toSize();
    }
    if(qint64(p.pixels.width())*p.pixels.height()>73000000||
       qint64(p.primarySize.width())*p.primarySize.height()>65000000)
        problem("页面过大，请降低分辨率或改用较小纸张。");
    auto t=colors(o);p.accent=t.accent;p.ink=t.ink;p.paper=t.paper;p.legendColor=t.legend;
    if(!o.plain&&!o.targetScale&&o.fillFrame&&p.main.view.isValid()){
        const auto center=p.main.view.center();
        const double res=std::min(p.main.view.width()/p.primarySize.width(),
                                  p.main.view.height()/p.primarySize.height());
        p.main.view=QRectF(QPointF{},QSizeF(p.primarySize)*res);
        p.main.view.moveCenter(center);
    }
    if(!o.plain&&o.targetScale>0){
        auto c=p.main.view.center();
        const auto meters=metersPerUnit(p.main.crs,c);
        if(!std::isfinite(meters)||meters<=0)
            problem("无法计算图框中心的比例。请核对地图坐标系或改用自动比例。");
        const double paperMeters=p.map.width()/p.units.width()*sheetMM(o).width()/1000.;
        const double w=paperMeters*o.targetScale/meters;
        p.main.view=QRectF(0,0,w,w*p.primarySize.height()/p.primarySize.width());
        p.main.view.moveCenter(c);
        if(!p.main.view.isValid()||!std::isfinite(w))problem("指定的比例尺超出地图范围。");
        if(!p.main.view.intersects(allBounds(p.main)))
            p.warning("当前比例的主图范围没有覆盖可见图层，请调整图内范围。","map");
    }
    p.drawn.view=fitBounds(p.main.view,p.primarySize);
    if(!o.plain)prepareInset(p,scene,o,cache);
    if(!direct)p.drawn=drawFrame(p.main,o,frameOptions(p,o,false),cache,false);
    const auto& annotations=p.drawn.annotation;
    if(annotations.stale)p.warning(QString("%1 条手工标注对应的要素已改变，本次忽略。").arg(annotations.stale),"marks");
    if(annotations.outside)p.warning(QString("%1 条手工标注超出主图，未能绘制。").arg(annotations.outside),"marks");
    if(annotations.overlaps)p.warning(QString("%1 条手工标注与其他文字或版面元素重叠，请检查。").arg(annotations.overlaps),"marks");
    p.crs=scene.crs.isEmpty()?"未定义坐标系":crsId(scene.crs);
    return p;
}
void drawLegend(QPainter& p,Page& page,const Layout& o){
    if(!page.shown("legend"))return;
    const auto rect=page.rects.value("legend");
    p.save();p.translate(rect.topLeft());
    rounded(p,{0,0,rect.width(),rect.height()},tint(page.legendColor,o.legendOpacity),o.preset=="edge"?5:0);
    const auto n=int(page.entries.size());
    if(n==0){page.warning("图例为空，可取消显示图例或勾选条目。","legend");p.restore();return;}
    const bool heading=!o.legendTitle.trimmed().isEmpty();
    const double margin=std::min(14.,rect.width()*.065);
    double top=heading?std::max(38.,o.legendSize+24.):margin;
    if(heading){
        p.setPen(page.accent);p.setFont(fontAt(o.legendSize+3.,true));
        const auto headingText=page.shown("inset")&&o.insetTerrain&&o.legendTitle=="图例"?QStringLiteral("主图图例"):o.legendTitle;
        auto title=p.fontMetrics().elidedText(headingText,Qt::ElideRight,int(rect.width()-margin*2));
        if(title!=headingText)page.warning("图例标题过长，已省略末尾。","legend");
        p.drawText(QRectF(margin,3,rect.width()-margin*2,top-6),Qt::AlignVCenter|Qt::AlignLeft,title);
        p.setPen(QPen(tint(page.accent,.36),.8));p.drawLine(QPointF(margin,top-2),QPointF(rect.width()-margin,top-2));
        top+=5;
    }
    const double maxH=std::max(1.,rect.height()-top-7);
    const int maxColumns=std::clamp(int((rect.width()-2*margin)/95.),1,6);
    int columns=o.columns?std::clamp(o.columns,1,maxColumns):
        std::clamp(int((rect.width()-margin)/(o.counts?195.:166.)),1,maxColumns);
    columns=std::min(columns,n);
    if(o.columns>maxColumns)page.warning("图例框宽度不足，已减少列数。","legend");
    auto fontSize=o.legendSize;
    auto caption=[&](const LegendEntry& entry){
        QString name=entry.text;
        if(entry.count>=0&&o.counts)name+="  ("+QLocale(QLocale::Chinese).toString(entry.count)+")";
        return name;
    };
    auto keyWidth=[](const LegendEntry& e,double size){
        if(e.kind<0)return 0.;
        return e.kind==3&&e.ramp.size()>1&&e.ramp.size()!=3?size*1.85*1.5+6:size*1.85+7;
    };
    // An elevation range or a long class name can be wider than a typical
    // legend entry. Use the actual font and symbols before eliding anything.
    if(!o.columns&&columns>1){
        const int rowsAtSize=std::max(1,int(maxH/(fontSize*o.legendGap)));
        const int least=(n+rowsAtSize-1)/rowsAtSize;
        if(least<columns){
            QFontMetrics normal(fontAt(fontSize),p.device()),bold(fontAt(fontSize,true),p.device());
            double widest=1;
            for(const auto& row:std::as_const(page.entries)){
                const auto& e=row.entry;
                const auto& metrics=e.kind==-1?bold:normal;
                widest=std::max(widest,metrics.horizontalAdvance(caption(e))+keyWidth(e,fontSize)+11.);
            }
            columns=std::clamp(int((rect.width()-margin*2+9)/widest),least,columns);
        }
    }
    const int required=(n+columns-1)/columns;
    // Fit the full list down to a readable minimum. Tell the user before
    // export if the requested size cannot display the complete legend.
    if(!o.columns&&maxH<required*fontSize*o.legendGap)
        fontSize=std::max(9.,std::min(fontSize,std::floor(maxH/required/o.legendGap)));
    if(fontSize+1<o.legendSize)page.warning("已缩小图例字号。可拉高图例、增加列数或减少条目。","legend");
    const double step=fontSize*o.legendGap;
    const int capacity=std::max(1,int(maxH/step));
    int rows=std::min(capacity,required);
    const double nominal=(rect.width()-margin*2+9)/columns;
    const int total=rows*columns;
    const bool over=n>total;
    if(over)page.warning(QString("图例放不下 %1 项。请拉高图例、增加列数或隐藏不需要的条目。").arg(n-total+1),"legend");

    // Read down a column. Keep a heading with its first symbol whenever the
    // existing rectangle allows it, without dropping entries to gain space.
    QVector<int> cells;
    auto arrange=[&](int height,bool keepGroup) {
        QVector<int> positions;
        int pos=0;
        for(int i=0;i<n;++i){
            const auto& row=page.entries.at(i);
            if(row.entry.kind==-1&&i+1<n&&page.entries.at(i+1).layer==row.layer){
                int count=2;
                if(keepGroup)while(i+count<n&&page.entries.at(i+count).layer==row.layer&&count<=height)++count;
                if(count>height)count=2;
                int left=height-pos%height;
                if(count>left)pos+=left;
            }
            if(pos>=height*columns)return false;
            positions<<pos++;
        }
        cells=std::move(positions);rows=height;return true;
    };
    if(columns>1&&!over){
        for(int h=rows;h<=capacity&&h<=required+columns&&cells.isEmpty();++h){
            if(h>=2&&(arrange(h,true)||arrange(h,false)))break;
        }
    }
    const double spacing=std::min(step*1.16,maxH/rows);
    // After grouping, give wide values the blank space left by short columns.
    // Preserve manual column widths and a minimum gap between symbols.
    QVector<double> widths(columns,nominal),starts(columns,margin);
    if(!o.columns&&columns>1&&!over){
        QVector<double> need(columns, std::min(nominal,95.));
        QFontMetrics normal(fontAt(fontSize),p.device()),bold(fontAt(fontSize,true),p.device());
        for(int i=0;i<n;++i){
            const int index=cells.value(i,i)/rows;
            const auto& e=page.entries.at(i).entry;
            const auto& metrics=e.kind==-1?bold:normal;
            need[index]=std::max(need.at(index),metrics.horizontalAdvance(caption(e))+keyWidth(e,fontSize)+11.);
        }
        double spare=0,missing=0;
        for(double desired:need){
            if(desired<nominal)spare+=nominal-desired;
            else missing+=desired-nominal;
        }
        const auto moved=std::min(spare,missing);
        if(moved>0)for(int i=0;i<columns;++i){
            const auto diff=need.at(i)-nominal;
            widths[i]+=diff*moved/(diff>0?missing:spare);
        }
    }
    // Fixed column counts and overflow rows need distinct origins too.
    for(int i=1;i<columns;++i)starts[i]=starts.at(i-1)+widths.at(i-1);
    QHash<QUuid,const Layer*> lookup;
    for(const auto& layer:std::as_const(page.main.layers))lookup[layer.id]=&layer;
    for(int i=0;i<std::min(n,total);++i){
        const auto& row=page.entries.at(i);const auto& e=row.entry;
        const int cell=cells.value(i,i);
        const double x=starts.at(cell/rows),width=widths.at(cell/rows),y=top+(cell%rows+.5)*spacing;
        const double sample=fontSize*1.85,h=fontSize*1.06;
        double dx=e.kind<0?0:sample+7;
        auto* layer=lookup.value(row.layer);
        if(i==total-1&&over){
            p.setFont(fontAt(fontSize));p.setPen(page.ink);
            p.drawText(QRectF(x,y-spacing/2,width-8,spacing),Qt::AlignVCenter|Qt::AlignLeft,
                       QString("… 另有 %1 项").arg(n-total+1));break;
        }
        p.setFont(fontAt(fontSize,e.kind==-1));
        if(e.kind==3&&e.ramp.size()>1){
            if(e.ramp.size()==3){
                for(int k=0;k<3;++k)p.fillRect(QRectF(x+k*sample/3,y-h*.38,sample/3,h*.76),e.ramp.at(k));
            }else{
                // On wide pages make the colour scale itself easy to read.
                // Keep the short swatch when the user supplied their own text.
                double left=x,length=sample*1.5;
                bool full=false;
                if(o.wideRamp&&!e.lowLabel.isEmpty()&&!e.highLabel.isEmpty()&&o.aliases.value(row.key).trimmed().isEmpty()){
                    const auto a=p.fontMetrics().horizontalAdvance(e.lowLabel);
                    const auto b=p.fontMetrics().horizontalAdvance(e.highLabel);
                    const double spare=width-24-a-b;
                    if(spare>=sample*2.25){
                        full=true;left=x+a+6;length=std::min(spare,sample*11.);
                        p.setPen(page.ink);
                        p.drawText(QRectF(x,y-spacing/2,a+3,spacing),Qt::AlignLeft|Qt::AlignVCenter,e.lowLabel);
                        p.drawText(QRectF(left+length+6,y-spacing/2,b+3,spacing),Qt::AlignLeft|Qt::AlignVCenter,e.highLabel);
                    }
                }
                QLinearGradient gradient(left,y,left+length,y);
                for(int k=0;k<e.ramp.size();++k)gradient.setColorAt(k/double(e.ramp.size()-1),e.ramp[k]);
                QRectF strip(left,y-h*.38,length,h*.76);
                p.fillRect(strip,gradient);
                if(full){
                    p.setPen(QPen(tint(page.ink,.28),.65));p.setBrush(Qt::NoBrush);p.drawRect(strip);
                    continue;
                }
                dx=length+6;
            }
        }else if(e.kind>=0&&layer){
            auto s=layer->symbol;
            if(layer->raster){s.outline=0;s.fill=1.;}
            // Give white roads and pale patches an edge on a light legend.
            if(std::abs(e.color.lightness()-page.legendColor.lightness())<30){
                if(e.kind==2&&s.casing<.3){s.casing=.65;s.stroke=tint(page.ink,.58);}
                else if(e.kind==0&&s.outline<.4){s.outline=.65;s.stroke=tint(page.ink,.37);}
                else if(e.kind==1){s.outline=.9;s.stroke=tint(page.ink,.7);}
            }
            p.save();p.setOpacity(layer->opacity);
            paintKey(p,QRectF(x,y-h/2,sample,h),e.kind,s,e.color);p.restore();
        }
        const auto name=caption(e);
        p.setPen(e.kind==-1?page.accent:page.ink);
        double span=std::max(10.,width-dx-9);
        auto label=p.fontMetrics().elidedText(name,Qt::ElideRight,int(span));
        if(label!=name)page.warning("部分图例文字过长，可改名或加宽图例框。","legend");
        p.drawText(QRectF(x+dx,y-spacing/2.,span,spacing),Qt::AlignLeft|Qt::AlignVCenter,label);
    }
    p.restore();
}

double niceInterval(double value,bool below){
    if(value<=0||!std::isfinite(value))return 1;
    auto ten=std::pow(10.,std::floor(std::log10(value)));double n=value/ten;
    return ten*(below?(n>=5?5:n>=2?2:1):(n<=1?1:n<=2?2:n<=5?5:10));
}
void grid(QPainter& p,const Page& page,const Layout& o){
    const auto m=page.map,view=page.drawn.view;
    if(!o.coordinates||!view.isValid())return;
    const bool geographic=!page.main.crs.isEmpty()&&parseCrs(page.main.crs).IsGeographic();
    auto dx=niceInterval(view.width()/std::max(2.,m.width()/122.),false);
    auto dy=niceInterval(view.height()/std::max(2.,m.height()/95.),false);
    const auto interval=std::max(dx,dy);
    auto values=[&](double first,double last){
        QVector<double> out;
        if(!std::isfinite(interval)||interval<=0)return out;
        const double from=std::ceil(first/interval);
        for(int i=0;i<80;++i){
            auto x=(from+i)*interval;
            if(x>last)break;
            if(x>first)out<<x;
        }
        return out;
    };
    auto xs=values(view.left(),view.right()),ys=values(view.top(),view.bottom());
    auto tx=toScreen(view,QSize(100000,100000));
    auto xUnit=[&](double x){return m.left()+m.width()*tx.map(QPointF(x,0)).x()/100000.;};
    auto yUnit=[&](double y){return m.top()+m.height()*tx.map(QPointF(0,y)).y()/100000.;};
    auto format=[&](double v){
        int digits=std::clamp(int(std::ceil(-std::log10(interval)))+1,0,8);
        return QString::number(v,'f',digits)+(geographic?QString("°"):QString{});
    };
    p.save();p.setFont(fontAt(10));
    auto dark=tint(page.ink,.84);auto thin=QPen(tint(page.ink,.23),.65);
    for(auto v:xs){
        double x=xUnit(v);auto label=format(v);double w=p.fontMetrics().horizontalAdvance(label)+6;
        if(o.grid==3){p.setPen(thin);p.drawLine(QPointF(x,m.top()),QPointF(x,m.bottom()));}
        p.setPen(QPen(dark,.85));p.drawLine(QPointF(x,m.top()),QPointF(x,m.top()+6));
        p.drawLine(QPointF(x,m.bottom()),QPointF(x,m.bottom()-6));
        const double pos=std::clamp(x-w/2,m.left(),std::max(m.left(),m.right()-w));
        double top=m.top()>=16?m.top()-16:m.top()+5;
        if(m.top()<16)p.fillRect(QRectF(pos,top,w,15),tint(page.paper,.87));
        p.setPen(dark);p.drawText(QRectF(pos,top,w,15),Qt::AlignCenter,label);
    }
    for(auto v:ys){
        const auto y=yUnit(v);
        if(o.grid==3){p.setPen(thin);p.drawLine(QPointF(m.left(),y),QPointF(m.right(),y));}
        if(o.grid==2){
            p.setPen(QPen(tint(page.ink,.57),.87));
            for(auto q:xs){
                auto x=xUnit(q);if(x-m.left()<5||m.right()-x<5||y-m.top()<5||m.bottom()-y<5)continue;
                p.drawLine(QPointF(x-4,y),QPointF(x+4,y));p.drawLine(QPointF(x,y-4),QPointF(x,y+4));
            }
        }
        p.setPen(QPen(dark,.85));p.drawLine(QPointF(m.left(),y),QPointF(m.left()+6,y));
        p.drawLine(QPointF(m.right(),y),QPointF(m.right()-6,y));
        auto label=format(v);double w=p.fontMetrics().horizontalAdvance(label)+6;
        double center=std::clamp(y,m.top()+w/2,std::max(m.top()+w/2,m.bottom()-w/2));
        p.save();p.translate(m.left()>=16?m.left()-9:m.left()+11,center);p.rotate(-90);
        if(m.left()<16)p.fillRect(QRectF(-w/2,-8,w,16),tint(page.paper,.87));
        p.setPen(dark);p.drawText(QRectF(-w/2,-8,w,16),Qt::AlignCenter,label);p.restore();
    }
    p.restore();
}

void north(QPainter& p,Page& page,const Layout& o){
    if(!page.shown("north"))return;
    if(!page.drawn.trueNorth){page.warning("无法在当前中心点确定真北方向，已省略指北针。","north");return;}
    const auto a=page.rects.value("north");const auto angle=*page.drawn.trueNorth;
    p.save();p.translate(a.center());const auto k=std::min(a.width(),a.height())/70.;p.scale(k,k);
    p.setBrush(tint(page.paper,.90));p.setPen(Qt::NoPen);p.drawEllipse(QPointF{},34,34);
    p.rotate(angle);p.setPen(page.ink);p.setFont(fontAt(13,true));
    p.save();p.translate(0,-23);p.rotate(-angle);p.drawText(QRectF(-12,-9,24,18),Qt::AlignCenter,"N");p.restore();
    if(o.northStyle==1){
        p.setPen(Qt::NoPen);p.setBrush(page.accent);p.drawPolygon(QPolygonF{{0,-14},{7,3},{-7,3}});
        p.setBrush(page.ink);p.drawPolygon(QPolygonF{{0,23},{7,3},{-7,3}});
    }else if(o.northStyle==2){
        p.setPen(QPen(page.ink,1.7));p.drawLine(QPointF(0,-12),QPointF(0,23));
        p.drawLine(QPointF(-12,4),QPointF(12,4));
        p.setBrush(page.ink);p.drawPolygon(QPolygonF{{0,-13},{3,-3},{-3,-3}});
    }else{
        p.setBrush(page.ink);p.drawPolygon(QPolygonF{{0,-14},{12,20},{0,12},{-12,20}});
        p.setPen(Qt::NoPen);p.setBrush(page.paper);p.drawPolygon(QPolygonF{{0,-8},{9,16},{0,10}});
    }
    p.restore();
}
void scaleBar(QPainter& p,Page& page,const Layout& o){
    auto m=page.map;
    double step=page.drawn.metersPerPixel*page.primarySize.width()/m.width();
    if(!std::isfinite(step)||step<=0){
        if(o.scale)page.warning("未获得中心点比例，已省略比例尺。","scale");
        return;
    }
    page.denominator=step*page.units.width()/sheetMM(o).width()*1000.;
    if(!page.shown("scale"))return;
    auto a=page.rects.value("scale");
    const double factor=std::clamp(a.height()/(o.ratio?61.:45.),.52,2.6);
    const auto w=a.width()/factor;
    const double room=std::max(28.,w-28.);
    double distance=niceInterval(step*room*factor,true);
    double length=distance/step/factor;
    p.save();p.translate(a.left(),a.center().y()-factor*(o.ratio?30.:22.));p.scale(factor,factor);
    rounded(p,{0,0,w,o.ratio?60.:44.},tint(page.paper,.91));
    p.setFont(fontAt(12,true));p.setPen(page.ink);
    auto label=readableDistance(distance);
    p.drawText(QRectF(12,3,w-24,19),Qt::AlignLeft|Qt::AlignVCenter,label);
    if(o.ratio){
        auto ratio=QString(o.insetTerrain&&o.inset?"主图约 1 ∶ %1":"约 1 ∶ %1").arg(QLocale(QLocale::Chinese).toString(qRound64(page.denominator)));
        p.setFont(fontAt(11));
        if(p.fontMetrics().horizontalAdvance(ratio)>w-18)page.warning("比例尺框较窄，请检查数字比例。","scale");
        p.drawText(QRectF(11,38,w-16,18),Qt::AlignLeft|Qt::AlignVCenter,ratio);
    }
    p.setPen(QPen(page.ink,1.2));
    if(o.scaleStyle==1){
        p.drawPolyline(QPolygonF{{12,24},{12,32},{12+length,32},{12+length,24}});
        p.drawLine(QPointF(12+length/2,27),QPointF(12+length/2,32));
    }else{
        for(int i=0;i<4;++i){
            p.setBrush(i%2?page.paper:o.scaleStyle==2?page.accent:page.ink);
            p.drawRect(QRectF(12+i*length/4.,25,length/4.,6));
        }
    }
    p.restore();
}
void drawText(QPainter& p,Page& page,const Layout& o,const QString& key,const QString& label){
    if(!page.shown(key)||label.trimmed().isEmpty())return;
    auto f=textFormat(o,key);auto bounds=page.rects.value(key);
    bool small=key=="byline"||key=="crs"||key=="subtitle";
    const auto ink=f.color.isValid()?f.color:small?tint(page.ink,.82):page.ink;
    const auto box=f.background||(o.preset=="edge"&&!key.startsWith("text-"));
    p.save();
    if(box){
        rounded(p,bounds,tint(key=="note"?page.legendColor:page.paper,.94));
        bounds.adjust(10,2,-10,-2);
    }
    if(key=="title"&&o.preset!="report"&&f.alignment==0){
        p.fillRect(QRectF(bounds.x(),bounds.y()+5,5,bounds.height()-10),page.accent);
        bounds.setLeft(bounds.x()+17);
    }
    if(key=="subtitle"&&o.preset!="report"&&f.alignment==0)bounds.setLeft(bounds.x()+17);
    const bool wrap=key=="note"||key.startsWith("text-");
    auto align=f.alignment==1?Qt::AlignHCenter:f.alignment==2?Qt::AlignRight:Qt::AlignLeft;
    int flags=align|Qt::AlignVCenter;
    if(wrap)flags|=Qt::TextWordWrap;
    else flags|=Qt::TextSingleLine;
    auto content=label.trimmed();
    p.setFont(fontAt(f.size,f.bold,f.family));p.setPen(ink);
    if(!wrap){
        content=p.fontMetrics().elidedText(content,Qt::ElideRight,int(bounds.width()));
        if(content!=label.trimmed())page.warning("有文字超出框宽，已省略末尾。请放大文本框或减小字号。",key);
    }
    if(key=="note"&&bounds.height()>=70){
        p.setFont(fontAt(13,true));p.setPen(page.accent);
        p.drawText(bounds.adjusted(3,9,0,0),Qt::AlignLeft|Qt::AlignTop,"地图说明");
        bounds.adjust(3,32,-3,-8);p.setFont(fontAt(f.size,f.bold,f.family));p.setPen(ink);
        flags=align|Qt::AlignTop|Qt::TextWordWrap;
    }
    auto need=p.boundingRect(bounds,flags,content);
    if(wrap&&need.width()>bounds.width()+1){
        flags=(flags&~int(Qt::TextWordWrap))|Qt::TextWrapAnywhere;
        need=p.boundingRect(bounds,flags,content);
    }
    if(need.height()>bounds.height()+.5)page.warning("有文字超出框高，请调整文本框或字号。",key);
    page.textBounds[key]=box?page.rects.value(key):need.intersected(bounds);
    p.setClipRect(bounds,Qt::IntersectClip);
    p.drawText(bounds,flags,content);p.restore();
}
void drawFrameInto(QPainter& pen,Page& page,const Layout& o,bool secondary){
    const auto area=secondary?page.inset:page.map;
    auto& f=secondary?page.detail:page.drawn;
    if(!page.direct){pen.drawImage(area,f.image);return;}
    const auto size=secondary?page.secondarySize:page.primarySize;
    const auto& scene=secondary?page.second:page.main;
    pen.save();pen.translate(area.topLeft());pen.scale(area.width()/size.width(),area.height()/size.height());
    f=paintMap(pen,scene,frameOptions(page,o,secondary));
    pen.restore();
    if(!f.errors.isEmpty())problem("矢量地图渲染未完成。\n"+f.errors.join("\n"));
}
void terrainInset(QPainter& p,Page& page,const Layout& o,QRectF area){
    auto& plate=page.plate;
    const auto& view=plate.camera;
    p.save();
    p.fillRect(area,page.paper);
    if(o.grayscale&&page.direct)p.drawImage(page.inset,plate.image.convertToFormat(QImage::Format_Grayscale8));
    else p.drawImage(page.inset,plate.image);
    p.setPen(QPen(page.accent,1.25));p.setBrush(Qt::NoBrush);p.drawRect(area);
    p.save();
    p.translate(area.right()-24,area.top()+25);
    p.setPen(Qt::NoPen);p.setBrush(tint(page.paper,.95));p.drawEllipse(QPointF(),20,20);
    p.rotate(reliefNorth(view));p.translate(0,3);
    p.setBrush(page.ink);p.drawPolygon(QPolygonF{{0,-10},{-4.1,9},{0,6},{4.1,9}});
    p.setBrush(page.accent);p.drawPolygon(QPolygonF{{0,-10},{0,6},{4.1,9}});
    p.translate(0,-16);p.rotate(-reliefNorth(view));
    p.setPen(page.ink);p.setFont(fontAt(9,true));p.drawText(QRectF(-7,-5,14,10),Qt::AlignCenter,"N");p.restore();
    const bool wide=area.width()>=390;
    auto warning=QString("立体示意  ·  垂直 %1×  ·  不可量测").arg(view.vertical,0,'g',4);
    if(wide)warning+=QString("  ·  旋转 %1°  仰角 %2°").arg(view.rotation,0,'g',4).arg(view.elevation,0,'g',4);
    p.setPen(page.ink);p.setFont(fontAt(12,true));
    p.drawText(area.adjusted(6,area.height()-42,-6,-21),Qt::AlignCenter,warning);
    auto limits=[](double value){return QString::number(value,'f',1);};
    QString tail=QString("  ·  采样 %1 – %2 m").arg(limits(plate.low),limits(plate.high));
    if(plate.step>0&&wide)tail+=QString("  ·  等高距 %1 m").arg(plate.step);
    p.setFont(fontAt(11));p.setPen(tint(page.ink,.89));
    const auto title=p.fontMetrics().elidedText(page.insetTitle,Qt::ElideMiddle,
        std::max(20,int(area.width())-p.fontMetrics().horizontalAdvance(tail)-17));
    p.drawText(area.adjusted(6,area.height()-23,-6,-3),Qt::AlignCenter,title+tail);
    if(!o.insetTitle.trimmed().isEmpty()&&title!=page.insetTitle)
        page.warning("地形插图标题过长，已省略部分文字。","inset");
    p.restore();
}
void inset(QPainter& p,Page& page,const Layout& o){
    if(!page.shown("inset"))return;
    auto area=page.rects.value("inset");
    if(o.locator&&(o.insetTerrain||o.insetMap.isNull()||o.insetMap==page.main.mapId)){
        const auto where=locateInset(page);
        if(where.isValid()){
            p.save();p.setBrush(Qt::NoBrush);p.setPen(QPen(page.paper,3.7));p.drawRect(where);
            p.setPen(QPen(page.accent,1.75));p.drawRect(where);
            if(!where.intersects(area)){
                p.setPen(QPen(page.accent,1.15,Qt::DashLine));
                p.drawLine(connector(where,area));
            }else page.warning("副图盖住了局部范围框。可移动副图或更换放大位置。","inset");
            p.restore();
        }
    }
    if(o.insetTerrain){
        terrainInset(p,page,o,area);
        return;
    }
    p.save();p.fillRect(area,page.paper);drawFrameInto(p,page,o,true);
    p.setPen(QPen(page.accent,1.35));p.setBrush(Qt::NoBrush);p.drawRect(area);
    if(o.preset=="compare")p.fillRect(area.adjusted(1,area.height()-25,-1,-1),tint(page.paper,.90));
    p.setFont(fontAt(12,true));p.setPen(page.ink);
    auto name=p.fontMetrics().elidedText(page.insetTitle,Qt::ElideRight,int(area.width()-12));
    p.drawText(QRectF(area.left()+6,area.bottom()-25,area.width()-12,24),Qt::AlignCenter,name);
    p.restore();
}
void focusArea(QPainter& pen,const Page& page,const Geometry& area){
    if(!present(area))return;
    const auto& box=page.map;const auto& view=page.drawn.view;
    if(!view.isValid())return;
    const double sx=box.width()/view.width(),sy=box.height()/view.height();
    QPainterPath outline;outline.setFillRule(Qt::OddEvenFill);
    auto ring=[&](const OGRLinearRing* line){
        if(!line||line->getNumPoints()<4)return;
        for(int i=0;i<line->getNumPoints();++i){
            if(!(i%8192)&&stopped())throw Cancelled{};
            const QPointF q(box.left()+(line->getX(i)-view.left())*sx,box.bottom()-(line->getY(i)-view.top())*sy);
            if(i==0)outline.moveTo(q);else outline.lineTo(q);
        }
        outline.closeSubpath();
    };
    auto polygon=[&](const OGRPolygon* part){
        ring(part->getExteriorRing());
        for(int i=0;i<part->getNumInteriorRings();++i)ring(part->getInteriorRing(i));
    };
    auto kind=wkbFlatten(area->getGeometryType());
    if(kind==wkbPolygon)polygon(area->toPolygon());
    else if(kind==wkbMultiPolygon)for(auto part:*area->toMultiPolygon())polygon(part);
    if(outline.isEmpty())return;
    pen.save();pen.setClipRect(box,Qt::IntersectClip);
    QPainterPath outside;outside.addRect(box);outside.addPath(outline);outside.setFillRule(Qt::OddEvenFill);
    pen.fillPath(outside,tint(page.paper,.62));
    pen.strokePath(outline,QPen(tint(page.paper,.95),3.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    pen.strokePath(outline,QPen(page.accent,1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    pen.restore();
}
void paintPage(QPainter& pen,Page& page,const Layout& o,QSize pixels){
    if(o.plain){pen.drawImage(QRect(QPoint(),pixels),page.drawn.image);return;}
    pen.save();
    pen.scale(pixels.width()/page.units.width(),pixels.height()/page.units.height());
    pen.setRenderHint(QPainter::Antialiasing,true);pen.setRenderHint(QPainter::SmoothPixmapTransform);
    pen.setRenderHint(QPainter::TextAntialiasing,true);
    pen.fillRect(QRectF(QPointF{},page.units),page.paper);
    drawFrameInto(pen,page,o,false);
    focusArea(pen,page,o.highlight);
    if(o.neatline){
        pen.setPen(QPen(tint(page.ink,.56),.95));pen.setBrush(Qt::NoBrush);pen.drawRect(page.map);
    }
    grid(pen,page,o);inset(pen,page,o);
    drawLegend(pen,page,o);
    drawText(pen,page,o,"note",o.annotation);
    scaleBar(pen,page,o);north(pen,page,o);
    drawText(pen,page,o,"title",o.title);
    drawText(pen,page,o,"subtitle",o.subtitle);
    drawText(pen,page,o,"byline",o.byline);
    drawText(pen,page,o,"crs",page.crs);
    for(const auto& note:o.notes)drawText(pen,page,o,note.key,note.text);
    pen.restore();
}
QImage compose(Page& page,const Layout& o){
    QImage result;
    if(o.plain)result=page.drawn.image.convertToFormat(QImage::Format_RGB888);
    else{
        result=QImage(page.pixels,QImage::Format_RGB32);
        if(result.isNull())problem("输出地图过大，请降低分辨率。");
        QPainter pen(&result);paintPage(pen,page,o,page.pixels);pen.end();
    }
    if(o.grayscale)result=result.convertToFormat(QImage::Format_Grayscale8).convertToFormat(QImage::Format_RGB888);
    if(result.isNull())problem("绘制地图失败，请检查内存或减小分辨率。");
    return result;
}
// Translate only colour attributes in the SVG generated here. In particular,
// never rewrite a place name or an image data URI that happens to contain a
// colour code. Raster samples are converted before the paint engine embeds them.
void graySvg(QIODevice& src,QIODevice& dst){
    if(!src.seek(0))problem("无法读取 SVG 草图。");
    QXmlStreamReader xml(&src);QXmlStreamWriter out(&dst);
    while(!xml.atEnd()){
        xml.readNext();
        if(xml.hasError())break;
        if(!xml.isStartElement()){out.writeCurrentToken(xml);continue;}
        out.writeStartElement(xml.qualifiedName().toString());
        for(const auto& ns:xml.namespaceDeclarations())
            out.writeNamespace(ns.namespaceUri().toString(),ns.prefix().toString());
        for(const auto& attribute:xml.attributes()){
            auto name=attribute.qualifiedName().toString();
            auto value=attribute.value().toString();
            if(name=="fill"||name=="stroke"||name=="stop-color"||name=="color"){
                auto c=QColor::fromString(value);
                if(c.isValid()){
                    const int n=qGray(c.rgb());
                    value=QColor(n,n,n).name();
                }
            }
            out.writeAttribute(name,value);
        }
    }
    if(xml.hasError()||out.hasError())problem("无法生成灰度 SVG。请检查地图文字或磁盘空间。");
}
void world(const QString& path,const Page& page,const QString& crs) {
    const auto& r=page.drawn.view;
    auto width=r.width()/page.pixels.width(),height=r.height()/page.pixels.height();
    auto base=QFileInfo(path).dir().absoluteFilePath(QFileInfo(path).completeBaseName());
    auto write=[&](const QString& suffix,const QByteArray& bytes) {
        QFile file(base+suffix);
        if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.flush())problem("坐标文件写入失败。");
    };
    QByteArray lines;
    for(double val:{width,0.,0.,-height,r.left()+width/2,r.bottom()-height/2})
        lines+=QByteArray::number(val,'g',17)+"\n";
    write(".pgw",lines);
    if(!crs.isEmpty()) {
        auto sr=parseCrs(crs);sr.morphToESRI();
        write(".prj",asWkt(sr).toUtf8());
    }
}
void geotiff(const QString& path,const Page& page,const QString& crs) {
    const auto& r=page.drawn.view;
    auto size=page.pixels;
    auto* driver=GetGDALDriverManager()->GetDriverByName("GTiff");
    if(!driver)problem("缺少 GeoTIFF 支持。");
    const char* options[]={"COMPRESS=DEFLATE","TILED=YES",nullptr};
    std::unique_ptr<GDALDataset> ds(driver->Create(path.toUtf8(),size.width(),size.height(),3,GDT_Byte,options));
    if(!ds)problem("GeoTIFF 创建失败。",true);
    double affine[]={r.left(),r.width()/size.width(),0.,r.bottom(),0.,-r.height()/size.height()};
    if(ds->SetGeoTransform(affine)!=CE_None || ds->SetProjection(crs.toUtf8())!=CE_None)
        problem("写入空间参考失败。",true);
    auto image=page.drawn.image.convertToFormat(QImage::Format_RGB888);
    if(image.isNull() || ds->RasterIO(GF_Write,0,0,size.width(),size.height(),image.bits(),size.width(),size.height(),
            GDT_Byte,3,nullptr,3,image.bytesPerLine(),1,nullptr)!=CE_None || ds->Close()!=CE_None)
        problem("地图影像写入失败。",true);
}
}
LayoutResult layoutSample(const Project& scene,const Layout& o,int edge,LayoutCache* cache){
    auto page=prepare(scene,o,edge,cache);
    LayoutResult result;
    result.image=compose(page,o);result.warnings=page.warnings;
    result.checks=page.checks;
    result.rows=page.rows;result.mapView=page.drawn.view;result.denominator=page.denominator;
    if(!o.plain){
        result.checks+=inspectPaper(o,page.entries,page.textBounds,page.paper,page.ink,page.accent,page.legendColor);
        const auto sx=page.map.width()/page.primarySize.width();
        const auto sy=page.map.height()/page.primarySize.height();
        auto transform=[&](QPointF pt){return page.map.topLeft()+QPointF(pt.x()*sx,pt.y()*sy);};
        result.spots=page.drawn.annotation.spots;
        for(auto& item:result.spots){
            item.anchor=transform(item.anchor);
            item.bounds=QRectF(transform(item.bounds.topLeft()),transform(item.bounds.bottomRight()));
        }
    }
    return result;
}
QImage layoutPreview(const Project& scene,const Layout& o,int edge){
    return layoutSample(scene,o,edge).image;
}
QStringList writeMapBook(const Project& project,const QVector<BookPage>& pages,const QString& target){
    if(pages.isEmpty()||pages.size()>MaxBookPages)problem(QString("请选取 1 到 %1 页地图。").arg(MaxBookPages));
    if(QFileInfo(target).suffix().compare("pdf",Qt::CaseInsensitive)!=0)problem("合订地图的文件扩展名应为 .pdf。");
    const auto& first=pages.first().layout;
    if(first.dpi<72||first.dpi>600)problem("输出分辨率需在 72 与 600 dpi 之间。");
    NewDataset output(target);QFile device(output.path());
    if(!device.open(QIODevice::WriteOnly))problem("创建 PDF 文件失败。");
    {
        QPdfWriter pdf(&device);pdf.setCreator("MYGIS 2.1");
        pdf.setTitle(pages.size()==1?first.title:QStringLiteral("MYGIS 地图集"));
        pdf.setResolution(first.dpi);
        if(first.grayscale)pdf.setColorModel(QPdfWriter::ColorModel::Grayscale);
        QPainter pen;
        for(int i=0;i<pages.size();++i){
            const auto& plan=pages.at(i);
            const auto& o=plan.layout;
            if(o.plain||o.dpi!=first.dpi||o.grayscale!=first.grayscale)
                problem("PDF 各页需要使用同一分辨率与色彩模式，请检查合订设置。");
            Project scene=project;switchMap(scene,plan.mapIndex);
            progress(double(i)/pages.size(),QString("排版第 %1 / %2 页  ·  %3").arg(i+1).arg(pages.size())
                     .arg(plan.caption.isEmpty()?scene.mapName:plan.caption));
            auto px=outputPixels(o);
            auto page=prepare(scene,o,std::max(px.width(),px.height()),nullptr,true);
            auto mm=sheetMM(o);
            if(mm.width()>mm.height())mm.transpose();
            QPageSize paper(mm,QPageSize::Millimeter,"MYGIS",QPageSize::ExactMatch);
            if(!pdf.setPageLayout(QPageLayout(paper,o.portrait?QPageLayout::Portrait:QPageLayout::Landscape,
                                               QMarginsF{},QPageLayout::Millimeter)))problem("无法设置 PDF 纸张尺寸。");
            if(i==0){
                if(!pen.begin(&pdf))problem("PDF 画布初始化失败。");
            }else if(!pdf.newPage())problem("PDF 新建页面失败。");
            paintPage(pen,page,o,{pdf.width(),pdf.height()});
        }
        if(!pen.end())problem("PDF 渲染失败。");
    }
    if(!device.flush()||device.error()!=QFile::NoError)problem("写入地图集失败，请检查磁盘空间。");
    device.close();progress(1,"保存 PDF");return output.commit();
}
QStringList writeLayout(const Project& scene,const Layout& opt,const QString& target) {
    QString suffix=QFileInfo(target).suffix().toLower();
    if(suffix!="png"&&!((suffix=="pdf"||suffix=="svg")&&!opt.plain)&&!(opt.plain&&(suffix=="tif"||suffix=="tiff")))
        problem("排版地图可保存为 PDF、SVG 或 PNG，纯地图可保存为 GeoTIFF 或 PNG。");
    if(opt.dpi<72||opt.dpi>600)problem("输出分辨率需在 72 与 600 dpi 之间。");
    if(suffix=="pdf")return writeMapBook(scene,{{scene.mapIndex,opt}},target);
    if(opt.plain&&scene.crs.isEmpty())problem("请先定义地图坐标系，再导出带地理定位的地图。");
    NewDataset output(target);
    auto px=outputPixels(opt);
    auto page=prepare(scene,opt,std::max(px.width(),px.height()),nullptr,suffix=="svg");
    progress(.8,"写入地图文件");
    if(suffix=="svg"){
        QFile device(output.path());
        if(!device.open(QIODevice::WriteOnly))problem("创建排版文件失败。");
        {
            // SVG 1.1 honours painter clipping at frame boundaries. Raster
            // layers are embedded, paths and layout text stay individually editable.
            QTemporaryFile temp(output.path()+".XXXXXX");
            if(opt.grayscale&&!temp.open())problem("无法创建灰度 SVG 草图。");
            QSvgGenerator svg(QSvgGenerator::SvgVersion::Svg11);
            svg.setOutputDevice(opt.grayscale?static_cast<QIODevice*>(&temp):&device);
            svg.setSize(page.pixels);svg.setViewBox(QRect(QPoint(),page.pixels));svg.setResolution(opt.dpi);
            svg.setTitle(opt.title);svg.setDescription("MYGIS · 地图矢量、排版文字与内嵌栅格");
            QPainter pen(&svg);
            if(!pen.isActive())problem("SVG 画布初始化失败。");
            paintPage(pen,page,opt,page.pixels);
            if(!pen.end())problem("SVG 渲染失败。");
            if(opt.grayscale)graySvg(temp,device);
        }
        if(!device.flush()||device.error()!=QFile::NoError)problem("排版文件写入失败。");
        device.close();
    }else if(suffix=="png"){
        auto image=compose(page,opt);
        image.setDotsPerMeterX(qRound(opt.dpi/.0254));image.setDotsPerMeterY(qRound(opt.dpi/.0254));
        QImageWriter writer(output.path(),"png");
        if(!writer.write(image))problem("地图写入失败。"+writer.errorString());
        if(opt.plain)world(output.path(),page,scene.crs);
    }else{
        if(opt.grayscale)page.drawn.image=compose(page,opt);
        geotiff(output.path(),page,scene.crs);
    }
    return output.commit();
}
} // namespace mygis
