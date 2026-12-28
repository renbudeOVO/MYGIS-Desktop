#include "core/edit.h"
#include "core/context.h"
#include "core/vector_io.h"
#include <QLineF>
#include <algorithm>

namespace mygis {
namespace {
struct VertexVisitor {
    QVector<QPointF> points;
    int target=-1;
    QPointF destination;
    int index=0;
    void point(OGRPoint& pt) {
        if(target<0)points.append({pt.getX(),pt.getY()});
        else if(index==target) {pt.setX(destination.x());pt.setY(destination.y());}
        ++index;
    }
    void line(OGRLineString* g,bool ring) {
        int count=g->getNumPoints();
        if(ring && count>1)--count;
        for(int i=0;i<count;++i) {
            OGRPoint pt;g->getPoint(i,&pt);
            bool replace=index==target;
            point(pt);
            if(replace) {
                g->setPoint(i,&pt);
                if(ring && !i)g->setPoint(count,&pt);
            }
        }
    }
    void visit(OGRGeometry* g) {
        if(!g || g->IsEmpty())return;
        switch(wkbFlatten(g->getGeometryType())) {
        case wkbPoint:point(*g->toPoint());break;
        case wkbLineString:line(g->toLineString(),false);break;
        case wkbPolygon: {
            auto* p=g->toPolygon();
            line(p->getExteriorRing(),true);
            for(int i=0;i<p->getNumInteriorRings();++i)line(p->getInteriorRing(i),true);
            break;
        }
        case wkbMultiPoint:case wkbMultiLineString:case wkbMultiPolygon:case wkbGeometryCollection: {
            auto* c=g->toGeometryCollection();
            for(int i=0;i<c->getNumGeometries();++i)visit(c->getGeometryRef(i));
            break;
        }
        default:problem("该几何类型暂不支持移动顶点。");
        }
    }
};
}
QVector<QPointF> vertices(const Geometry& geom) {
    VertexVisitor visitor;
    visitor.visit(geom.get());
    return visitor.points;
}
Geometry shiftedVertex(const Geometry& geom,const QString& source,const QString& map,
                       QPointF start,QPointF end,double tolerance) {
    if(!present(geom))problem("该记录没有可编辑的几何。");
    const auto coords=vertices(geom);
    Transform display(source,map);
    VertexVisitor visitor;
    for(int i=0;i<coords.size();++i) {
        double d=QLineF(display(coords[i]),start).length();
        if(d<=tolerance) {tolerance=d;visitor.target=i;}
    }
    if(visitor.target<0)problem("没有命中顶点，请从白色节点开始拖动。");
    visitor.destination=Transform(map,source)(end);
    auto result=owned(geom->clone());
    visitor.visit(result.get());
    if(!result->IsValid())problem("移动会产生无效几何，已保留原顶点。请检查边界交叉、重叠或孔洞位置。");
    boundsOf(result);
    return result;
}
void addAttribute(VectorData& records,Field field,const QVariant& initial) {
    field.name=field.name.trimmed();
    if(field.name.isEmpty()||field.name.size()>128)problem("字段名称需要 1 至 128 个字符。");
    for(auto& f:std::as_const(records.fields))
        if(f.name.compare(field.name,Qt::CaseInsensitive)==0)problem("已有同名字段。");
    records.fields<<field;
    for(auto& f:records.features)f.values.append(initial);
}
void appendGeometry(Layer& layer,const Geometry& shape,const QString& mapCrs) {
    if(layer.raster||!present(shape))problem("请选择可以绘制的矢量图层。");
    auto g=Transform(mapCrs,layer.crs())(shape);
    auto type=wkbFlatten(layer.data.geometryType);
    if(type==wkbUnknown)type=wkbFlatten(inferredGeometry(layer.data));
    if(OGR_GT_HasZ(layer.data.geometryType) || OGR_GT_HasM(layer.data.geometryType))
        problem("该图层包含高程或测量维度，请新建二维图层绘制。");
    auto input=wkbFlatten(g->getGeometryType());
    if(type!=input) {
        if(!((type==wkbMultiPoint&&input==wkbPoint)||(type==wkbMultiLineString&&input==wkbLineString)||
            (type==wkbMultiPolygon&&input==wkbPolygon)))problem("绘制类型和目标图层不匹配。");
        g=owned(OGRGeometryFactory::forceTo(g->clone(),type));
    }
    if(!present(g)||!g->IsValid())problem("绘制的几何无效，请重新绘制。");
    boundsOf(g);
    Feature f;
    f.geom=g;f.values.resize(layer.data.fields.size());
    f.fid=-2;
    for(const auto& current:std::as_const(layer.data.features))
        if(current.fid<=f.fid && current.fid>std::numeric_limits<qint64>::min())f.fid=current.fid-1;
    layer.selected={int(layer.data.features.size())};
    layer.data.features.append(f);
    layer.embedded=true;layer.visible=true;
}
void removeSelected(Layer& layer) {
    if(layer.raster||layer.selected.isEmpty())problem("请选择需要删除的矢量要素。");
    QVector<Feature> keep;
    keep.reserve(layer.data.features.size()-layer.selected.size());
    for(int i=0;i<layer.data.features.size();++i)
        if(!layer.selected.contains(i))keep.append(layer.data.features.at(i));
    layer.data.features=std::move(keep);layer.selected.clear();layer.embedded=true;
}
}
