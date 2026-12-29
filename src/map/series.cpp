#include "map/series.h"
#include "core/geo.h"
#include "core/context.h"
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace mygis {
namespace {
bool isArea(OGRwkbGeometryType type){
    const auto kind=wkbFlatten(type);
    return kind==wkbPolygon||kind==wkbMultiPolygon;
}
} // namespace
QString areaTitle(const QString& pattern,const QString& area,const QString& map,int row){
    // Literal, single-pass substitution. A field value cannot expand tokens.
    static const QRegularExpression match(R"(\{(名称|图名|编号)\})");
    QString result;int position=0;
    for(auto it=match.globalMatch(pattern);it.hasNext();){
        const auto hit=it.next();auto kind=hit.captured(1);
        result+=pattern.mid(position,hit.capturedStart()-position);
        result+=kind=="名称"?area:kind=="图名"?map:QString::number(row+1);
        position=int(hit.capturedEnd());
    }
    return (result+pattern.mid(position)).trimmed();
}
namespace {
int roundedScale(double value){
    if(!std::isfinite(value)||value<=0||value>1.e9)
        problem("区域所需比例超出支持范围。请检查坐标系和区域边界。");
    value=std::max(1.,value);
    const auto decade=std::pow(10.,std::floor(std::log10(value)));
    for(double step:{1.,1.25,1.5,2.,2.5,3.,4.,5.,6.,7.5,8.,10.})
        if(step*decade>=value)return int(std::ceil(step*decade));
    return int(std::ceil(value));
}
} // namespace
bool isAreaIndex(const Layer& layer){
    if(layer.raster||layer.data.features.isEmpty())return false;
    if(isArea(layer.data.geometryType))return true;
    if(wkbFlatten(layer.data.geometryType)!=wkbUnknown)return false;
    for(const auto& feature:layer.data.features)
        if(present(feature.geom))return isArea(feature.geom->getGeometryType());
    return false;
}
QString areaName(const Layer& layer,int field,int row){
    if(row<0||row>=layer.data.features.size())return {};
    if(field>=0&&field<layer.data.fields.size()){
        auto name=layer.data.features.at(row).values.value(field).toString().simplified();
        if(!name.isEmpty())return name.left(128);
    }
    return QString("区域 %1").arg(row+1);
}
QVector<BookPage> areaPages(const Project& scene,const Layout& page,const AreaOptions& series){
    const auto found=std::find_if(scene.layers.cbegin(),scene.layers.cend(),[&](const Layer& layer){
        return layer.id==series.layer;
    });
    if(found==scene.layers.cend()||!isAreaIndex(*found))problem("请选择包含区县、地块等面要素的图层。");
    const auto& index=*found;
    if(scene.crs.isEmpty()||index.crs().isEmpty())problem("按区出图需要地图和区域图层都具有正确的坐标系。");
    if(series.rows.isEmpty()||series.rows.size()>MaxBookPages)problem(QString("请勾选 1 至 %1 个区域。").arg(MaxBookPages));
    if(series.field< -1||series.field>=index.data.fields.size())problem("用于命名的字段不存在。");
    if(series.margin<.02||series.margin>.5||!std::isfinite(series.margin))problem("四周留白需要在 2% 与 50% 之间。");
    if(series.title.size()>220||(!series.title.contains("{名称}")&&!series.title.contains("{编号}")))
        problem("页标题请保留 {名称} 或 {编号}，便于区分每页。");
    QHash<QString,int> names;QSet<int> seen;
    for(int row:series.rows){
        if(row<0||row>=index.data.features.size()||seen.contains(row))problem("区域已变化或存在重复选择，请重新选择。");
        seen.insert(row);++names[areaName(index,series.field,row)];
    }
    auto base=page;
    base.plain=false;base.format="pdf";base.selected=false;base.whole=false;base.fillFrame=false;
    base.fixedCrs=scene.crs;base.targetScale=0;
    // A static inset and a fixed paper offset can describe a different area.
    // The shared legend is for the whole map, not per-area feature counts.
    base.inset=false;base.insetTerrain=false;base.insetMap={};base.counts=false;
    base.labelEdits.clear();base.highlight={};
    base.ratio=true;base.scale=true;
    showPart(base,"title",true);
    if(base.legend)base.entryCount=int(arrangeLegend(layoutRows(scene),base).size());
    QRectF frame;
    for(const auto& part:layoutParts(base))if(part.key=="map")frame=part.bounds;
    if(!frame.isValid())problem("请在版式中设置主图框。");
    const auto physical=frame.size()*(sheetMM(base).width()/sheetSize(base).width()/1000.);
    Transform transform(index.crs(),scene.crs);
    QVector<BookPage> pages;
    int common=1;
    for(int row:series.rows){
        progress(double(pages.size())/series.rows.size(),"检查分区范围");
        auto name=areaName(index,series.field,row);
        if(names.value(name)>1)name+=QString("（第 %1 条）").arg(row+1);
        const auto& raw=index.data.features.at(row).geom;
        if(!present(raw)||!isArea(raw->getGeometryType()))problem(name+" 缺少有效的面边界，请取消勾选或修复后重试。");
        auto region=transform(raw);
        if(!present(region)||!region->IsValid())problem(name+" 的边界无效，请先执行几何修复。");
        auto b=boundsOf(region);
        QRectF box(b.MinX,b.MinY,b.MaxX-b.MinX,b.MaxY-b.MinY);
        if(!box.isValid())problem(name+" 的边界没有有效面积。");
        double metres=metersPerUnit(scene.crs,box.center());
        // Use exactly the same centre-based metres conversion as the layout
        // renderer. The small guard also covers output pixel rounding.
        const auto denominator=roundedScale(std::max(box.width()/physical.width(),box.height()/physical.height())*
                                            metres*(1.+2.*series.margin)*1.006);
        auto sheet=base;
        sheet.title=areaTitle(series.title,name,scene.mapName,row);
        sheet.fixedView=box;sheet.targetScale=denominator;
        if(series.emphasize)sheet.highlight=region;
        common=std::max(common,denominator);
        pages<<BookPage{scene.mapIndex,std::move(sheet),name};
    }
    if(series.uniform)for(auto& item:pages)item.layout.targetScale=common;
    return pages;
}
} // namespace mygis
