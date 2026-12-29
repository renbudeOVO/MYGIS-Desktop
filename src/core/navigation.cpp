#include "core/navigation.h"
#include "core/context.h"
#include "core/geo.h"
#include <QRegularExpression>
#include <algorithm>

namespace mygis {
void ViewTrail::reset(QRectF bounds){
    views.clear();index=-1;
    if(bounds.isValid())visit(bounds);
}
void ViewTrail::visit(QRectF bounds,bool merge){
    if(!bounds.isValid()||(index>=0&&views[index]==bounds))return;
    bool wasLast=index==views.size()-1;
    views.resize(index+1);
    if(merge&&index>0&&wasLast){views.last()=bounds;return;}
    if(views.size()>=80)views.removeFirst();
    views.append(bounds);index=int(views.size())-1;
}
std::optional<QRectF> ViewTrail::move(int offset){
    if(index<0||index+offset<0||index+offset>=views.size())return std::nullopt;
    index+=offset;return views[index];
}

PlaceList findPlaces(const Project& project,const QString& query,SearchScope scope,int limit){
    PlaceList out;
    auto append=[&](Place hit){
        if(out.results.size()>=limit){out.more=true;return false;}
        out.results.append(std::move(hit));return true;
    };
    auto keys=query.trimmed().split(QRegularExpression("\\s+"),Qt::SkipEmptyParts);
    if(keys.size()>12)problem("请减少搜索词的数量。");
    for(int i=0;i<project.bookmarks.size();++i) {
        auto& mark=project.bookmarks.at(i);
        if(!std::all_of(keys.cbegin(),keys.cend(),[&](auto& k){return mark.name.contains(k,Qt::CaseInsensitive);}))continue;
        auto p=mark.view.center();
        if(!append({{},-1,i,mark.name,"地图书签",
                    QString("X  %1    Y  %2").arg(p.x(),0,'g',9).arg(p.y(),0,'g',9)}))return out;
    }
    if(keys.isEmpty())return out;

    // Search visible layers in their stacking order, active layer first.
    for(int pass=0;pass<2;++pass)for(const auto& layer:project.layers){
        bool active=project.active==layer.id;
        if(layer.raster||active!=(pass==0)||(scope==SearchScope::Active&&!active)||
           (scope==SearchScope::Visible&&(!layer.shown()||layer.opacity<=0)))continue;
        QVector<int> indices;int preferred=-1;
        for(int c=0;c<layer.data.fields.size();++c){
            const auto& f=layer.data.fields[c];
            if(f.type==OFTBinary)continue;
            if(f.type==OFTString&&preferred<0)preferred=c;
            if(f.name.contains("名称")||f.name=="地名"||f.name.compare("name",Qt::CaseInsensitive)==0)preferred=c;
            indices.append(c);
        }
        QStringList terms=keys;
        if(terms.size()>1)terms.removeIf([&](auto& word){return layer.name.contains(word,Qt::CaseInsensitive);});
        if(terms.isEmpty())terms=keys;
        for(int i=0;i<layer.data.features.size();++i){
            if(!(i%256))progress();
            const auto& f=layer.data.features.at(i);if(!present(f.geom))continue;
            int mask=(1<<terms.size())-1;QString value,field;
            for(int c:indices){
                if(f.values.at(c).isNull())continue;
                const auto raw=f.values.at(c).toString();
                if(raw.isEmpty())continue;
                for(int t=0;t<terms.size();++t)if((mask&(1<<t))&&raw.contains(terms[t],Qt::CaseInsensitive)){
                    mask&=~(1<<t);
                    if(value.isEmpty()){field=layer.data.fields.at(c).name;value=raw.left(128);}
                }
                if(!mask)break;
            }
            if(mask)continue;
            auto name=preferred>=0?f.values.at(preferred).toString().trimmed().left(128):QString{};
            if(name.isEmpty())name=value;
            if(!append({layer.id,i,-1,name,layer.name,field+"   "+value+"    ·    第 "+QString::number(i+1)+" 条"}))
                return out;
        }
    }
    return out;
}
}
