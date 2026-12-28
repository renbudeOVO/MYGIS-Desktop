#include "core/references.h"
#include "core/context.h"
#include <ogr_srs_api.h>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <memory>

namespace mygis {
namespace {
QString chineseName(const QString& code,QString name) {
    if(code=="4326")return "WGS 84 经纬度";
    if(code=="4490")return "国家大地坐标系 2000 经纬度 CGCS2000";
    if(code=="3857")return "Web 墨卡托 网络地图";
    if(code=="4214")return "北京 1954 经纬度";
    if(code=="4610")return "西安 1980 经纬度";
    QStringList result;
    if(name.contains("CGCS2000"))result<<"国家大地坐标系 2000";
    if(name.contains("Beijing"))result<<"北京 1954";
    if(name.contains("Xian")||name.contains("Xi'an"))result<<"西安 1980";
    if(name.contains("Gauss-Kruger")) {
        result<<"高斯 克吕格";
        bool three=name.contains("3-degree");
        result<<(three?"三度带 3度带":"六度带 6度带");
        static const QRegularExpression cm("CM (\\d+)E"),zone("zone (\\d+)");
        auto c=cm.match(name),z=zone.match(name);
        if(c.hasMatch())result<<QString("中央经线 %1°E  无带号").arg(c.captured(1));
        else if(z.hasMatch()) {
            int n=z.captured(1).toInt();
            result<<QString("第 %1 带  含带号  中央经线 %2°E").arg(n).arg(three?3*n:6*n-3);
        }
    }else if(name.contains("UTM"))result<<"通用横轴墨卡托";
    else if(name.contains("Mercator"))result<<"墨卡托";
    else if(name.contains("Lambert"))result<<"兰伯特";
    return result.join(' ');
}
QString compact(QString q) {
    static const QRegularExpression spaces("[\\s/·:_()°-]");
    return q.remove(spaces).toCaseFolded();
}
}
bool ReferenceEntry::covers(QPointF p) const {
    return !hasBounds || (p.y()>=south&&p.y()<=north&&
        (east>=west?(p.x()>=west&&p.x()<=east):(p.x()>=west||p.x()<=east)));
}
const QVector<ReferenceEntry>& referenceCatalog() {
    static const QVector<ReferenceEntry> list=[] {
        int count=0;
        auto entries=OSRGetCRSInfoListFromDatabase("EPSG",nullptr,&count);
        if(!entries)problem("找不到本地坐标系数据库，请检查 PROJ 数据目录。");
        std::unique_ptr<OSRCRSInfo*,decltype(&OSRDestroyCRSInfoList)> release(entries,OSRDestroyCRSInfoList);
        QVector<ReferenceEntry> result;result.reserve(count);
        for(int i=0;i<count;++i) {
            auto& entry=*entries[i];
            if(entry.bDeprecated||(entry.eType!=OSR_CRS_TYPE_GEOGRAPHIC_2D &&entry.eType!=OSR_CRS_TYPE_PROJECTED))continue;
            ReferenceEntry item;
            item.code=QString::fromUtf8(entry.pszCode);item.name=QString::fromUtf8(entry.pszName);
            item.aliases=chineseName(item.code,item.name);
            item.area=QString::fromUtf8(entry.pszAreaName);
            item.searchable=compact("EPSG:"+item.code+" "+item.name+" "+item.aliases+" "+item.area);
            item.projected=entry.eType==OSR_CRS_TYPE_PROJECTED;item.hasBounds=entry.bBboxValid;
            item.west=entry.dfWestLongitudeDeg;item.east=entry.dfEastLongitudeDeg;
            item.north=entry.dfNorthLatitudeDeg;item.south=entry.dfSouthLatitudeDeg;
            result.append(item);
        }
        return result;
    }();
    return list;
}

QVector<int> referenceSearch(const QString& query,int kind) {
    const auto& items=referenceCatalog();
    QStringList words=query.trimmed().split(QRegularExpression("\\s+"),Qt::SkipEmptyParts);
    for(auto& word:words)word=compact(word);
    QVector<int> matches;
    static const QStringList frequent={"4326","4490","3857","4547","4526","32650","32649","4214","4610"};
    for(int i=0;i<items.size();++i) {
        const auto& item=items[i];
        if((kind==1&&item.projected)||(kind==2&&!item.projected))continue;
        if(std::all_of(words.cbegin(),words.cend(),[&](const QString& word){return item.searchable.contains(word);}))
            matches<<i;
    }
    auto term=compact(query);
    auto score=[&](int i) {
        if(items[i].code==term||"epsg"+items[i].code==term)return -1;
        int idx=frequent.indexOf(items[i].code);
        if(idx>=0)return idx;
        if(!words.isEmpty()&&items[i].code.startsWith(words.first()))return 20;
        return 30;
    };
    std::stable_sort(matches.begin(),matches.end(),[&](int a,int b){return score(a)<score(b);});
    return matches;
}

int utmFor(QPointF ll) {
    double x=ll.x(),y=ll.y();
    if(!std::isfinite(x)||!std::isfinite(y)||std::abs(x)>180||y< -80||y>=84)
        problem("此位置不在常规 UTM 分带范围，请手动选择投影。");
    int zone=std::clamp(int(std::floor((x+180.)/6))+1,1,60);
    if(y>=56&&y<64&&x>=3&&x<12)zone=32;
    if(y>=72&&x>=0&&x<42)zone=x<9?31:x<21?33:x<33?35:37;
    return (y<0?32700:32600)+zone;
}


double coordinateValue(const QString& text,bool geographic,bool horizontal) {
    QString t=text.trimmed().toUpper();
    if(t.isEmpty())problem(horizontal?"请输入经度或 X 坐标。":"请输入纬度或 Y 坐标。");
    if(!geographic) {
        bool ok=false;double v=t.toDouble(&ok);
        if(!ok||!std::isfinite(v))problem("投影坐标应为数值，请不要填写千位分隔符。");
        return v;
    }
    bool negative=t.startsWith('-');
    auto end=t.back();
    if(QString("EWSN东西南北").contains(end)) {
        if(horizontal!=QString("EW东西").contains(end))problem("经度使用 E 或 W，纬度使用 N 或 S。");
        if(t.startsWith('-')||t.startsWith('+'))problem("方向字母和正负号只需选一种。");
        negative=QString("WS西南").contains(end);t.chop(1);t=t.trimmed();
    }
    if(t.startsWith('-')||t.startsWith('+'))t.remove(0,1);
    static const QRegularExpression dms(R"re(^(\d+(?:\.\d+)?|\.\d+)(?:\s*(?:[°度:]|\s)\s*(\d+(?:\.\d+)?)(?:\s*(?:[′'分:]|\s)\s*(\d+(?:\.\d+)?)\s*["″秒]?)?\s*[′'分]?)?\s*[°度]?$)re");
    auto part=dms.match(t);
    if(!part.hasMatch())problem("请输入十进制度数或度分秒，例如 114.25 或 114°15′00″。");
    double d=part.captured(1).toDouble(),m=part.captured(2).toDouble(),s=part.captured(3).toDouble();
    if(m>=60||s>=60||(part.hasCaptured(2)&&std::floor(d)!=d)||(part.hasCaptured(3)&&std::floor(m)!=m))
        problem("请检查度分秒，分和秒均应小于 60，只有最后一项可以有小数。");
    const auto value=d+m/60.+s/3600.;
    if(value>(horizontal?180:90)||!std::isfinite(value))problem(horizontal?"经度应在 −180° 至 180° 之间。":"纬度应在 −90° 至 90° 之间。");
    return negative?-value:value;
}
QString sexagesimal(double degrees,bool horizontal) {
    qint64 n=std::llround(std::abs(degrees)*3600000.);
    return QString("%1°%2′%3″%4").arg(n/3600000).arg(n/60000%60,2,10,QChar('0'))
        .arg((n%60000)/1000.,6,'f',3,QChar('0')).arg(horizontal?(degrees<0?"W":"E"):(degrees<0?"S":"N"));
}
} // namespace mygis
