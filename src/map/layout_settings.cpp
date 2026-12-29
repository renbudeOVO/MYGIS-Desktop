#include <QCryptographicHash>
#include "map/layout.h"
#include "core/context.h"
#include <QJsonArray>
#include <cmath>

namespace mygis {
QSizeF sheetMM(const Layout& o){
    QSizeF size=o.plain?QSizeF(297,210):o.paper=="a3"?QSizeF(420,297):o.paper=="slide"?QSizeF(254,142.875):
                o.paper=="square"?QSizeF(254,254):o.paper=="a5"?QSizeF(210,148):QSizeF(297,210);
    return o.portrait?size.transposed():size;
}
QSizeF sheetSize(const Layout& o){
    const auto mm=sheetMM(o);
    return mm*(1200./std::max(mm.width(),mm.height()));
}
QSize outputPixels(const Layout& o){return (sheetMM(o)*(o.dpi/25.4)).toSize();}
QRectF containPart(const QString& key,QRectF box,const Layout& o){
    const auto sheet=sheetSize(o);
    const auto min=key=="map"?QSizeF(115,98):key=="inset"?(o.insetTerrain?QSizeF(233,155):QSizeF(80,72)):
                   key=="legend"?QSizeF(110,58):key=="scale"?QSizeF(102,32):
                   key=="north"?QSizeF(30,30):QSizeF(46,16);
    if(!std::isfinite(box.x()+box.y()+box.width()+box.height()))box=QRectF(15,15,120,60);
    box.setSize(box.size().expandedTo(min).boundedTo(sheet));
    box.moveLeft(std::clamp(box.left(),0.,sheet.width()-box.width()));
    box.moveTop(std::clamp(box.top(),0.,sheet.height()-box.height()));
    return box;
}
bool partVisible(const Layout& o,const QString& key){
    if(key=="map")return true;
    if(key=="north")return o.north;
    if(key=="scale")return o.scale;
    if(key=="legend")return o.legend;
    if(key=="inset")return o.inset;
    return !o.hidden.contains(key);
}
void showPart(Layout& o,const QString& key,bool on){
    if(key=="map")return;
    if(key=="north")o.north=on;
    else if(key=="scale")o.scale=on;
    else if(key=="legend")o.legend=on;
    else if(key=="inset")o.inset=on;
    else{ o.hidden.removeAll(key);if(!on)o.hidden<<key; }
}
QString itemText(const Layout& o,const QString& key){
    if(key=="title")return o.title;
    if(key=="subtitle")return o.subtitle;
    if(key=="note")return o.annotation;
    if(key=="byline")return o.byline;
    if(key=="legend")return o.legendTitle;
    if(key=="inset")return o.insetTitle;
    for(const auto& note:o.notes)if(note.key==key)return note.text;
    return {};
}
void changeItemText(Layout& o,const QString& key,const QString& value){
    if(key=="title")o.title=value;
    else if(key=="subtitle")o.subtitle=value;
    else if(key=="note")o.annotation=value;
    else if(key=="byline")o.byline=value;
    else if(key=="legend")o.legendTitle=value;
    else if(key=="inset")o.insetTitle=value;
    else for(auto& note:o.notes)if(note.key==key){note.text=value;break;}
}
TextFormat textFormat(const Layout& o,const QString& id){
    if(o.fonts.contains(id))return o.fonts.value(id);
    TextFormat f;
    if(id=="title"){f.bold=true;f.size=32;}
    if(id=="subtitle")f.size=14;
    if(id=="note"){f.size=13;f.background=true;}
    if(id=="byline"||id=="crs"){f.size=12;f.alignment=id=="crs"?2:0;}
    if((id=="title"||id=="subtitle")&&o.preset=="report")f.alignment=1;
    if(id.startsWith("text-")){f.background=true;f.size=16;}
    return f;
}
void setPreset(Layout& o,const QString& id){
    o.preset=id;o.positions.clear();
    o.inset=id=="compare";o.insetTerrain=false;o.neatline=id!="edge";
    o.coordinates=id=="report";o.grid=id=="report"?2:1;
    for(auto key:{"title","subtitle","byline","note","crs"})o.fonts.remove(key);
    o.columns=0;
}
QVector<LayoutPart> layoutParts(const Layout& o){
    const auto sheet=sheetSize(o);double w=sheet.width(),h=sheet.height();
    if(o.plain)return {};
    const bool tall=w<h;
    const bool edge=o.preset=="edge",report=o.preset=="report",compare=o.preset=="compare";
    const bool note=partVisible(o,"note")&&!o.annotation.trimmed().isEmpty();
    const bool sub=partVisible(o,"subtitle")&&!o.subtitle.trimmed().isEmpty();
    const bool head=partVisible(o,"title")||sub;
    double margin=edge?24:40;
    double top=edge?margin:head?(sub?115.:94.):(o.coordinates?46.:margin);
    const auto bottom=h-(edge?24.:65.);
    const double side=std::clamp(w*.204,211.,252.);
    auto contentHeight=[&](double width,double maximum){
        if(o.entryCount<=0||o.positions.contains("legend")||o.positions.contains("map"))return maximum;
        double gap=std::min(14.,width*.065);
        int columns=o.columns>0?o.columns:std::clamp(int((width-gap)/(o.counts?195.:166.)),1,6);
        auto rows=(o.entryCount+columns-1)/columns;
        return std::min(maximum,std::max(106.,(o.legendTitle.isEmpty()?24.:55.)+rows*o.legendGap*o.legendSize*1.12));
    };
    QRectF m(margin,top,w-2*margin,bottom-top),legend,noteRect,inset;
    if(edge){
        legend={w-side-margin-16,top+20,side,contentHeight(side,bottom-top-(note?145:90))};
        noteRect={legend.left(),legend.bottom()+8,side,108};
    }else if(tall||report||compare){
        double space=o.legend?std::min((h-top-65)*.36,tall?304.:238.):note?102.:0.;
        if(o.legend)space=contentHeight((w-2*margin)*(note?.732:1),space);
        if(space>0)m.setBottom(bottom-space-18);
        double panel=w-2*margin;
        const double indent=note&&o.legend?panel*.268:0;
        legend={margin,bottom-std::max(106.,space),panel-indent,std::max(106.,space)};
        noteRect=o.legend?QRectF(legend.right()+9,legend.y(),panel*.268-9,legend.height()):
                          QRectF(margin,bottom-94,panel,94);
    }else{
        if(o.legend||note)m.setRight(w-margin-side-17);
        legend={w-margin-side,top,side,contentHeight(side,m.height()-(note?116.:0.))};
        noteRect={legend.left(),o.legend?legend.bottom()+10:top,side,106};
    }
    if(compare&&o.inset){
        if(tall){
            m.setHeight((m.height()-15)/2.);
            inset=m.translated(0,m.height()+15.);
        }else{
            m.setWidth((m.width()-15)/2.);
            inset=m.translated(m.width()+15.,0);
        }
    }
    auto actual=[&](const QString& key,const QRectF& fallback){
        return containPart(key,o.positions.value(key,fallback),o);
    };
    m=actual("map",m);
    if(inset.isEmpty()){
        double iw=std::min(265.,m.width()*.38),ih=std::min(206.,m.height()*.42);
        inset=QRectF(m.right()-iw-16-(edge&&o.legend?side+18:0),m.bottom()-ih-15,iw,ih);
    }
    QVector<LayoutPart> parts;
    auto add=[&](QString key,QString name,QRectF bounds){
        parts<<LayoutPart{key,name,actual(key,bounds),partVisible(o,key)};
    };
    add("map","主地图",m);
    add("inset","副图或局部放大图",inset);
    add("legend","图例",legend);
    add("note","地图说明",noteRect);
    add("scale","比例尺",{m.left()+14,m.bottom()-(o.ratio?77.:60.),203,o.ratio?63.:46.});
    add("north","指北针",{m.right()-79-(edge&&o.legend?side+20:0),m.top()+14,65,65});
    const double x=edge?margin+18:margin;
    const double titleWidth=edge?std::min(w-side-2*margin-141.,w*.59):w-margin*2;
    add("title","地图标题",{x,edge?margin+18:sub?16.:21.,titleWidth,51});
    add("subtitle","副标题",{x,edge?margin+68:66.,titleWidth,25});
    double fy=edge?h-margin-35:h-48;
    add("byline","署名与来源",{edge?margin+230:margin,fy,edge?w-2*margin-480:w-2*margin-233,27});
    add("crs","坐标系",{w-margin-220,fy,edge?200.:220.,27});
    for(int i=0;i<o.notes.size();++i){
        const auto& n=o.notes.at(i);
        add(n.key,QString("文本 %1").arg(i+1),{m.left()+24+i*6.,m.top()+80+i*19.,238,48});
    }
    return parts;
}

namespace {
QJsonArray rectJson(QRectF r){return {r.left(),r.top(),r.width(),r.height()};}
QRectF parseRect(QJsonValue value){
    auto a=value.toArray();
    if(a.size()!=4)return {};
    return {a[0].toDouble(),a[1].toDouble(),a[2].toDouble(),a[3].toDouble()};
}
QString colorName(QColor c){return c.isValid()?c.name(QColor::HexArgb):QString();}
QStringList strings(QJsonValue array,int limit,int length=300){
    QStringList result;QSet<QString> seen;
    for(const auto& v:array.toArray()){
        if(result.size()>=limit)break;
        if(!v.isString())continue;
        auto value=v.toString().left(length);
        if(!seen.contains(value)){seen.insert(value);result<<value;}
    }
    return result;
}
}
QJsonObject layoutJson(const Layout& o){
    QJsonObject boxes,fonts,aliases;
    for(auto it=o.positions.cbegin();it!=o.positions.cend();++it)boxes[it.key()]=rectJson(it.value());
    for(auto it=o.fonts.cbegin();it!=o.fonts.cend();++it){
        const auto& f=it.value();
        fonts[it.key()]=QJsonObject{{"family",f.family},{"size",f.size},{"color",colorName(f.color)},
                                   {"align",f.alignment},{"bold",f.bold},{"box",f.background}};
    }
    for(auto it=o.aliases.cbegin();it!=o.aliases.cend();++it)aliases[it.key()]=it.value();
    QJsonArray notes;
    for(const auto& n:o.notes)notes.append(QJsonObject{{"key",n.key},{"text",n.text}});
    return {{"version",1},{"title",o.title},{"subtitle",o.subtitle},{"note",o.annotation},{"byline",o.byline},
        {"portrait",o.portrait},{"legend",o.legend},{"scale",o.scale},{"north",o.north},{"labels",o.labels},
        {"selected",o.selected},{"plain",o.plain},{"coordinates",o.coordinates},{"theme",o.theme},{"dpi",o.dpi},{"targetScale",o.targetScale},
        {"paper",o.paper},{"format",o.format},{"preset",o.preset},{"inset",o.inset},{"whole",o.whole},
        {"grayscale",o.grayscale},{"neatline",o.neatline},{"counts",o.counts},{"ratio",o.ratio},{"wideRamp",o.wideRamp},
        {"match",o.matchExtent},{"locator",o.locator},{"fillFrame",o.fillFrame},{"columns",o.columns},{"grid",o.grid},
        {"northStyle",o.northStyle},{"scaleStyle",o.scaleStyle},{"legendSize",o.legendSize},
        {"legendOpacity",o.legendOpacity},{"legendGap",o.legendGap},{"legendTitle",o.legendTitle},
        {"zoom",o.insetZoom},{"cx",o.insetCenter.x()},{"cy",o.insetCenter.y()},
        {"insetTerrain",o.insetTerrain},{"mapId",o.insetMap.toString(QUuid::WithoutBraces)},{"insetTitle",o.insetTitle},
        {"accent",colorName(o.accent)},{"paperColor",colorName(o.paperColor)},{"ink",colorName(o.ink)},
        {"legendColor",colorName(o.legendColor)},{"positions",boxes},{"fonts",fonts},{"labelsByFeature",labelEditsJson(o.labelEdits)},
        {"hidden",QJsonArray::fromStringList(o.hidden)},{"texts",notes},
        {"order",QJsonArray::fromStringList(o.legendOrder)},{"excluded",QJsonArray::fromStringList(o.legendHidden)},
        {"aliases",aliases},{"fixedView",rectJson(o.fixedView)},{"fixedCrs",o.fixedCrs}};
}
Layout readLayout(const QJsonObject& j,const QString& defaultTitle){
    Layout o;
    o.title=j["title"].toString(defaultTitle).left(300);
    o.subtitle=j["subtitle"].toString().left(420);
    o.annotation=j["note"].toString().left(3000);o.byline=j["byline"].toString().left(600);
    o.portrait=j["portrait"].toBool();o.legend=j["legend"].toBool(true);o.north=j["north"].toBool(true);
    o.scale=j["scale"].toBool(true);o.labels=j["labels"].toBool(true);o.selected=j["selected"].toBool();
    o.plain=j["plain"].toBool();o.coordinates=j["coordinates"].toBool();
    o.wideRamp=j["wideRamp"].toBool(true);
    o.theme=std::clamp(j["theme"].toInt(),0,4);o.dpi=std::clamp(j["dpi"].toInt(300),72,600);
    o.labelEdits=loadLabelEdits(j["labelsByFeature"].toObject());
    o.targetScale=std::clamp(j["targetScale"].toInt(),0,1000000000);
    auto choice=[&](QString key,QStringList names){
        auto value=j[key].toString();return names.contains(value)?value:names.first();
    };
    o.paper=choice("paper",{"a4","a3","a5","slide","square"});
    o.format=choice("format",{"pdf","png","svg","tif","pgw"});
    o.preset=choice("preset",{"atlas","edge","report","compare"});
    o.insetTerrain=j["insetTerrain"].toBool();
    o.inset=j["inset"].toBool();o.whole=j["whole"].toBool();o.grayscale=j["grayscale"].toBool();
    o.neatline=j["neatline"].toBool(true);o.counts=j["counts"].toBool();o.ratio=j["ratio"].toBool();
    o.fillFrame=j["fillFrame"].toBool();
    o.matchExtent=j["match"].toBool();o.locator=j["locator"].toBool(true);
    o.columns=std::clamp(j["columns"].toInt(),0,6);o.grid=std::clamp(j["grid"].toInt(1),1,3);
    o.northStyle=std::clamp(j["northStyle"].toInt(),0,2);o.scaleStyle=std::clamp(j["scaleStyle"].toInt(),0,2);
    o.legendSize=std::clamp(j["legendSize"].toDouble(13),8.,28.);
    o.legendOpacity=std::clamp(j["legendOpacity"].toDouble(.96),0.,1.);
    o.legendGap=std::clamp(j["legendGap"].toDouble(1.52),1.12,2.5);
    o.legendTitle=j["legendTitle"].toString("图例").left(120);
    o.insetZoom=std::clamp(j["zoom"].toDouble(3),1.,50.);
    o.insetCenter={std::clamp(j["cx"].toDouble(.5),0.,1.),std::clamp(j["cy"].toDouble(.5),0.,1.)};
    o.insetMap=QUuid(j["mapId"].toString());o.insetTitle=j["insetTitle"].toString().left(200);
    o.accent=QColor(j["accent"].toString());o.ink=QColor(j["ink"].toString());
    o.paperColor=QColor(j["paperColor"].toString());o.legendColor=QColor(j["legendColor"].toString());
    const auto boxes=j["positions"].toObject(),fonts=j["fonts"].toObject(),aliases=j["aliases"].toObject();
    for(auto it=boxes.constBegin();it!=boxes.constEnd()&&o.positions.size()<70;++it){
        auto rect=parseRect(it.value());
        if(rect.isValid()&&it.key().size()<=64)o.positions[it.key()]=containPart(it.key(),rect,o);
    }
    for(auto it=fonts.constBegin();it!=fonts.constEnd()&&o.fonts.size()<70;++it){
        auto f=it.value().toObject();TextFormat t;
        t.family=f["family"].toString(t.family).left(128);t.size=std::clamp(f["size"].toDouble(14.),6.,110.);
        t.color=QColor(f["color"].toString());t.alignment=std::clamp(f["align"].toInt(),0,2);
        t.bold=f["bold"].toBool();t.background=f["box"].toBool();
        if(it.key().size()<=64)o.fonts[it.key()]=t;
    }
    o.hidden=strings(j["hidden"],70,64);
    QSet<QString> ids;
    for(const auto& record:j["texts"].toArray()){
        auto key=record.toObject()["key"].toString();
        if(o.notes.size()>=40)break;
        if(!key.startsWith("text-")||key.size()>64||ids.contains(key))continue;
        ids.insert(key);o.notes<<LayoutNote{key,record.toObject()["text"].toString().left(3000)};
    }
    o.legendOrder=strings(j["order"],15000);o.legendHidden=strings(j["excluded"],15000);
    for(auto it=aliases.constBegin();it!=aliases.constEnd()&&o.aliases.size()<15000;++it)
        if(it.key().size()<=300&&it.value().isString())o.aliases[it.key()]=it.value().toString().left(180);
    o.fixedView=parseRect(j["fixedView"]);o.fixedCrs=j["fixedCrs"].toString().left(65000);
    return o;
}
QVector<LegendRow> layoutRows(const Project& scene){
    QVector<LegendRow> rows;
    for(const auto& l:scene.layers){
        progress();int i=0;
        QSet<QString> used;
        for(auto item:layerLegend(l)){
            QString key=l.id.toString(QUuid::WithoutBraces)+"/";
            if(item.kind==-1)key+="header";
            else if(l.raster)key+="band-"+QString::number(i);
            else if(item.classIndex==-3){key+="symbol";item.count=int(l.data.features.size());}
            else{
                key+=QString::number(l.symbol.classifyField)+"/"+l.symbol.scheme+"/";
                if(l.symbol.scheme=="category"&&item.classIndex>=0){
                    auto value=l.symbol.categories.value(item.classIndex);
                    if(value.size()<=170)key+="key-"+value;
                    else key+="long-"+QString::fromLatin1(QCryptographicHash::hash(value.toUtf8(),QCryptographicHash::Sha256).toHex());
                }
                else key+="index-"+QString::number(item.classIndex);
            }
            if(used.contains(key))key=l.id.toString(QUuid::WithoutBraces)+"/repeated-"+QString::number(i);
            used.insert(key);++i;
            rows<<LegendRow{key,l.id,std::move(item)};
        }
    }
    return rows;
}
QVector<LegendRow> arrangeLegend(const QVector<LegendRow>& rows,const Layout& opt,bool includeHidden){
    QHash<QString,int> lookup;
    for(int i=0;i<rows.size();++i)lookup.insert(rows[i].key,i);
    QSet<QString> hidden(opt.legendHidden.cbegin(),opt.legendHidden.cend());
    QVector<LegendRow> result;
    auto insert=[&](const QString& key){
        if(!lookup.contains(key))return;
        auto item=rows.at(lookup.take(key));
        if(!includeHidden&&hidden.contains(key))return;
        auto caption=opt.aliases.value(key).simplified();
        if(!caption.isEmpty())item.entry.text=caption;
        result<<item;
    };
    for(const auto& key:opt.legendOrder)insert(key);
    for(const auto& row:rows)insert(row.key);
    return result;
}
} // namespace mygis
