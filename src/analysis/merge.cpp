#include "analysis/merge.h"
#include "analysis/operation.h"
#include "core/geo.h"
#include "core/context.h"
#include "core/vector_io.h"

namespace mygis {
namespace {
int family(OGRwkbGeometryType type){
    switch(wkbFlatten(type)){
    case wkbPoint:case wkbMultiPoint:return 1;
    case wkbLineString:case wkbMultiLineString:return 2;
    case wkbPolygon:case wkbMultiPolygon:return 3;
    default:return 0;
    }
}
Field unite(Field existing,const Field& incoming){
    auto a=existing.type,b=incoming.type;
    if(a==b&&existing.subtype==incoming.subtype){
        if(existing.width&&incoming.width)existing.width=std::max(existing.width,incoming.width);
        else existing.width=0;
        existing.precision=std::max(existing.precision,incoming.precision);
        return existing;
    }
    if(a==OFTBinary||b==OFTBinary)problem("二进制字段「"+existing.name+"」与其他类型冲突，请先改名。");
    if(a==b)return {existing.name,a};
    if(a==OFTInteger)std::swap(a,b);
    if(b==OFTInteger&&(a==OFTInteger64||a==OFTReal))return {existing.name,a};
    // Integer64 + double cannot round-trip long identifiers. Text is lossless.
    return {existing.name,OFTString};
}
QVariant promote(const QVariant& value,OGRFieldType from,OGRFieldType to){
    if(value.isNull())return {};
    if(from==to)return value;
    if(to==OFTInteger64)return value.toLongLong();
    if(to==OFTReal)return value.toDouble();
    if(from==OFTReal)return QString::number(value.toDouble(),'g',17);
    return value.toString();
}
}
VectorData mergeLayers(const Project& project,const QVector<QUuid>& order,bool selected) {
    if(order.size()<2)problem("请至少选择两个同类矢量图层。");
    VectorData out;out.crs=requireLayer(project,order.first()).crs();
    QSet<QUuid> visited;
    QHash<QString,int> columns;QVector<QVector<int>> mapping;
    QStringList promoted;
    for(auto id:order){
        if(visited.contains(id))problem("参与合并的图层重复。");
        visited.insert(id);
        const auto& l=requireLayer(project,id);
        if(l.raster)problem("合并矢量图层不接受影像。");
        if(l.crs().isEmpty())problem("合并前请先为「"+l.name+"」指定真实坐标系。");
        if(selected&&l.selected.isEmpty())problem("「"+l.name+"」中没有选择要素。请检查勾选范围。");
        QSet<QString> local;QVector<int> index;
        for(const auto& f:l.data.fields){
            auto key=f.name.toCaseFolded();
            if(local.contains(key))problem("「"+l.name+"」中存在同名字段，请先核对字段名。");
            local.insert(key);
            if(!columns.contains(key)){
                columns.insert(key,int(out.fields.size()));out.fields<<f;
            } else {
                auto& existing=out.fields[columns[key]];
                auto widened=unite(existing,f);
                if(widened.type==OFTString&&(existing.type!=OFTString||f.type!=OFTString))
                    promoted<<widened.name;
                existing=widened;
            }
            index<<columns[key];
        }
        mapping<<index;
    }
    out.fields.append({uniqueField(out.fields,"来源图层"),OFTString});
    out.fields.append({uniqueField(out.fields,"来源FID"),OFTInteger64});
    promoted.removeDuplicates();
    if(!promoted.isEmpty())out.warnings<<"字段类型不同，已统一为文本以保留数值精度。"+promoted.join("、");
    int kind=0;
    qint64 processed=0;
    for(int i=0;i<order.size();++i){
        const auto& l=requireLayer(project,order[i]);
        Transform convert(l.crs(),out.crs);
        const auto& index=mapping.at(i);
        progress(double(i)/order.size(),"合并 "+l.name);
        for(int row=0;row<l.data.features.size();++row) {
            if(selected&&!l.selected.contains(row))continue;
            progress();
            const auto& f=l.data.features[row];
            if(present(f.geom)){
                auto current=family(f.geom->getGeometryType());
                if(!current||(kind&&current!=kind))problem("图层几何类别不同。请选择一组点、一组线或一组面，单部件与多部件可以混用。");
                kind=current;
            }
            if(f.values.size()!=l.data.fields.size())problem("字段与属性数目不一致，请先核对源数据。");
            Feature result{convert(f.geom),{},++processed};
            result.values.resize(out.fields.size()-2);
            for(int j=0;j<index.size();++j){
                auto k=index[j];
                result.values[k]=promote(f.values[j],l.data.fields[j].type,out.fields[k].type);
            }
            result.values<<l.name<<QVariant::fromValue(f.fid);
            out.features.append(std::move(result));
        }
    }
    if(!kind)problem("没有可以合并的有效几何。");
    out.geometryType=inferredGeometry(out);
    return out;
}
}
