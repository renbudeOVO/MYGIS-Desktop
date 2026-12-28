#include "core/edit.h"
#include "core/context.h"
#include "core/vector_io.h"
#include <cmath>
#include <functional>
#include <algorithm>

namespace mygis {
namespace {
// Every search returns a location in one part of the cloned geometry. Do not
// join the end of a ring to its hole or to the next part of a multipart line.
template <class PointFn,class LineFn>
void parts(OGRGeometry* g,const PointFn& point,const LineFn& line) {
    if(!g||g->IsEmpty())return;
    switch(wkbFlatten(g->getGeometryType())){
    case wkbPoint:point(g->toPoint());return;
    case wkbLineString:{
        auto* ls=g->toLineString();
        line(ls,ls->getNumPoints()>2&&ls->get_IsClosed());return;
    }
    case wkbPolygon:{
        auto* polygon=g->toPolygon();
        if(auto* ring=polygon->getExteriorRing())line(ring,true);
        for(int i=0;i<polygon->getNumInteriorRings();++i)line(polygon->getInteriorRing(i),true);
        return;
    }
    case wkbMultiPoint:case wkbMultiLineString:case wkbMultiPolygon:case wkbGeometryCollection:{
        auto* c=g->toGeometryCollection();
        for(int i=0;i<c->getNumGeometries();++i)parts(c->getGeometryRef(i),point,line);
        return;
    }
    default:problem("当前几何类型暂不支持编辑顶点，请先转换为普通点、线或面。");
    }
}
QPointF pos(OGRLineString* line,int index){return {line->getX(index),line->getY(index)};}

struct Hit {
    OGRPoint* dot=nullptr;
    OGRLineString* line=nullptr;
    bool closed=false;
    int index=-1; // segment start for edge queries
    double fraction=0;
    QPointF location;
};
Hit locate(OGRGeometry* g,QPointF query,double tolerance,bool edge,const Transform* display=nullptr){
    if(tolerance<0||!std::isfinite(tolerance))problem("捕捉距离无效。");
    auto translate=[&](QPointF p){return display?(*display)(p):p;};
    Hit hit;
    double limit=tolerance*tolerance;
    auto test=[&](Hit candidate) {
        auto d=candidate.location-query;
        double value=QPointF::dotProduct(d,d);
        if(value<=limit && (value<limit||hit.index<0)){limit=value;hit=candidate;}
    };
    parts(g,[&](OGRPoint* p) {
        if(!edge)test(Hit{p,nullptr,false,0,0,translate({p->getX(),p->getY()})});
    },[&](OGRLineString* line,bool closed){
        int n=line->getNumPoints();
        if(!n)return;
        auto a=translate(pos(line,0));
        if(!edge)test(Hit{nullptr,line,closed,0,0,a});
        for(int i=1;i<n;++i){
            auto b=translate(pos(line,i));
            if(edge){
                auto v=b-a;
                double denom=QPointF::dotProduct(v,v);
                if(denom>0){
                    double t=std::clamp(QPointF::dotProduct(query-a,v)/denom,0.,1.);
                    test(Hit{nullptr,line,closed,i-1,t,a+t*v});
                }
            }else if(!closed||i<n-1)test(Hit{nullptr,line,closed,i,0,b});
            a=b;
        }
    });
    return hit;
}
enum class Edit {Move,Insert,Remove};
Geometry edited(const Geometry& g,const QString& source,const QString& map,QPointF where,
                double radius,Edit action,const std::function<void(Hit)>& change){
    if(!present(g))problem("该记录没有可编辑的几何。");
    auto result=owned(g->clone());
    Transform display(source,map);
    const bool edge=action==Edit::Insert;
    auto hit=locate(result.get(),where,radius,edge,&display);
    if(hit.index<0)problem(edge?"未找到边线。请双击线或面上的一段边。":"没有命中顶点，请在白色节点上操作。");
    change(hit);
    if(!present(result)||!result->IsValid())
        problem("此操作会产生无效几何，已保留原状。请检查边界交叉、重叠或孔洞位置。");
    boundsOf(result);
    return result;
}
void checked(bool ok){if(!ok)problem("无法更新顶点，原要素保持不变。");}
void move(OGRLineString* line,int i,QPointF p){
    OGRPoint pt;line->getPoint(i,&pt);
    pt.setX(p.x());pt.setY(p.y());checked(line->setPoint(i,&pt));
}
void validateNeighbors(OGRLineString* line,int i,bool closed){
    int last=line->getNumPoints()-1;
    auto p=pos(line,i);
    if((i&&p==pos(line,i-1))||(i<last&&p==pos(line,i+1))||(!i&&closed&&p==pos(line,last-1)))
        problem("相邻顶点将重合。可右击删除多余顶点。");
}
}
QVector<QPointF> vertices(const Geometry& geom) {
    QVector<QPointF> points;
    parts(geom.get(),[&](OGRPoint* p){points<<QPointF(p->getX(),p->getY());},
       [&](OGRLineString* line,bool closed){
           for(int i=0;i<line->getNumPoints()-(closed?1:0);++i)points<<pos(line,i);
       });
    return points;
}
std::optional<QPointF> nearestLocation(const Geometry& geom,QPointF q,double tolerance,bool edge){
    auto found=locate(geom.get(),q,tolerance,edge);
    if(found.index<0)return std::nullopt;
    return found.location;
}
Geometry shiftedVertex(const Geometry& geom,const QString& source,const QString& map,
                       QPointF start,QPointF end,double tolerance) {
    return edited(geom,source,map,start,tolerance,Edit::Move,[&](Hit hit){
        auto destination=Transform(map,source)(end);
        if(!std::isfinite(destination.x())||!std::isfinite(destination.y()))problem("目标坐标无效。");
        if(!source.isEmpty()&&parseCrs(source).IsGeographic()&&std::abs(destination.y())>90)
            problem("纬度超出了有效范围。");
        if(hit.dot){hit.dot->setX(destination.x());hit.dot->setY(destination.y());return;}
        move(hit.line,hit.index,destination);
        if(hit.closed&&hit.index==0)move(hit.line,hit.line->getNumPoints()-1,destination);
        validateNeighbors(hit.line,hit.index,hit.closed);
    });
}
Geometry insertedVertex(const Geometry& geom,const QString& source,const QString& map,
                        QPointF position,double tolerance){
    return edited(geom,source,map,position,tolerance,Edit::Insert,[&](Hit hit){
        auto* line=hit.line;int i=hit.index;double t=hit.fraction;
        if(t<=1e-9||t>=1.-1e-9)problem("这里已有顶点。请在两个顶点之间双击。");
        // Preserve the segment in its native CRS and interpolate every
        // ordinate, including a measured line's station and elevation.
        OGRPoint newPoint;line->getPoint(i,&newPoint);
        auto p=pos(line,i)+(pos(line,i+1)-pos(line,i))*t;
        newPoint.setX(p.x());newPoint.setY(p.y());
        if(line->Is3D())newPoint.setZ(std::lerp(line->getZ(i),line->getZ(i+1),t));
        if(line->IsMeasured())newPoint.setM(std::lerp(line->getM(i),line->getM(i+1),t));
        int n=line->getNumPoints();checked(line->setNumPoints(n+1));
        for(int j=n;j>i+1;--j){
            OGRPoint pt;line->getPoint(j-1,&pt);checked(line->setPoint(j,&pt));
        }
        checked(line->setPoint(i+1,&newPoint));
        validateNeighbors(line,i+1,hit.closed);
    });
}
Geometry removedVertex(const Geometry& geom,const QString& source,const QString& map,
                       QPointF position,double tolerance){
    return edited(geom,source,map,position,tolerance,Edit::Remove,[&](Hit hit){
        if(!hit.line)problem("点要素请用「删除选中要素」处理。");
        auto* line=hit.line;
        if(hit.closed&&line->getNumPoints()<=4)problem("闭合边界至少需要三个不同的顶点。");
        if(line->getNumPoints()<=2)problem("线至少需要两个不同的顶点。");
        int index=hit.index;
        checked(line->removePoint(index));
        if(hit.closed&&!index) {
            OGRPoint first;line->getPoint(0,&first);
            checked(line->setPoint(line->getNumPoints()-1,&first));
        }
        validateNeighbors(line,std::max(0,index-1),hit.closed);
    });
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
