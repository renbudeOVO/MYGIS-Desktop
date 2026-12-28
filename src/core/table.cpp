#include "core/table.h"
#include "core/references.h"
#include "core/geo.h"
#include "core/context.h"
#include "core/vector_io.h"
#include <QFileInfo>
#include <QRegularExpression>
#include <cmath>

namespace mygis {
namespace {
void inferColumn(VectorData& rows,int field) {
    auto& definition=rows.fields[field];
    bool hasValue=false,real=false,large=false;
    static const QRegularExpression leadingZero("^[+-]?0[0-9]");
    static const QRegularExpression digits("^[+-]?[0-9]+$");
    for(const auto& row:std::as_const(rows.features)) {
        auto s=row.values.at(field).toString();
        if(s.isEmpty())continue;
        if(s.trimmed()!=s||s.contains(leadingZero))return;
        hasValue=true;
        bool ok=false;
        if(s.contains(digits)) {
            qint64 n=s.toLongLong(&ok);
            if(!ok)return;
            if(n>9007199254740991LL||n< -9007199254740991LL)large=true;
        }else {
            double v=s.toDouble(&ok);
            if(!ok||!std::isfinite(v))return;
            real=true;
        }
    }
    // A string identifier with leading zeros or mixed int64 and fractional
    // data must never be silently rounded into an approximate identifier.
    if(!hasValue||(real&&large))return;
    definition.type=real?OFTReal:OFTInteger64;
    for(auto& row:rows.features) {
        auto& v=row.values[field];
        if(v.toString().isEmpty())v=QVariant();
        else if(real)v=v.toDouble();
        else v=v.toLongLong();
    }
}
Geometry decodeWkt(QString input) {
    QByteArray text=input.trimmed().toUtf8();
    const char* current=text.constData();
    OGRGeometry* raw=nullptr;
    CPLPushErrorHandler(CPLQuietErrorHandler);
    auto err=OGRGeometryFactory::createFromWkt(&current,nullptr,&raw);
    CPLPopErrorHandler();
    CPLErrorReset();
    if(err!=OGRERR_NONE || !raw)problem("WKT 几何无效");
    auto g=owned(raw);
    if(!present(g)||!QString::fromUtf8(current).trimmed().isEmpty())problem("WKT 为空或包含多余文本");
    return g;
}
}

void inferTableNumbers(VectorData& rows,int skip) {
    for(int i=0;i<rows.fields.size();++i) {
        progress(.85+.14*i/rows.fields.size(),"识别数值列");
        if(i!=skip&&rows.fields[i].type==OFTString)inferColumn(rows,i);
    }
}

bool isTable(const QString& path) {
    return QStringList{"csv","tsv","xlsx","ods"}.contains(QFileInfo(path).suffix().toLower());
}
TableMapping suggestedMapping(const VectorData& data) {
    TableMapping result;
    result.crs=data.crs;
    for(int i=0;i<data.fields.size();++i) {
        QString n=data.fields[i].name.trimmed().toLower();
        if(QStringList{"wkt","geometry","geom","geom_wkt","几何","几何文本"}.contains(n))result.wkt=i;
        if(QStringList{"x","lon","lng","long","longitude","经度","东经","横坐标","x坐标","东坐标","east","easting"}.contains(n))result.x=i;
        if(QStringList{"y","lat","latitude","纬度","北纬","纵坐标","y坐标","北坐标","north","northing"}.contains(n))result.y=i;
    }
    return result;
}

VectorData locateRows(VectorData rows,const TableMapping& map) {
    const auto sr=parseCrs(map.crs);
    bool wkt=map.wkt>=0;
    auto valid=[&](int i){return i>=0&&i<rows.fields.size();};
    if((wkt&&!valid(map.wkt))||(!wkt&&(!valid(map.x)||!valid(map.y)||map.x==map.y)))
        problem("请选择两个不同的 X 和 Y 字段，或指定一个 WKT 字段。");
    rows.crs=asWkt(sr);
    const bool degrees=sr.IsGeographic();
    int bad=0;
    QVector<QString> issues(rows.features.size());
    QString firstIssue;
    for(int i=0;i<rows.features.size();++i) {
        if(i%512==0)progress(.45+.4*i/rows.features.size(),"核对坐标并生成几何");
        auto& f=rows.features[i];
        try {
            if(wkt)f.geom=decodeWkt(f.values.value(map.wkt).toString());
            else {
                auto x=coordinateValue(f.values.value(map.x).toString(),degrees,true);
                auto y=coordinateValue(f.values.value(map.y).toString(),degrees,false);
                f.geom=owned(new OGRPoint(x,y));
            }
            auto bounds=boundsOf(f.geom);
            if(degrees&&(bounds.MinX< -180||bounds.MaxX>180||bounds.MinY< -90||bounds.MaxY>90))
                problem("经纬度超出范围，请核对原始坐标系和字段顺序");
        } catch(const Cancelled&){throw;}
        catch(const std::exception& e) {
            ++bad;f.geom.reset();
            issues[i]=QString::fromUtf8(e.what());
            if(firstIssue.isEmpty())firstIssue=QString("第 %1 条记录，%2").arg(i+1).arg(issues[i]);
        }
    }
    if(rows.features.isEmpty())problem("表中没有可读记录。");
    if(bad==rows.features.size())problem("所有记录都无法定位。"+firstIssue);
    if(map.inferNumbers)inferTableNumbers(rows,map.wkt);
    if(bad>0) {
        auto field=uniqueField(rows.fields,"定位提示");
        rows.fields.append({field,OFTString});
        for(int i=0;i<issues.size();++i)
            rows.features[i].values.append(issues[i].isEmpty()?QVariant():QVariant(issues[i]));
        rows.warnings<<QString("%1 条记录无法定位。已保留在属性表，详情见「%2」。").arg(bad).arg(field);
    }
    rows.geometryType=inferredGeometry(rows);
    progress(1,"生成表格图层");
    return rows;
}
} // namespace mygis
