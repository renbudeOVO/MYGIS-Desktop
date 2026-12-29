#include "core/maps.h"
#include "core/project.h"
#include "core/geo.h"
#include "core/context.h"
#include "core/sources.h"
#include "core/validation.h"
#include "core/vector_io.h"
#include "analysis/raster.h"

#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QLockFile>
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QLocale>
#include <cpl_string.h>
#include <algorithm>
#include <cmath>

namespace mygis {
namespace {
QString unpack(const QByteArray& input) {
    if(input.isValidUtf8()) return QString::fromUtf8(input);
    char* utf8=CPLRecode(input.constData(),"GB18030","UTF-8");
    if (!utf8) problem("无法读取 TXT 工程编码。");
    QString result=QString::fromUtf8(utf8);CPLFree(utf8);return result;
}
QString canonicalCrs(const QString& source) {
    return source.isEmpty()?QString{}:asWkt(parseCrs(source));
}
QString checkedPath(const QString& source,const QDir& base,const PathMap& replacements) {
    if (source.isEmpty()) problem("工程图层没有数据路径。");
    requireLocalFileName(source);
    auto absolute=QDir::cleanPath(base.absoluteFilePath(QDir::fromNativeSeparators(source)));
    auto path=replacements.value(absolute,absolute);
    requireLocalFileName(path);
    if (!QFileInfo(path).exists()) throw MissingSource(absolute);
    return path;
}
QJsonObject embedded(const VectorData& data) {
    QJsonArray fields,features;
    for(const auto& f:data.fields){
        validateField(f);
        fields.append(QJsonArray{f.name,int(f.type),f.width,f.precision,int(f.subtype)});
    }
    for (const auto& f:data.features) {
        progress();
        QString wkb;
        if (f.geom) {
            QByteArray raw(qsizetype(f.geom->WkbSize()),Qt::Uninitialized);
            if (f.geom->exportToWkb(wkbNDR,reinterpret_cast<unsigned char*>(raw.data()),wkbVariantIso)!=OGRERR_NONE)
                problem("工程无法保存此几何。");
            wkb=QString::fromLatin1(raw.toBase64());
        }
        if(f.values.size()!=data.fields.size()) problem("工程属性结构不完整。");
        QJsonArray attributes;
        for(int i=0;i<f.values.size();++i) {
            const auto& v=f.values.at(i);
            const auto type=data.fields.at(i).type;
            if (!v.isValid() || v.isNull()) attributes.append(QJsonValue::Null);
            else if(type==OFTInteger64) attributes.append(QString::number(v.toLongLong()));
            else if(type==OFTBinary) attributes.append(QString::fromLatin1(v.toByteArray().toBase64()));
            else if(type==OFTReal && !std::isfinite(v.toDouble())) attributes.append(v.toString());
            else attributes.append(QJsonValue::fromVariant(v));
        }
        features.append(QJsonArray{QString::number(f.fid),wkb,attributes});
    }
    return {{"fields",fields},{"features",features},{"geometryType",int(data.geometryType)},
            {"warnings",QJsonArray::fromStringList(data.warnings)}};
}
VectorData restored(const QJsonObject& saved) {
    if (!saved.value("features").isArray() || !saved.value("fields").isArray())
        problem("内嵌图层不完整。");
    VectorData data;
    const int typeCode=saved["geometryType"].toInt(-1);
    if(typeCode==-1)problem("图层几何类别无效。");
    data.geometryType=OGRwkbGeometryType(typeCode);
    const auto kind=wkbFlatten(data.geometryType);
    if(int(kind)<0||(kind>wkbTriangle&&kind!=wkbNone&&kind!=wkbLinearRing))problem("图层几何类别无法识别。");
    LayerBudget budget;
    data.warnings=saved["warnings"].toVariant().toStringList();
    for(auto v:saved["fields"].toArray()) {
        auto a=v.toArray();
        if(a.size()!=5||!a[0].isString()||!supportedFieldType(a[1].toInt(-1))||
           a[2].toInt(-1)<0||a[3].toInt(-1)<0||a[4].toInt(-1)<0||a[4].toInt()>OFSTMaxSubType)
            problem("工程内嵌字段格式无效。");
        data.fields.append(Field{a[0].toString(),OGRFieldType(a[1].toInt()),a[2].toInt(),a[3].toInt(),
                                OGRFieldSubType(a[4].toInt())});
        validateField(data.fields.last());
    }
    for(auto v:saved["features"].toArray()) {
        progress();
        auto a=v.toArray();
        if (a.size()!=3 || !a[0].isString()||!a[1].isString()||!a[2].isArray()||a[2].toArray().size()!=data.fields.size()) problem("内嵌要素与字段定义不一致。");
        Feature f;
        bool ok=false;
        f.fid=a[0].toString().toLongLong(&ok);
        if(!ok)problem("内嵌要素编号无效。");
        auto encoded=a[1].toString().toLatin1();
        if (!encoded.isEmpty()) {
            const auto bytes=QByteArray::fromBase64(encoded,QByteArray::AbortOnBase64DecodingErrors);
            OGRGeometry* g=nullptr;
            size_t consumed=0;
            if(bytes.size()<5||OGRGeometryFactory::createFromWkb(bytes.constData(),nullptr,&g,
               size_t(bytes.size()),wkbVariantIso,consumed)!=OGRERR_NONE||consumed!=size_t(bytes.size())){
                if(g)OGRGeometryFactory::destroyGeometry(g);
                problem("内嵌几何数据损坏，请从上一份工程恢复。");
            }
            f.geom=owned(g);
            validateCoordinates(f.geom);
            if (present(f.geom)) boundsOf(f.geom);
        }
        for(auto cell:a[2].toArray()) {
            const auto type=data.fields.at(f.values.size()).type;
            QVariant value;
            if(!cell.isNull()) {
                ok=true;
                if(type==OFTInteger64)value=cell.toString().toLongLong(&ok);
                else if(type==OFTInteger){
                    auto n=cell.toInteger(std::numeric_limits<qint64>::min());
                    ok=n>=INT_MIN&&n<=INT_MAX;
                    if(ok)value=int(n);
                }else if(type==OFTReal){
                    value=cell.toVariant().toDouble(&ok);
                    if(!cell.isDouble()&&!cell.isString())ok=false;
                }else if(type==OFTBinary){
                    auto decoded=QByteArray::fromBase64Encoding(cell.toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
                    ok=cell.isString()&&bool(decoded);
                    if(ok)value=decoded.decoded;
                }else{
                    ok=cell.isString();value=cell.toString();
                }
                if(!ok)problem("属性类型与字段不一致。请使用未损坏的工程副本。");
            }
            f.values.append(value);
        }
        budget.add(f);
        data.features.append(std::move(f));
    }
    return data;
}
Project readLegacy(const QByteArray& bytes,const QDir& base,const PathMap& replacements) {
    QRegularExpression record(R"(^(.+?),\s*(-?\d+)(?:,\s*(\d+),\s*(\d+),\s*(\d+))?$)");
    QVector<QPair<int,Layer>> rows;
    for(auto line:unpack(bytes).split('\n',Qt::SkipEmptyParts)) {
        line=line.trimmed();
        if(line.isEmpty()) continue;
        if(line.size()>32880)problem("旧版工程的一行过长，请检查数据路径。");
        auto match=record.match(line);
        if(!match.hasMatch()) problem("无法识别为 MYGIS 1.0 工程。每行应为路径、顺序和可选的 RGB 颜色。");
        auto path=checkedPath(match.captured(1),base,replacements);
        auto layer=openLayer(path,!isVectorFile(path));
        if(!match.captured(3).isEmpty()) layer.symbol.color=QColor(match.captured(3).toInt(),match.captured(4).toInt(),match.captured(5).toInt());
        rows.append({match.captured(2).toInt(),layer});
    }
    if (rows.isEmpty()) problem("旧工程没有图层。");
    std::stable_sort(rows.begin(),rows.end(),[](const auto& a,const auto& b) {return a.first>b.first;});
    Project p;
    p.crs=rows.first().second.crs();
    for(auto& entry:rows) {
        checkCompatible(p,entry.second);
        p.layers.append(entry.second);
    }
    p.active=p.layers.first().id;
    return p;
}
}

QStringList rasterExtensions() {
    return {"tif","tiff","img","dat","hdr","bil","bsq","bip","dem","asc","vrt","png","jpg","jpeg",
            "jp2","nc","hdf","h5","hdf5","grd","bt","webp"};
}
QStringList vectorExtensions() {
    return {"shp","gpkg","geojson","json","csv","tsv","xlsx","ods","wkt","gml","kml","kmz","fgb",
            "gpx","dxf","tab","mif","gdb","sqlite","geojsonl","geojsons"};
}
bool isVectorFile(const QString& path) {
    return vectorExtensions().contains(QFileInfo(path).suffix().toLower()) || path.endsWith(".txt",Qt::CaseInsensitive);
}

Layer openLayer(const QString& path,bool raster,const QString& sublayer,const QString& encoding,const QString& assignCrs) {
    requireLocalFileName(path);
    Layer layer;
    layer.name=QFileInfo(path).completeBaseName();
    layer.source=QFileInfo(path).absoluteFilePath();
    layer.raster=raster;
    layer.sublayer=sublayer;
    if (raster) {
        QString actual=resolveRasterPath(layer.source);
        if (!sublayer.isEmpty()) {
            const auto names=subdatasets(actual);
            bool ok=false;
            int idx=sublayer.toInt(&ok);
            if(!ok || idx<0 || idx>=names.size()) problem("未找到指定子数据集。");
            actual=names.at(idx);
            layer.name+=" · "+actual.section(':',-1);
        }
        layer.image=readRaster(actual);
        if (!assignCrs.isEmpty()) layer.image.crs=canonicalCrs(assignCrs);
        if (layer.image.bands<3) layer.rasterStyle.green=layer.rasterStyle.blue=1;
    } else {
        layer.encoding=encoding.isEmpty()?detectEncoding(path):encoding;
        layer.data=readVector(layer.source,{sublayer,layer.encoding,assignCrs,{},{}});
        if (!sublayer.isEmpty()) layer.name=sublayer;
    }
    layer.sourceState=describeSource(layer);
    return layer;
}

void checkCompatible(const MapState& p,const Layer& l) {
    if (p.layers.isEmpty() && p.crs.isEmpty()) return;
    if (p.crs.isEmpty()!=l.crs().isEmpty())
        problem("当前地图与新图层中有一方未定义坐标系，无法保证叠加位置。请先指定真实坐标系，或新建空白工程单独查看。");
    if (!l.crs().isEmpty()) layerExtent(l,p.crs);
}

QString layerSummary(const Layer& layer) {
    if (layer.raster) return QString("%1 × %2 · %3 波段 · %4").arg(layer.image.width).arg(layer.image.height)
        .arg(layer.image.bands).arg(layer.image.type);
    const auto t=wkbFlatten(layer.data.geometryType);
    QString type="混合";
    if(t==wkbPoint||t==wkbMultiPoint) type="点";
    else if(t==wkbLineString||t==wkbMultiLineString) type="线";
    else if(t==wkbPolygon||t==wkbMultiPolygon) type="面";
    return type+" · "+QLocale(QLocale::Chinese).toString(layer.data.features.size())+" 个要素";
}


QJsonObject styleJson(const Layer& l) {
    const auto& s=l.symbol;
    const auto& t=s.lettering;
    const QJsonObject type{{"family",t.family},{"ink",t.ink.name(QColor::HexArgb)},
        {"halo",t.halo.name(QColor::HexArgb)},{"size",t.size},{"haloWidth",t.haloWidth},
        {"anchor",t.anchor},{"prefix",t.prefix},{"suffix",t.suffix},{"dx",t.dx},{"dy",t.dy},
        {"angle",t.angle},{"priority",t.priority},{"decimals",t.decimals},{"bold",t.bold},
        {"italic",t.italic},{"avoid",t.avoid},{"minScale",t.minDenominator},{"maxScale",t.maxDenominator}};
    const auto& r=l.rasterStyle;
    QJsonArray breaks,colors;
    for(auto x:s.breaks) breaks.append(x);
    for(const auto& c:s.palette) colors.append(c.name(QColor::HexArgb));
    return {{"opacity",l.opacity},{"color",s.color.name(QColor::HexArgb)},{"outline",s.outline},
        {"pointSize",s.pointSize},{"fill",s.fill},{"label",s.labelField},{"classify",s.classifyField},
        {"typeStyle",type},{"stroke",s.stroke.isValid()?s.stroke.name(QColor::HexArgb):QString{}},
        {"marker",s.marker},{"dash",s.dash},{"casing",s.casing},{"captions",QJsonArray::fromStringList(s.captions)},
        {"hatch",s.hatch},{"lineOffset",s.lineOffset},
        {"labelName",l.data.fields.value(s.labelField).name},{"classifyName",l.data.fields.value(s.classifyField).name},
        {"classifyType",int(l.data.fields.value(s.classifyField).type)},{"scheme",s.scheme},{"breaks",breaks},{"categories",QJsonArray::fromStringList(s.categories)},
        {"palette",colors},{"red",r.red},{"green",r.green},{"blue",r.blue},{"mode",r.mode},
        {"stretch",r.stretch},{"min",r.minimum},{"max",r.maximum},{"gamma",r.gamma},{"smooth",r.smooth},
        {"ramp",r.ramp},{"reversed",r.reversed},{"hideZero",r.hideZero},
        {"heightUnit",r.heightUnit},{"sunAzimuth",r.sunAzimuth},{"sunAltitude",r.sunAltitude},
        {"exaggeration",r.exaggeration}};
}

void applyStyle(Layer& l,const QJsonObject& o) {
    auto& s=l.symbol;auto& r=l.rasterStyle;
    l.opacity=std::clamp(o["opacity"].toDouble(1),0.,1.);
    QColor c(o["color"].toString());
    if (c.isValid()) s.color=c;
    s.outline=std::clamp(o["outline"].toDouble(1.35),0.,32.);
    s.pointSize=std::clamp(o["pointSize"].toDouble(4.5),0.,64.);
    s.fill=std::clamp(o["fill"].toDouble(0.42),0.,1.);
    s.stroke=QColor(o["stroke"].toString());
    s.marker=o["marker"].toString("circle").left(24);
    s.dash=std::clamp(o["dash"].toInt(1),1,5);
    s.casing=std::clamp(o["casing"].toDouble(),0.,16.);
    s.lineOffset=std::clamp(o["lineOffset"].toDouble(),-32.,32.);
    s.hatch=std::clamp(o["hatch"].toInt(),0,5);
    auto& t=s.lettering;t=Lettering{};
    const auto type=o["typeStyle"].toObject();
    t.family=type["family"].toString(t.family).left(128);
    t.anchor=type["anchor"].toString("auto").left(24);
    auto ink=QColor(type["ink"].toString()),halo=QColor(type["halo"].toString());
    if(ink.isValid())t.ink=ink;
    if(halo.isValid())t.halo=halo;
    auto number=[&](const char* name,double min,double max,double fallback=0.){
        return std::clamp(type[name].toDouble(fallback),min,max);
    };
    t.size=number("size",5.,96.,12.5);t.haloWidth=number("haloWidth",0.,12.,1.6);
    t.prefix=type["prefix"].toString().left(60);t.suffix=type["suffix"].toString().left(60);
    t.dx=number("dx",-500,500);t.dy=number("dy",-500,500);t.angle=number("angle",-180,180);
    t.priority=std::clamp(type["priority"].toInt(5),0,10);
    t.decimals=std::clamp(type["decimals"].toInt(-1),-1,10);
    t.bold=type["bold"].toBool(true);t.italic=type["italic"].toBool();t.avoid=type["avoid"].toBool(true);
    t.minDenominator=number("minScale",0,1.e10);t.maxDenominator=number("maxScale",0,1.e10);
    auto field=[&](const QString& key) {
        auto name=o[key+"Name"].toString();
        if(!name.isEmpty()) {
            for(int i=0;i<l.data.fields.size();++i) {
                const auto& f=l.data.fields.at(i);
                if(f.name==name&&(key!="classify" || !o.contains("classifyType") || int(f.type)==o["classifyType"].toInt()))
                    return i;
            }
            return -1;
        }
        int index=o[key].toInt(-1);
        return index>=0 && index<l.data.fields.size()?index:-1;
    };
    s.labelField=field("label");s.classifyField=field("classify");
    s.scheme=o["scheme"].toString();
    s.breaks.clear();s.palette.clear();
    if(o["breaks"].toArray().size()>1024||o["palette"].toArray().size()>1024||o["categories"].toArray().size()>1024
       ||o["captions"].toArray().size()>1024)
        problem("分级样式的条目过多。请使用有效的工程副本。");
    for (auto x:o["breaks"].toArray()) s.breaks << x.toDouble();
    if(!std::is_sorted(s.breaks.cbegin(),s.breaks.cend()))problem("工程中的分级界限顺序不正确。");
    s.categories=o["categories"].toVariant().toStringList();
    for (auto x:o["palette"].toArray()) s.palette << QColor(x.toString());
    s.captions.clear();
    for(const auto& x:o["captions"].toArray()){
        if(s.captions.size()>=s.palette.size())break;
        s.captions<<x.toString().left(180);
    }
    auto band=[&](const char* key,int fallback) {return std::clamp(o[key].toInt(fallback),1,(l.raster?std::max(1,l.image.bands):65535));};
    r.red=band("red",1);r.green=band("green",2);r.blue=band("blue",3);
    r.mode=o["mode"].toString("auto");r.stretch=o["stretch"].toString("auto");
    r.minimum=o["min"].toDouble(0);r.maximum=o["max"].toDouble(255);
    r.ramp=o["ramp"].toString("marine");r.reversed=o["reversed"].toBool();r.hideZero=o["hideZero"].toBool();
    r.gamma=std::clamp(o["gamma"].toDouble(1.),0.05,12.);r.smooth=o["smooth"].toBool();
    r.heightUnit=o["heightUnit"].toString("auto");
    r.sunAzimuth=std::clamp(o["sunAzimuth"].toDouble(315.),0.,360.);
    r.sunAltitude=std::clamp(o["sunAltitude"].toDouble(43.),1.,90.);
    r.exaggeration=std::clamp(o["exaggeration"].toDouble(1.5),.1,50.);
}

QByteArray projectRevision(const QString& filename){
    if(!QFileInfo::exists(filename))return {};
    QFile file(filename);
    QCryptographicHash digest(QCryptographicHash::Sha256);
    if(!file.open(QIODevice::ReadOnly)||file.size()>1024LL*1024*1024||!digest.addData(&file))
        problem("无法核对已有工程。请确认文件可读，或另存为新文件。");
    return digest.result();
}
namespace {
QJsonObject encodeMap(const MapState& project,const QFileInfo& file) {
    layerTree(project);
    QJsonArray layers;
    for (const auto& l:project.layers) {
        progress();
        auto rel=l.source.isEmpty()||(l.embedded&&!l.raster)?QString():file.absoluteDir().relativeFilePath(l.source);
        if ((l.raster||!l.embedded) && rel.isEmpty()) problem("图层没有可引用的文件，请先将结果嵌入工程。");
        QJsonObject entry{{"id",l.id.toString(QUuid::WithoutBraces)},{"name",l.name},{"path",rel},
            {"sublayer",l.sublayer},{"encoding",l.encoding},{"raster",l.raster},{"visible",l.visible},
            {"crs",l.crs()},{"style",styleJson(l)}};
        if(project.priorLayers.contains(l.id))entry["beforeSolo"]=project.priorLayers.value(l.id);
        if(!l.groupId.isNull())entry["group"]=l.groupId.toString(QUuid::WithoutBraces);
        if(l.embedded && !l.raster) entry["snapshot"]=embedded(l.data);
        else entry["sourceState"]=l.sourceState.isEmpty()?describeSource(l):l.sourceState;
        layers.append(entry);
    }
    auto r=project.view;
    QJsonObject json{{"mapId",project.mapId.toString(QUuid::WithoutBraces)},{"mapName",project.mapName},
        {"background",project.background.name()},{"crs",project.crs},
        {"view",QJsonArray{r.x(),r.y(),r.width(),r.height()}},{"layers",layers},
        {"description",project.description},{"history",QJsonArray::fromStringList(project.history)},
        {"active",project.active.toString(QUuid::WithoutBraces)}};
    QJsonArray bookmarks;
    for(auto& mark:project.bookmarks){
        auto box=mark.view;
        bookmarks.append(QJsonObject{{"name",mark.name},{"crs",mark.crs},
            {"view",QJsonArray{box.x(),box.y(),box.width(),box.height()}}});
    }
    if(!bookmarks.isEmpty())json["bookmarks"]=bookmarks;
    QJsonArray groups;
    for(const auto& g:project.groups){
        QJsonObject entry{{"id",g.id.toString(QUuid::WithoutBraces)},{"name",g.name},
                          {"visible",g.visible},{"folded",g.folded},{"slot",g.slot}};
        if(project.priorGroups.contains(g.id))entry["beforeSolo"]=project.priorGroups.value(g.id);
        groups<<entry;
    }
    if(!groups.isEmpty())json["groups"]=groups;
    if(!project.printLayout.isEmpty())json["printLayout"]=project.printLayout;
    if(!project.relief.isEmpty())json["relief"]=project.relief;
    if(!project.colorPlan.isEmpty())json["colorPlan"]=project.colorPlan;
    return json;
}

MapState decodeMap(const QJsonObject& json,const QDir& base,const PathMap& replacements,
                   QStringList& warnings,bool modern) {
    if(!json["layers"].isArray() || json["layers"].toArray().size()>10000)
        problem("地图的图层列表损坏或超出限制。");
    MapState p;
    if(modern){
        p.mapId=QUuid(json["mapId"].toString());
        p.mapName=json["mapName"].toString().simplified();
        if(p.mapName.isEmpty()||p.mapName.size()>64||p.mapId.isNull())problem("地图名称或编号无效。");
        auto grouped=json["groups"];
        if(!grouped.isUndefined()&&(!grouped.isArray()||grouped.toArray().size()>10000))
            problem("图层组列表无效。");
        QSet<QString> names;
        for(const auto& raw:grouped.toArray()){
            auto obj=raw.toObject();LayerGroup g;
            g.id=QUuid(obj["id"].toString());g.name=obj["name"].toString().simplified();
            g.visible=obj["visible"].toBool(true);g.folded=obj["folded"].toBool(false);
            g.slot=obj["slot"].toInt();
            if(obj["beforeSolo"].isBool())p.priorGroups.insert(g.id,obj["beforeSolo"].toBool());
            if(g.name.isEmpty()||g.name.size()>64||names.contains(g.name.toCaseFolded())||g.slot<0)
                problem("图层组名称或顺序无效。");
            names.insert(g.name.toCaseFolded());p.groups<<g;
        }
        const QColor color(json["background"].toString());
        if(color.isValid())p.background=color;
        p.printLayout=json["printLayout"].toObject();p.relief=json["relief"].toObject();
        p.colorPlan=json["colorPlan"].toObject();
    }
    p.crs=canonicalCrs(json["crs"].toString());
    auto view=json["view"].toArray();
    if(view.size()==4) {
        for(auto v:view)if(!v.isDouble()||!std::isfinite(v.toDouble())||std::abs(v.toDouble())>1e16)
            problem("工程的地图范围无效。");
        p.view={view[0].toDouble(),view[1].toDouble(),view[2].toDouble(),view[3].toDouble()};
        if(!p.view.isValid())p.view={};
    }
    auto marks=json["bookmarks"].toArray();
    QSet<QString> seen;
    for(auto value:marks){
        auto obj=value.toObject();auto box=obj["view"].toArray();
        auto name=obj["name"].toString().trimmed();
        if(name.isEmpty()||name.size()>128||seen.contains(name.toCaseFolded())||box.size()!=4)
            problem("工程里的地图书签格式有误。");
        for(auto n:box)if(!n.isDouble()||!std::isfinite(n.toDouble())||std::abs(n.toDouble())>1e16)
            problem("书签的地图范围无效。");
        Bookmark mark{name,canonicalCrs(obj["crs"].toString()),
            {box[0].toDouble(),box[1].toDouble(),box[2].toDouble(),box[3].toDouble()}};
        if(!mark.view.isValid())problem("书签的地图范围无效。");
        p.bookmarks<<mark;seen<<name.toCaseFolded();
    }
    p.description=json["description"].toString();
    p.history=json["history"].toVariant().toStringList();
    p.active=QUuid(json["active"].toString());
    QSet<QUuid> ids;
    for(const auto value:json["layers"].toArray()) {
        const auto entry=value.toObject();
        const auto path=entry["path"].toString();
        const auto crs=entry["crs"].toString();
        const auto name=entry["name"].toString();
        progress(-1,"加载 "+name);
        Layer l;
        if (entry.contains("snapshot") && !entry["raster"].toBool()) {
            l.data=restored(entry["snapshot"].toObject());
            l.embedded=true;
            l.data.crs=canonicalCrs(crs);
            // Older snapshots could retain a stale source path. The embedded
            // version is self-contained, so the external path is never opened.
        } else {
            auto absolute=checkedPath(path,base,replacements);
            auto prior=entry["sourceState"].toObject();
            auto sub=entry["sublayer"].toString();
            if(entry["raster"].toBool()&&!prior["subset"].toString().isEmpty()) {
                auto names=subdatasets(absolute);int found=-1;
                for(int j=0;j<names.size();++j)
                    if(describedSubset(names[j],absolute)==prior["subset"].toString()) {found=j;break;}
                if(found<0)problem("图层「"+name+"」的原始子数据集已不存在。请检查数据源。");
                sub=QString::number(found);
            }
            l=openLayer(absolute,entry["raster"].toBool(),sub,entry["encoding"].toString());
            auto changes=changedSource(l,prior);
            if(!changes.isEmpty())warnings<<(modern?p.mapName+" / "+name:name)+"  ·  "+changes.join("、");
            if (l.crs().isEmpty() && !crs.isEmpty()) {
                if (l.raster) l.image.crs=canonicalCrs(crs);else l.data.crs=canonicalCrs(crs);
            } else if(!crs.isEmpty() && !sameCrs(l.crs(),crs)) {
                problem("图层「"+name+"」的坐标系已改变，请确认是否为同一数据源。");
            }
        }
        l.id=QUuid(entry["id"].toString());
        if (l.id.isNull() || ids.contains(l.id)) problem("工程包含无效或重复的图层编号。");
        ids.insert(l.id);
        if(modern&&entry["beforeSolo"].isBool())p.priorLayers.insert(l.id,entry["beforeSolo"].toBool());
        if(modern&&entry.contains("group")) {
            l.groupId=QUuid(entry["group"].toString());
            if(l.groupId.isNull())problem("存在无效的分组引用。");
        }
        l.name=name;l.visible=entry["visible"].toBool(true);
        applyStyle(l,entry["style"].toObject());
        if (l.crs().isEmpty()!=p.crs.isEmpty()) problem("工程中有图层缺少坐标信息。");
        checkCompatible(p,l);
        p.layers.append(std::move(l));
    }
    if (!ids.contains(p.active) && !p.layers.isEmpty()) p.active=p.layers.first().id;
    if(p.layers.isEmpty())p.active={};
    layerTree(p);
    if(p.priorLayers.isEmpty())p.priorGroups.clear();
    syncGroups(p);
    return p;
}
void validateMaps(const Project& p){
    if(p.mapIndex<0||p.mapIndex>=p.mapCount()||p.mapCount()>MaxMaps)problem("工程中地图数量或活动地图无效。");
    QSet<QUuid> ids;QSet<QString> names;
    for(int i=0;i<p.mapCount();++i){
        const auto& state=mapAt(p,i);
        auto key=state.mapName.simplified().toCaseFolded();
        if(state.mapId.isNull()||ids.contains(state.mapId)||names.contains(key)||
           key.isEmpty()||state.mapName.size()>64)problem("工程内的地图名称或编号重复、缺失或过长。");
        ids.insert(state.mapId);names.insert(key);
    }
}
} // namespace

QByteArray saveProject(const Project& project,const QString& filename,std::optional<QByteArray> expected) {
    QFileInfo file(filename);
    if (file.suffix().toLower()!="mygis") problem("新版工程请保存为 .mygis 文件。");
    validateMaps(project);
    // Old clients reject v3 instead of silently dropping other maps on save.
    QJsonObject json=encodeMap(project,file);
    json["application"]="MYGIS";json["version"]=3;
    json["mapIndex"]=project.mapIndex;
    QJsonArray other;
    for(const auto& map:project.otherMaps)other<<encodeMap(map,file);
    json["otherMaps"]=other;
    QSaveFile target(filename);
    auto bytes=QJsonDocument(json).toJson(QJsonDocument::Compact);
    if (bytes.size()>1024LL*1024*1024) problem("工程将超过 1 GiB，请将大型结果单独导出后引用。");
    if (!target.open(QIODevice::WriteOnly) || target.write(bytes)!=bytes.size())
        problem("工程写入失败，原文件保持不变。\n"+target.errorString());
    progress();
    QLockFile lock(filename+".mygis-lock");
    if(expected){
        if(!lock.tryLock(0))problem("另一个窗口正在保存此工程。请稍后再试，或使用「工程另存为」。");
        if(projectRevision(filename)!=*expected)throw ProjectConflict();
    }
    auto revision=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
    progress();
    if (!target.commit()) problem("无法提交工程，请检查磁盘空间和权限。\n"+target.errorString());
    return revision;
}

Project readProject(const QString& filename,const PathMap& replacements,QByteArray* revision) {
    requireLocalFileName(filename);
    QFile file(filename);
    if (!file.open(QIODevice::ReadOnly)) problem("无法打开工程。\n"+file.errorString());
    const QDir base=QFileInfo(filename).absoluteDir();
    if(filename.endsWith(".txt",Qt::CaseInsensitive)&&file.size()>32LL*1024*1024)problem("旧版工程过大，请检查文件类型。");
    if(file.size()>1024LL*1024*1024) problem("工程超出 1 GiB，请将大图层单独导出后引用。");
    auto bytes=file.readAll();
    if(file.error()!=QFileDevice::NoError)problem("读取工程失败，请检查文件和存储位置。");
    if(revision)*revision=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
    if (filename.endsWith(".txt",Qt::CaseInsensitive)) return readLegacy(bytes,base,replacements);
    QJsonParseError error;
    const auto doc=QJsonDocument::fromJson(bytes,&error);
    auto json=doc.object();
    if (error.error!=QJsonParseError::NoError || json["application"]!="MYGIS" || !json["layers"].isArray())
        problem("工程格式损坏或不是 MYGIS 工程。");
    int version=json["version"].toInt();
    if(version!=2&&version!=3)problem("该工程版本无法识别，请使用更新版本打开。");
    Project p;
    static_cast<MapState&>(p)=decodeMap(json,base,replacements,p.sourceWarnings,version==3);
    p.importedV2=version==2;
    if(version==3) {
        auto maps=json["otherMaps"];
        if(!maps.isArray()||maps.toArray().size()>=MaxMaps)problem("工程内地图列表无效。");
        p.mapIndex=json["mapIndex"].toInt(-1);
        for(auto item:maps.toArray()){
            auto obj=item.toObject();
            if(obj.contains("otherMaps"))problem("地图不能嵌套工程。");
            p.otherMaps<<decodeMap(obj,base,replacements,p.sourceWarnings,true);
        }
        validateMaps(p);
    }
    return p;
}
} // namespace mygis
