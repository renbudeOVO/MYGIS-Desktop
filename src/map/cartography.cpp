#include "map/cartography.h"
#include <QRegularExpression>
#include <cmath>
namespace mygis {
const QVector<MapTheme>& mapThemes(){
    static const QVector<MapTheme> styles{
        {"print","松石印本","论文、报告与打印","#f8f7f3","#acd3e3","#c2ddc1","#ffffff","#d3cec1",
         "#ede7da","#22383c","#087970",{"#00877c","#d36835","#745aa0","#c33d5c","#4077a9"},"stone"},
        {"field","山川地貌","自然、生态与地形","#f4f4e8","#83bed0","#afd29c","#fffceb","#c8bdad",
         "#e9dfc5","#243d30","#ba4e22",{"#bd5524","#116e66","#675498","#b02942","#315979"},"alpine"},
        {"coast","海岸蓝图","街区、水系与交通","#f0f6f9","#91c7ec","#c3e3cd","#ffffff","#bccdd7",
         "#e1eaf0","#142f4a","#1d6399",{"#1a6fbd","#e47730","#92519b","#178877","#c13d59"},"mist"},
        {"dusk","暮色路网","暗色底图与高亮线路","#17232f","#244760","#203f3c","#405163","#374656",
         "#243240","#e1eff9","#ffd681",{"#ffb654","#58d7ca","#be9df6","#f07e89","#92c9ff"},"mist"},
        {"warm","砂岩旧城","建筑、人文与历史","#f7eedb","#96bcbf","#bec69d","#fff9e8","#d2ae91",
         "#ecdbc5","#4e3c32","#9f452d",{"#b03d28","#207b72","#95557c","#30638a","#a96915"},"clay"},
        {"ink","铅灰单色","简报、黑白与单色打印","#ffffff","#bfc3c4","#dddedd","#ffffff","#c3c4c4",
         "#eeeeee","#202324","#212426",{"#222222","#686868","#969696","#424242","#777777"},"stone"}
    };
    return styles;
}
QString guessRole(const Layer& layer){
    if(layer.raster)return layer.rasterStyle.mode=="relief"?"relief":"keep";
    const QString n=layer.name.toLower();
    auto any=[&](std::initializer_list<const char*> words){
        for(auto* word:words)if(n.contains(QString::fromUtf8(word)))return true;
        return false;
    };
    const auto type=wkbFlatten(layer.data.geometryType);
    const bool point=type==wkbPoint||type==wkbMultiPoint;
    const bool line=type==wkbLineString||type==wkbMultiLineString;
    if(point&&layer.symbol.labelField>=0&&(layer.symbol.pointSize<2||any({"地名","名字","标注","注记","label","place"})))return "label";
    if(any({"公交","地铁","路线","轨道","路径","线路","route","metro","transit","rail","bus"}))
        return point?"accent":"route";
    if(any({"河","湖","水系","水体","水面","水库","海洋","水域","river","lake","water","hydro","stream","ocean"}))return "water";
    if(any({"等高线","等深线","contour","isoline"}))return "contour";
    if(any({"绿地","公园","植被","绿化","草地","林地","林场","树林","park","forest","wood","green","grass"}))return "park";
    if(any({"建筑","楼房","楼宇","建物","房屋","build","house","roof"}))return "building";
    if(any({"桥梁","干道","街道线","街路","道路","路网","公路","高速","avenue","road","highway","street","bridge"}))return "street";
    if(any({"地块","用地","街区","土地","底图","行政区","边界面","landuse","block","parcel","district"}))return "land";
    if(layer.symbol.classifyField>=0&&layer.symbol.scheme!="category")return "thematic";
    return point?"accent":line?"route":"thematic";
}
QColor roleColor(const MapTheme& t,const QString& id){
    if(id=="water")return t.water;
    if(id=="park")return t.park;
    if(id=="street")return t.street;
    if(id=="building")return t.building;
    if(id=="land")return t.land;
    if(id=="route")return t.lines.first();
    if(id=="label"||id=="contour")return t.ink;
    return t.accent;
}
namespace {
QColor mix(QColor a,QColor b,double ratio){
    auto m=[&](int x,int y){return std::clamp(qRound(x+(y-x)*ratio),0,255);};
    return QColor(m(a.red(),b.red()),m(a.green(),b.green()),m(a.blue(),b.blue()));
}
QColor category(const MapTheme& t,int i){
    auto base=t.lines.at(i%t.lines.size());
    const int cycle=i/int(t.lines.size());
    if(!cycle)return base;
    auto h=base.hslHue();
    if(h<0)return QColor::fromHsl(0,0,45+(i*47)%170);
    return QColor::fromHsl((h+cycle*37)%360,base.hslSaturation(),std::clamp(base.lightness()+(cycle%2?-18:18),68,202));
}
}
void applyTheme(MapState& map,const MapTheme& t,const ThemeOptions& options){
    map.background=t.paper;
    for(auto& l:map.layers){
        if(options.visibleOnly&&!l.shown())continue;
        const auto role=options.role.value(l.id,guessRole(l));
        if(role=="keep")continue;
        if(l.raster){
            if(role=="relief"&&l.rasterStyle.mode=="relief")l.rasterStyle.ramp=t.relief;
            continue;
        }
        auto& s=l.symbol;
        const bool point=wkbFlatten(l.data.geometryType)==wkbPoint||wkbFlatten(l.data.geometryType)==wkbMultiPoint;
        const bool line=wkbFlatten(l.data.geometryType)==wkbLineString||wkbFlatten(l.data.geometryType)==wkbMultiLineString;
        s.color=roleColor(t,role);
        if(role=="contour")s.color=mix(t.ink,t.park,.42);
        if(role=="water"&&line)s.color=mix(t.water,t.ink,.27);
        if(options.legibility){
            s.lettering.ink=t.ink;s.lettering.halo=t.paper;s.lettering.halo.setAlpha(235);
            if(point&&s.outline>0)s.stroke=t.paper;
            if(line&&role=="route"){
                s.stroke=t.paper;s.casing=std::max(s.casing,.9);
                s.outline=std::max(s.outline,1.8);
            }else if(line&&role=="street"&&s.casing>0)s.stroke=t.land;
            else if(!point&&!line&&s.outline>0)s.stroke=mix(s.color,t.ink,.29);
        }
        if(options.keepCategories||s.palette.isEmpty())continue;
        const int n=int(s.palette.size());
        for(int i=0;i<n;++i){
            const double r=n==1?.5:double(i)/(n-1);
            if(s.scheme!="category"){
                auto strong=t.accent;
                if(role!="thematic"&&role!="accent")strong=mix(s.color,t.ink,.51);
                s.palette[i]=mix(t.paper,strong,.13+.87*r);
            }else if(role=="land"){
                auto tone=category(t,i);
                if(s.categories.value(i).contains("公园"))s.palette[i]=t.park;
                else s.palette[i]=mix(t.land,tone,.055+.07*(i%3));
            }else if(role=="park"||role=="building"||role=="water"||role=="street")
                s.palette[i]=mix(s.color,i%2?t.ink:t.paper,.04+.14*r);
            else s.palette[i]=category(t,i);
        }
    }
}
} // namespace mygis
