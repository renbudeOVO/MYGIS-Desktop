#include "map/legend.h"
#include "map/renderer.h"
#include "analysis/raster.h"
#include "core/context.h"

namespace mygis {
QVector<LegendEntry> layerLegend(const Layer& l){
    QVector<LegendEntry> entries;
    if(!l.shown()||l.opacity<=0)return entries;
    if(l.raster){
        auto symbol=rasterLegend(l.image,l.rasterStyle);
        entries<<LegendEntry{{},l.name,-1};
        if(!symbol.caption.isEmpty()){
            entries<<LegendEntry{{},symbol.caption,symbol.ramp.isEmpty()?-2:3,symbol.ramp};
            entries.last().lowLabel=symbol.lowLabel;entries.last().highLabel=symbol.highLabel;
        }
        for(const auto& item:symbol.items)entries<<LegendEntry{item.second,item.first,0};
        return entries;
    }
    auto type=wkbFlatten(l.data.geometryType);
    int kind=(type==wkbPoint||type==wkbMultiPoint)?1:(type==wkbLineString||type==wkbMultiLineString)?2:0;
    if(kind==1 && l.symbol.pointSize<=0 && l.symbol.labelField>=0)return entries;
    if(l.symbol.palette.isEmpty()||l.symbol.classifyField<0)
        return {LegendEntry{l.symbol.color,l.name,kind}};
    entries<<LegendEntry{{},l.name,-1};
    for(int i=0;i<l.symbol.palette.size();++i)entries<<LegendEntry{l.symbol.palette[i],legendCaption(l,i),kind,{},i};
    for(int i=1;i<entries.size();++i)entries[i].count=0;
    int nulls=0,others=0,seen=0;
    for(const auto& feature:l.data.features){
        if(seen++%2048==0)progress();
        const auto index=symbolClass(l.symbol,feature);
        if(index==-2)++nulls;
        else if(index==-1)++others;
        else ++entries[index+1].count;
    }
    if(others)entries<<LegendEntry{l.symbol.color,"其他",kind,{},-1,others};
    if(nulls)entries<<LegendEntry{QColor("#9da8ad"),"空值",kind,{},-2,nulls};
    return entries;
}
} // namespace mygis
