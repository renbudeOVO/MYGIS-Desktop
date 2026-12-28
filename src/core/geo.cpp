#include "core/geo.h"
#include "core/context.h"
#include <geodesic.h>
#include <cmath>
#include <numbers>
#include <algorithm>

namespace mygis {
namespace {
[[noreturn]] void geoError(const QString& msg) { problem(msg, true); }
}
Geometry owned(OGRGeometry* raw) {
    if (!raw) geoError("几何运算失败。请检查坐标系，或先运行几何修复。");
    Geometry object(raw, OGRGeometryFactory::destroyGeometry);
    // CRS 统一由 VectorData 管理，不能让结果引用局部的空间参考。
    object->assignSpatialReference(nullptr);
    return object;
}

bool present(const Geometry& g) { return g && !g->IsEmpty(); }

OGREnvelope boundsOf(const Geometry& g) {
    OGREnvelope e;
    g->getEnvelope(&e);
    if (!(std::isfinite(e.MinX) && std::isfinite(e.MinY) &&
          std::isfinite(e.MaxX) && std::isfinite(e.MaxY)))
        problem("坐标包含非有限数值，请检查数据的坐标系和范围。");
    return e;
}

QString uniqueField(const QVector<Field>& fields, const QString& base) {
    QString name = base;
    for (int i = 2; std::any_of(fields.begin(), fields.end(), [&](const Field& f) {
             return f.name.compare(name, Qt::CaseInsensitive) == 0;
         }); ++i)
        name = base + "_" + QString::number(i);
    return name;
}

OGRSpatialReference parseCrs(QString crs, bool epsgOnly) {
    crs = crs.trimmed();
    if (crs.isEmpty()) problem("坐标系未知。请先指定数据的真实坐标系。");
    if (crs.startsWith("EPSG:", Qt::CaseInsensitive)) crs.remove(0, 5);
    OGRSpatialReference sr;
    const int code = crs.toInt();
    if (code > 0) {
        if (sr.importFromEPSG(code) != OGRERR_NONE)
            geoError("无法识别 EPSG 代码，请检查代码和 proj.db。");
    } else if (epsgOnly || sr.importFromWkt(crs.toUtf8().constData()) != OGRERR_NONE) {
        problem("无法识别坐标系，请输入有效的 EPSG 代码，例如 4326。");
    }
    sr.SetAxisMappingStrategy(OAMS_TRADITIONAL_GIS_ORDER);
    if (!sr.IsProjected() && !sr.IsGeographic())
        problem("仅支持地理坐标系和投影坐标系。");
    return sr;
}

QString asWkt(const OGRSpatialReference& sr) {
    char* wkt = nullptr;
    if (sr.exportToWkt(&wkt) != OGRERR_NONE) geoError("无法写入坐标系信息。");
    QString result = QString::fromUtf8(wkt);
    CPLFree(wkt);
    return result;
}

VectorData project(const VectorData& in, const OGRSpatialReference& to) {
    Transform transform(parseCrs(in.crs), to);
    VectorData out = in;
    out.crs = asWkt(to);
    for (auto& f : out.features) { progress(); f.geom = transform(f.geom); }
    return out;
}


QString crsName(const QString& crs) {
    if (crs.isEmpty()) return "未知坐标系";
    auto sr = parseCrs(crs);
    return QString::fromUtf8(sr.GetName());
}
QString crsId(const QString& crs) {
    if (crs.isEmpty()) return "未定义";
    auto sr = parseCrs(crs);
    if (const auto* code = sr.GetAuthorityCode(nullptr))
        return QString::fromLatin1(sr.GetAuthorityName(nullptr)) + ":" + QString::fromLatin1(code);
    return QString::fromUtf8(sr.GetName());
}
bool sameCrs(const QString& a, const QString& b) {
    if (a == b) return true;
    if (a.isEmpty() || b.isEmpty()) return false;
    auto other = parseCrs(b);
    return parseCrs(a).IsSame(&other);
}

Transform::Transform(const OGRSpatialReference& from, const OGRSpatialReference& to) {
    if (!from.IsSame(&to)) {
        ct.reset(OGRCreateCoordinateTransformation(&from, &to));
        if (!ct) geoError("无法建立坐标转换，请检查所选坐标系。");
    }
}
Transform::Transform(const QString& from, const QString& to) {
    if (from != to) *this = Transform(parseCrs(from), parseCrs(to));
}
Geometry Transform::operator()(const Geometry& g) const {
    if (!ct || !present(g)) return g;
    auto output = owned(g->clone());
    if (output->transform(ct.get()) != OGRERR_NONE)
        geoError("坐标转换失败，请确认数据在目标坐标系的有效范围内。");
    output->assignSpatialReference(nullptr);
    boundsOf(output);
    return output;
}
QPointF Transform::operator()(const QPointF& p) const {
    if (!ct) return p;
    double x = p.x(), y = p.y();
    if (!ct->Transform(1, &x, &y) || !std::isfinite(x) || !std::isfinite(y))
        problem("此位置超出了坐标系的适用范围。");
    return {x,y};
}
QRectF Transform::operator()(const QRectF& r) const {
    if (!ct) return r;
    double minx, miny, maxx, maxy;
    if (!ct->TransformBounds(r.left(), r.top(), r.right(), r.bottom(),
                             &minx, &miny, &maxx, &maxy, 33) ||
        !std::isfinite(minx+miny+maxx+maxy) || minx > maxx || miny > maxy)
        problem("无法将此范围转换到目标坐标系。请检查源坐标系或是否跨越日界线。");
    return {minx, miny, maxx-minx, maxy-miny};
}

QRectF extentOf(const VectorData& data, const QSet<int>& selected) {
    OGREnvelope all;
    for (int i=0; i<data.features.size(); ++i) {
        if (!selected.isEmpty() && !selected.contains(i)) continue;
        const auto& g = data.features[i].geom;
        if (present(g)) all.Merge(boundsOf(g));
    }
    if (!all.IsInit()) return {};
    double padding = 0.5;
    if (!data.crs.isEmpty() && parseCrs(data.crs).IsGeographic()) padding = 0.0001;
    double dx = all.MaxX-all.MinX, dy = all.MaxY-all.MinY;
    if (dx == 0) { all.MinX -= padding; dx = 2*padding; }
    if (dy == 0) { all.MinY -= padding; dy = 2*padding; }
    return {all.MinX,all.MinY,dx,dy};
}
QRectF layerExtent(const Layer& layer, const QString& mapCrs) {
    const auto r = layer.raster ? layer.image.bounds : extentOf(layer.data);
    return r.isEmpty() ? r : Transform(layer.crs(), mapCrs)(r);
}

VectorData subset(const VectorData& data, const QSet<int>& selected) {
    if (selected.isEmpty()) return data;
    VectorData out;
    out.crs = data.crs; out.fields = data.fields; out.geometryType = data.geometryType;
    out.features.reserve(selected.size());
    for (int i=0;i<data.features.size();++i)
        if (selected.contains(i)) out.features.append(data.features.at(i));
    return out;
}

std::optional<double> northAngle(const QString& crs,QPointF center) {
    if(crs.isEmpty())return std::nullopt;
    try {
        auto ll=Transform(crs,"4326")(center);
        if(!std::isfinite(ll.x())||!std::isfinite(ll.y())||std::abs(ll.y())>=89.9999999)return std::nullopt;
        const double delta=std::min(.00001,(90-std::abs(ll.y()))/3);
        Transform toMap("4326",crs);
        auto a=toMap(ll-QPointF(0,delta));
        auto b=toMap(ll+QPointF(0,delta));
        auto v=b-a;
        if(!std::isfinite(v.x())||!std::isfinite(v.y())||v.isNull())return std::nullopt;
        return std::atan2(v.x(),v.y())*180/std::numbers::pi;
    }catch(const Cancelled&){throw;}
    catch(const std::exception&){return std::nullopt;}
}

double metersPerUnit(const QString& crs, QPointF origin) {
    if (crs.isEmpty()) return 0;
    Transform world(crs,"4326");
    auto sr = parseCrs(crs);
    const double step = sr.IsGeographic() ? 0.0001 : 1;
    const auto a = world(origin), b = world(origin + QPointF(step,0));
    geod_geodesic ellipsoid{};
    geod_init(&ellipsoid,6378137,1.0/298.257223563);
    double len = 0;
    geod_inverse(&ellipsoid, a.y(),a.x(),b.y(),b.x(),&len,nullptr,nullptr);
    return std::isfinite(len) ? len/step : 0;
}
} // namespace mygis
