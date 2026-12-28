#include "analysis/vector.h"
#include "analysis/selection.h"
#include "core/geo.h"
#include "core/spatial_index.h"
#include "core/vector_io.h"
#include "core/context.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QSet>
#include <QTemporaryDir>

#include <ogrsf_frmts.h>
#include <geodesic.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>

namespace mygis {
namespace {

[[noreturn]] void fail(const QString& reason) {
    throw std::runtime_error(reason.toUtf8().constData());
}

[[noreturn]] void gdalError(const QString& reason) {
    const QString detail = QString::fromUtf8(CPLGetLastErrorMsg());
    fail(detail.isEmpty() ? reason : reason + "\n" + detail);
}

void checkData(const VectorData& data) {
    bool hasGeometry = false;
    for (const auto& f : data.features) {
        if (f.values.size() != data.fields.size())
            fail("属性个数与字段定义不一致，请重新打开图层。");
        if (present(f.geom)) {
            boundsOf(f.geom);
            hasGeometry = true;
        }
    }
    if (!hasGeometry) fail("没有可用的几何，请检查输入图层或当前选择。");
}

void extra(VectorData& data, const QString& name, OGRFieldType type) {
    data.fields.push_back({uniqueField(data.fields, name), type});
}

// 距离类运算保留输入的投影和平面单位。经纬度和 Web Mercator 改用局部投影，
// 避免以角度作缓冲以及高纬度的 Web Mercator 比例误差。
} // namespace

OGRSpatialReference metricCrs(const VectorData& a, const VectorData* b) {
    auto source = parseCrs(a.crs);
    const auto* auth = source.GetAuthorityCode(nullptr);
    if (source.IsProjected() && (!auth || QString::fromLatin1(auth) != "3857")) {
        if (!(source.GetLinearUnits() > 0)) fail("该投影缺少有效的线性单位。");
        return source;
    }
    const auto wgs84 = parseCrs("4326");
    OGREnvelope span;
    auto merge = [&](const VectorData& layer) {
        Transform toWgs(parseCrs(layer.crs), wgs84);
        for (const auto& f : layer.features)
            if (present(f.geom)) span.Merge(boundsOf(toWgs(f.geom)));
    };
    merge(a);
    if (b) merge(*b);
    if (span.MaxX - span.MinX > 12 || span.MaxY - span.MinY > 20 ||
        span.MinX < -180 || span.MaxX > 180 || span.MinY < -90 || span.MaxY > 90)
        fail("数据范围过大，无法自动选择局部投影。请缩小范围，或先重投影到合适的平面坐标系。");
    const double lon = (span.MinX + span.MaxX) / 2;
    const double lat = (span.MinY + span.MaxY) / 2;
    const int zone = std::clamp(static_cast<int>((lon + 180) / 6) + 1, 1, 60);
    if (lat >= 84) return parseCrs("32661");
    if (lat < -80) return parseCrs("32761");
    return parseCrs(QString::number((lat < 0 ? 32700 : 32600) + zone));
}

namespace {
struct Measures {
    double length = 0, area = 0;
    void addPath(const geod_geodesic& earth, const OGRLineString& line, int ringSign) {
        geod_polygon path;
        geod_polygon_init(&path, ringSign == 0);
        for (int i = 0; i < line.getNumPoints(); ++i)
            geod_polygon_addpoint(&earth, &path, line.getY(i), line.getX(i));
        double surface = 0, distance = 0;
        geod_polygon_compute(&earth, &path, 0, 1, &surface, &distance);
        length += distance;
        area += ringSign * std::abs(surface);
    }

    void add(const geod_geodesic& earth, const OGRGeometry& g) {
        if (g.IsEmpty()) return;
        const auto type = wkbFlatten(g.getGeometryType());
        if (type == wkbPoint) return;
        if (type == wkbLineString) addPath(earth, *g.toLineString(), 0);
        else if (type == wkbPolygon || type == wkbTriangle) {
            const auto* poly = g.toPolygon();
            addPath(earth, *poly->getExteriorRing(), 1);
            for (int i = 0; i < poly->getNumInteriorRings(); ++i)
                addPath(earth, *poly->getInteriorRing(i), -1);
        } else if (OGR_GT_IsSubClassOf(type, wkbGeometryCollection)) {
            for (const auto* part : *g.toGeometryCollection()) add(earth, *part);
        } else {
            fail("该几何类型暂不支持椭球测量。");
        }
    }
};

VectorData measures(const VectorData& data) {
    const Transform toWorld(parseCrs(data.crs), parseCrs("4326"));
    geod_geodesic earth;
    geod_init(&earth, 6378137.0, 1.0 / 298.257223563);
    VectorData out = data;
    extra(out, "length_m", OFTReal);
    extra(out, "area_m2", OFTReal);
    int index = 0;
    for (auto& f : out.features) {
        if (index++ % 64 == 0) progress(double(index-1)/out.features.size(),"计算椭球面积和距离");
        if (!present(f.geom)) {
            f.values << QVariant() << QVariant();
            continue;
        }
        const auto g = toWorld(f.geom);
        if (g->getDimension() == 2 && !g->IsValid())
            fail(QString("要素 %1 的面无效。请先运行几何修复。").arg(f.fid));
        Measures m;
        if (g->hasCurveGeometry()) m.add(earth, *owned(g->getLinearGeometry()));
        else m.add(earth, *g);
        if (!std::isfinite(m.length) || !std::isfinite(m.area) || m.area < 0)
            fail("测量失败，请检查坐标系或修复无效面。");
        f.values << m.length << m.area;
    }
    return out;
}

void requireValid(const VectorData& data) {
    for (const auto& f:data.features) {
        progress();
        if (present(f.geom) && f.geom->getDimension()==2 && !f.geom->IsValid())
            fail(QString("要素 %1 存在自交或其他无效几何。请先运行「修复几何」再重试。").arg(f.fid));
    }
}

void emitFeature(VectorData& out, Geometry g, QVector<QVariant> v, qint64 fid=-1) {
    if (present(g)) out.features.append(Feature{std::move(g),std::move(v),fid});
}

Geometry aggregate(const QVector<Geometry>& parts,bool hull=false) {
    OGRGeometryCollection all;
    for (const auto& g:parts) if (present(g)) {
        progress();
        if (all.addGeometry(g.get())!=OGRERR_NONE) gdalError("无法聚合几何。");
    }
    if (all.IsEmpty()) fail("没有可聚合的有效要素。");
    return owned(hull?all.ConvexHull():all.UnaryUnion());
}

void explode(VectorData& out,const Geometry& g,const QVector<QVariant>& v) {
    if (!present(g)) return;
    if (OGR_GT_IsSubClassOf(wkbFlatten(g->getGeometryType()),wkbGeometryCollection)) {
        for (const auto* part:*g->toGeometryCollection()) explode(out,owned(part->clone()),v);
    } else emitFeature(out,g,v);
}

Geometry envelope(const Geometry& geom) {
    auto e=boundsOf(geom);
    if (e.MinX==e.MaxX && e.MinY==e.MaxY) return owned(new OGRPoint(e.MinX,e.MinY));
    if (e.MinX==e.MaxX || e.MinY==e.MaxY) {
        auto line=std::make_unique<OGRLineString>();
        line->addPoint(e.MinX,e.MinY);line->addPoint(e.MaxX,e.MaxY);
        return owned(line.release());
    }
    OGRLinearRing ring;
    ring.addPoint(e.MinX,e.MinY);ring.addPoint(e.MaxX,e.MinY);
    ring.addPoint(e.MaxX,e.MaxY);ring.addPoint(e.MinX,e.MaxY);ring.closeRings();
    auto polygon=std::make_unique<OGRPolygon>();
    polygon->addRing(&ring);
    return owned(polygon.release());
}

VectorData grouped(const QString& op,const VectorData& a,const VectorData* b,const QString& field) {
    VectorData out;
    out.crs=a.crs;
    int col=-1;
    if (op=="dissolve" && !field.isEmpty()) {
        for (int i=0;i<a.fields.size();++i) if (a.fields[i].name==field) col=i;
        if (col<0) fail("没有找到用于分组的字段。");
        out.fields.append(a.fields.at(col));
    }
    extra(out,"n_features",OFTInteger64);
    struct Group {QVector<Geometry> parts; QVariant value;};
    QMap<QString,Group> groups;
    auto add=[&](const VectorData& layer) {
        for (const auto& f:layer.features) {
            if (!present(f.geom)) continue;
            QVariant value=(col<0) ? QVariant() : f.values.at(col);
            auto key = value.isNull()? QString("N"):QString("V")+value.toString();
            auto& group=groups[key];
            group.parts.append(f.geom);
            group.value=value;
        }
    };
    add(a);
    if(op=="union") {
        if (!b) fail("合并覆盖范围需要两层数据。");
        requireValid(*b);
        add(project(*b,parseCrs(a.crs)));
    }
    int i=0;
    for (const auto& g:groups) {
        progress(double(i++)/groups.size(),op=="hull"?"计算凸包":"融合几何");
        QVector<QVariant> values;
        if (col>=0) values << g.value;
        values << qint64(g.parts.size());
        emitFeature(out,aggregate(g.parts,op=="hull"),values);
    }
    return out;
}

VectorData single(const QString& op,const VectorData& a,double param) {
    const bool metric=op=="buffer" || op=="simplify";
    if (metric && (!std::isfinite(param) || param==0 || (param<0 && op=="simplify")))
        fail("请输入有效的米数。简化容差应大于 0，缓冲距离不能为 0。");
    VectorData source=a;
    double distance=param;
    if (metric) {
        const auto sr=metricCrs(a,nullptr);
        distance=param/sr.GetLinearUnits();
        source=project(a,sr);
    }
    VectorData out;
    out.crs=source.crs;
    out.fields=a.fields;
    int i=0;
    for (const auto& f:source.features) {
        if (i++%32==0) progress(double(i-1)/source.features.size(),"处理几何");
        const auto& g=f.geom;
        if (!present(g)) continue;
        Geometry result;
        if (op=="buffer") {
            if (param<0 && g->getDimension()!=2) fail("负距离只适用于面要素向内收缩。");
            result=owned(g->Buffer(distance,32));
        } else if (op=="simplify") result=owned(g->SimplifyPreserveTopology(distance));
        else if (op=="centroid") {
            auto p=std::make_unique<OGRPoint>();
            if (g->Centroid(p.get())!=OGRERR_NONE) gdalError("计算质心失败。");
            result=owned(p.release());
        } else if (op=="surface") {
            result=owned(OGRGeometry::FromHandle(OGR_G_PointOnSurface(OGRGeometry::ToHandle(g.get()))));
        } else if (op=="repair") {
            result=g->IsValid()?g:owned(g->MakeValid());
            if (!result->IsValid()) fail(QString("无法自动修复要素 %1。").arg(f.fid));
        } else if (op=="envelope") result=envelope(g);
        else if (op=="boundary") result=owned(g->Boundary());
        else if (op=="explode") {explode(out,g,f.values);continue;}
        else if (op=="convex") result=owned(g->ConvexHull());
        else fail("未识别的矢量工具。");
        emitFeature(out,result,f.values,f.fid);
    }
    return metric?project(out,parseCrs(a.crs)):out;
}

VectorData binary(const QString& op,const VectorData& a,const VectorData& b,double param,QSet<int>* hits=nullptr,const QSet<int>* scope=nullptr) {
    const bool nearest=op=="nearest" || op=="farther" || op=="nearby";
    const bool join=op=="intersection" || op=="join";
    if ((op=="farther" || op=="nearby") && (!(param>=0) || !std::isfinite(param)))
        fail("距离阈值应为非负米数。");
    const auto sr=nearest?metricCrs(a,&b):parseCrs(a.crs);
    auto first=nearest?project(a,sr):a;
    auto other=project(b,sr);
    VectorData out;
    out.crs=a.crs; out.fields=a.fields;
    if (nearest) {
        extra(out,"near_fid",OFTInteger64);
        extra(out,"near_m",OFTReal);
    }
    if (join) for (const auto& f:other.fields) {
        auto col=f;col.name=uniqueField(out.fields,"b_"+f.name);
        out.fields.append(col);
    }
    if (op=="count") extra(out,"n_hits",OFTInteger64);
    SpatialIndex index(other);
    for (int i=0;i<first.features.size();++i) {
        if (i%16==0) progress(double(i)/first.features.size(), nearest?"计算最近距离":"空间索引匹配");
        if(scope&&!scope->contains(i))continue;
        const auto& f=first.features.at(i);
        if (!present(f.geom)) continue;
        if (nearest) {
            auto [row,d]=index.nearest(f.geom,other);
            if (row<0) fail("第二个图层没有可供计算的几何。");
            double meters=d*sr.GetLinearUnits();
            if ((op=="farther" && meters<=param) || (op=="nearby" && meters>param)) continue;
            if(hits){hits->insert(i);continue;}
            auto item=a.features.at(i);
            item.values << other.features[row].fid << meters;
            out.features.append(std::move(item));
            continue;
        }
        auto candidates=index.query(boundsOf(f.geom));
        QVector<Geometry> masks;
        int matches=0;
        for (int j:candidates) {
            progress();
            const auto& hit=other.features[j];
            CPLErrorReset();
            const auto* geometry=hit.geom.get();
            bool match=op=="within"?f.geom->Within(geometry):
                       op=="contains"?f.geom->Contains(geometry):
                       op=="touches"?f.geom->Touches(geometry):
                       op=="crosses"?f.geom->Crosses(geometry):
                       op=="overlaps"?f.geom->Overlaps(geometry):
                       f.geom->Intersects(geometry);
            if (CPLGetLastErrorType()>=CE_Failure) gdalError("空间关系判断失败。");
            if (!match) continue;
            ++matches;
            if (hits || op=="select" || op=="within" || op=="disjoint") break;
            if (join) {
                auto g=op=="intersection"?owned(f.geom->Intersection(hit.geom.get())):f.geom;
                emitFeature(out,g,f.values+hit.values);
            } else if (op=="clip" || op=="difference") masks.append(hit.geom);
        }
        if (hits) {
            if((matches>0)!=(op=="disjoint"))hits->insert(i);
            continue;
        }
        if (op=="count") {
            auto item=f;item.values << qint64(matches);out.features.append(item);
        } else if (op=="select" || op=="within" || op=="disjoint") {
            if ((matches>0)!=(op=="disjoint")) out.features.append(f);
        } else if (op=="clip" || op=="difference") {
            if (masks.isEmpty()) {
                if (op=="difference") out.features.append(f);
                continue;
            }
            auto mask=masks.size()==1 ? masks.first() : aggregate(masks);
            auto g=owned(op=="clip"?f.geom->Intersection(mask.get()):f.geom->Difference(mask.get()));
            emitFeature(out,g,f.values,f.fid);
        }
    }
    return out;
}
} // namespace

QSet<int> filterByLocation(const VectorData& layer,const VectorData& reference,const QString& relation,
                           double distance,const RowScope& scope){
    static const QSet<QString> relations{"select","within","contains","touches","crosses","overlaps","disjoint","nearby","farther"};
    if(!relations.contains(relation))fail("不支持此空间关系。");
    progress(0,"检查空间选择图层");
    checkData(layer);checkData(reference);
    if(layer.crs.isEmpty()||reference.crs.isEmpty())fail("空间选择需要明确的图层坐标系。");
    requireValid(layer);requireValid(reference);
    QSet<int> hits;
    binary(relation,layer,reference,distance,&hits,scope?&*scope:nullptr);
    return hits;
}

VectorData analyzeVector(const QString& op,const VectorData& a,const VectorData* b,double param,const QString& text) {
    progress(0,"检查输入图层");
    checkData(a);
    if (op=="geometry") return measures(a);
    if (op=="reproject") return project(a,parseCrs(text,true));
    static const QSet<QString> pairs={"intersection","join","clip","difference","select","within",
        "count","disjoint","nearest","farther","nearby","union"};
    if (pairs.contains(op)) {
        if (!b) fail("请选择另一个矢量图层。");
        checkData(*b);
        requireValid(*b);
        if (a.crs.isEmpty() || b->crs.isEmpty()) fail("空间匹配前，请先为两个图层指定真实坐标系。");
    }
    if (op!="repair" && op!="envelope" && op!="explode" && op!="hull") requireValid(a);
    VectorData out;
    if (op=="dissolve" || op=="hull" || op=="union") out=grouped(op,a,b,text);
    else if (pairs.contains(op)) out=binary(op,a,*b,param);
    else out=single(op,a,param);
    progress(0.99,"整理输出要素");
    if (out.features.isEmpty()) fail("分析已完成，没有符合条件的结果。请检查范围、图层选择或距离。");
    out.geometryType=inferredGeometry(out);
    for (int i=0;i<out.features.size();++i) if (out.features[i].fid<0) out.features[i].fid=i;
    return out;
}
} // namespace mygis
