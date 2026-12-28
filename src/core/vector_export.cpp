#include "core/vector_export.h"
#include "core/vector_io.h"
#include "core/geo.h"
#include "core/context.h"
#include "core/output.h"
#include "core/validation.h"
#include <ogrsf_frmts.h>
#include <cpl_string.h>
#include <QDate>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>
#include <cmath>
#include <optional>

namespace mygis {
namespace {
using Dataset=GDALDatasetUniquePtr;

void setValue(OGRFeature& feature, int index, const Field& f, const QVariant& v) {
    if (!v.isValid() || v.isNull()) { feature.SetFieldNull(index); return; }
    switch (f.type) {
    case OFTInteger: feature.SetField(index, v.toInt()); break;
    case OFTInteger64: feature.SetField(index, GIntBig(v.toLongLong())); break;
    case OFTReal: feature.SetField(index, v.toDouble()); break;
    case OFTBinary: {
        const auto bytes=v.toByteArray();
        feature.SetField(index, int(bytes.size()), static_cast<const void*>(bytes.constData()));
        break;
    }
    default: feature.SetField(index,v.toString().toUtf8().constData()); break;
    }
}

// Shapefile fields are limited to ten bytes. Do not split a UTF-8 code point.
QString dbfName(QString name,const QSet<QString>& used) {
    if (name.isEmpty()) name="field";
    for (int i=1; ; ++i) {
        const QString suffix=i==1 ? QString{} : "_"+QString::number(i);
        auto stem=name;
        while (stem.toUtf8().size()+suffix.size()>10) {
            if (stem.size()>1 && stem.back().isLowSurrogate()) stem.chop(2);
            else stem.chop(1);
        }
        if (!used.contains((stem+suffix).toCaseFolded())) return stem+suffix;
    }
}



QString portableTitle(QString name,const QSet<QString>& taken) {
    name.replace(QRegularExpression("[\\x00-\\x1f/\\\\]"),"_");
    name=name.trimmed();
    if(name.isEmpty())name="features";
    if(name.startsWith("gpkg_",Qt::CaseInsensitive)||name.startsWith("sqlite_",Qt::CaseInsensitive)||
       name.startsWith("rtree_",Qt::CaseInsensitive)||name.compare("spatial_ref_sys",Qt::CaseInsensitive)==0)
        name="data_"+name;
    QString choice=name;
    for(int i=2;taken.contains(choice.toCaseFolded());++i)choice=name+"_"+QString::number(i);
    return choice;
}
QString textValue(const QVariant& v,const Field& f){
    if(f.type==OFTReal)return QString::number(v.toDouble(),'g',17);
    if(f.type==OFTBinary)return QString::fromLatin1(v.toByteArray().toBase64());
    return v.toString();
}
void ensureFieldName(const QString& name){
    if(name.trimmed().isEmpty()||name.size()>4096||name.contains(QRegularExpression("[\\x00-\\x1f]")))
        problem("输出字段名不能为空，也不能含制表符或换行。");
}
} // namespace

QStringList packageLayerNames(const Layers& layers) {
    QStringList names;
    QSet<QString> taken;
    for(const auto& layer:layers) {
        auto title=portableTitle(layer.name,taken);
        taken.insert(title.toCaseFolded());
        names<<title;
    }
    return names;
}

QStringList actualFieldNames(const QVector<Field>& fields,const QString& ext) {
    QSet<QString> used;
    QStringList names;
    for(const auto& f:fields) {
        QString name=ext=="shp"?dbfName(f.name,used):f.name;
        if(ext=="kml"){
            static const QSet<QString> reserved{"id","timestamp","begin","end","altitudemode","tessellate","extrude","visibility","draworder","icon"};
            if(reserved.contains(name.toCaseFolded()))name="attr_"+name;
            name.replace(QRegularExpression("[^\\p{L}\\p{N}_.-]"),"_");
            if(name.isEmpty()||(!name.front().isLetter()&&name.front()!='_'))name="attr_"+name;
            auto base=name;
            for(int i=2;used.contains(name.toCaseFolded());++i)name=base+"_"+QString::number(i);
        }
        names<<name;
        used.insert(name.toCaseFolded());
    }
    return names;
}

VectorData prepareExport(const Layer& layer,const ExportPlan& plan) {
    if(layer.raster)problem("请使用栅格格式转换导出影像。");
    if(plan.selectedOnly&&layer.selected.isEmpty())problem("尚未选择任何要素。");
    VectorData out;
    out.crs=layer.crs();
    QSet<QString> used;
    bool passthrough=plan.fields.size()==layer.data.fields.size()&&!plan.addId;
    for(const auto& column:plan.fields){
        if(column.index<0||column.index>=layer.data.fields.size())problem("字段结构已改变，请重新导出。");
        Field dest=layer.data.fields[column.index];
        dest.name=column.name.trimmed();
        ensureFieldName(dest.name);
        if(used.contains(dest.name.toCaseFolded()))problem("输出字段重名，请修改「"+dest.name+"」。");
        used.insert(dest.name.toCaseFolded());
        if(column.asText)dest=Field{dest.name,OFTString};
        passthrough=passthrough&&column.index==out.fields.size()&&!column.asText;
        out.fields.append(dest);
    }
    if(plan.addId)out.fields.append({uniqueField(out.fields,"source_id"),OFTInteger64});
    out.features.reserve(plan.selectedOnly?layer.selected.size():layer.data.features.size());
    for(int i=0;i<layer.data.features.size();++i){
        if((i&511)==0)progress();
        if(plan.selectedOnly&&!layer.selected.contains(i))continue;
        const auto& f=layer.data.features.at(i);
        if(passthrough){out.features.append(f);continue;}
        Feature dest{f.geom,{},f.fid};
        dest.values.reserve(out.fields.size());
        for(const auto& c:plan.fields){
            auto v=f.values.value(c.index);
            if(c.asText&&!v.isNull())v=textValue(v,layer.data.fields.at(c.index));
            dest.values.append(v);
        }
        if(plan.addId)dest.values<<QVariant::fromValue(f.fid);
        out.features.append(std::move(dest));
    }
    if(out.features.isEmpty())problem("当前范围没有可导出的要素。");
    out.geometryType=inferredGeometry(out);
    if(!plan.targetCrs.isEmpty())out=project(out,parseCrs(plan.targetCrs));
    return out;
}

QStringList exportWarnings(const VectorData& data,const QString& extension) {
    QStringList notes;
    if (extension=="shp") {
        auto names=actualFieldNames(data.fields,extension);
        for(int i=0;i<names.size();++i)if(names[i]!=data.fields[i].name)notes<<data.fields[i].name+" → "+names[i];
        if (!notes.isEmpty()) notes.prepend("Shapefile 字段名限 10 字节，下列名称将缩短。");
        notes<<"DBF 文本限 254 字节，可能去掉首尾空白、合并空文本与空值并舍入小数。长编号建议转成文本。";
    }
    if(extension=="csv")notes<<"UTF-8 表格请连同 .csvt、.prj 保存。空字符串和空值可能合并。请将编号作为文本导入表格软件。";
    if (extension=="geojson"||extension=="json"||extension=="kml")
        notes<<"坐标将转换为 WGS 84 经纬度，M 值不保留。超长编号建议转为文本。";
    if(extension=="kml")notes<<"KML 适合浏览。名称和描述会用作地标标签，空值、属性类型和字段名可能变化。";
    if(extension=="fgb")notes<<"FlatGeobuf 按空间索引排列，记录顺序可能改变。";
    return notes;
}

namespace {
struct FieldSize {int width=0,precision=0;};

// DBF uses fixed-width text columns even for numbers. Size fields from the
// actual data and reject values that would silently become blank or zero.
QVector<FieldSize> dbfSizes(const VectorData& data){
    if(data.fields.size()>255)problem("Shapefile 属性表超过 255 列。请减少字段或选用 GeoPackage。");
    QVector<FieldSize> sizes;
    for(const auto& field:data.fields) {
        switch(field.type){
        case OFTInteger:sizes.append({11,0});break;
        case OFTInteger64:sizes.append({18,0});break;
        case OFTReal:sizes.append({24,17});break;
        case OFTDate:sizes.append({8,0});break;
        case OFTString:sizes.append({1,0});break;
        default:problem("字段「"+field.name+"」的类型不能完整写入 DBF。请在导出时转为文本或改用 GeoPackage。");
        }
    }
    for(int row=0;row<data.features.size();++row){
        if((row&511)==0)progress();
        const auto& values=data.features.at(row).values;
        if(values.size()!=sizes.size())problem("要素属性与字段结构不一致。");
        for(int i=0;i<values.size();++i) {
            if(values.at(i).isNull())continue;
            const auto& v=values.at(i);
            const auto& field=data.fields.at(i);
            auto& size=sizes[i];
            auto reject=[&](const QString& why){
                problem(QString("第 %1 条的「%2」%3。请将该列转为文本、排除该列，或选用 GeoPackage。")
                    .arg(row+1).arg(field.name,why));
            };
            if(field.type==OFTString) {
                auto bytes=v.toString().toUtf8().size();
                if(bytes>254)problem(QString("第 %1 条的「%2」有 %3 字节，超过 DBF 文本的 254 字节。请排除此列或改用 GeoPackage。")
                    .arg(row+1).arg(field.name).arg(bytes));
                size.width=std::max(size.width,int(bytes));
            }else if(field.type==OFTInteger64) {
                if(QString::number(v.toLongLong()).size()>18)reject("超出可通用读取的长整数宽度");
            }else if(field.type==OFTReal) {
                const double x=v.toDouble();
                if(!std::isfinite(x))reject("含有非有限数值");
                const int integral=int(QString::number(std::abs(x),'f',0).size())+(std::signbit(x)?1:0);
                size.precision=std::min(size.precision,size.width-integral-1);
                if(size.precision<1)reject("整数部分过长");
            }
        }
    }
    int sum=1;
    for(auto col:sizes)sum+=col.width;
    if(sum>65535)problem("DBF 单条记录过宽。请排除部分字段或改用 GeoPackage。");
    return sizes;
}

void writeLayer(GDALDataset* ds,const VectorData& prepared,const QString& title,const QString& ext,bool xy) {
    if(prepared.features.isEmpty())problem("图层「"+title+"」没有可导出的要素。");
    const bool geo=ext=="geojson"||ext=="json",gpkg=ext=="gpkg",shp=ext=="shp";
    auto type=inferredGeometry(prepared);
    if (shp && (type==wkbUnknown || wkbFlatten(type)==wkbGeometryCollection))
        problem("Shapefile 只能保存一种几何类别，请改为 GeoPackage 或拆分图层。");
    std::optional<OGRSpatialReference> sr;
    if (!prepared.crs.isEmpty()) sr.emplace(parseCrs(prepared.crs));
    CPLStringList creation;
    const QVector<FieldSize> sizes=shp?dbfSizes(prepared):QVector<FieldSize>{};
    if(shp){
        creation.SetNameValue("ENCODING","UTF-8");
        creation.SetNameValue("2GB_LIMIT","YES");
    }
    if (gpkg) {
        const QString fid=uniqueField(prepared.fields,"fid"), geom=uniqueField(prepared.fields,"geom");
        creation.SetNameValue("FID",fid.toUtf8());
        creation.SetNameValue("GEOMETRY_NAME",geom.toUtf8());
        creation.SetNameValue("SPATIAL_INDEX","YES");
    }
    if (ext=="csv") {
        if(xy&&wkbFlatten(type)!=wkbPoint)problem("只有单点要素才能导出为 X、Y 列。多点请先拆分。");
        const auto reserved=xy?QStringList{"x","y"}:QStringList{"wkt"};
        for(const auto& f:prepared.fields)if(reserved.contains(f.name,Qt::CaseInsensitive))
            problem("属性名「"+f.name+"」与坐标列重复。请在字段设置中更改名称。");
        if(xy&&(wkbHasZ(type)||wkbHasM(type)))problem("X、Y 两列无法保留 Z 或 M 值。请使用 WKT 表格。");
        creation.SetNameValue("GEOMETRY",xy?"AS_XY":"AS_WKT");
        creation.SetNameValue("WRITE_BOM","YES");
        creation.SetNameValue("CREATE_CSVT","YES");
    }
    if (geo) {
        creation.SetNameValue("RFC7946","YES");
        creation.SetNameValue("COORDINATE_PRECISION","12");
    }
    auto* layer=ds->CreateLayer(title.toUtf8(),sr?&*sr:nullptr,type,creation.List());
    if (!layer) problem("创建输出图层失败。",true);
    auto names=actualFieldNames(prepared.fields,ext);
    QVector<int> indices;
    QSet<QString> used;
    for(int column=0;column<prepared.fields.size();++column){
        const auto& f=prepared.fields.at(column);
        ensureFieldName(f.name);
        auto name=names[column];
        if (used.contains(name.toCaseFolded())) problem("存在重名字段，请重新命名。");
        used.insert(name.toCaseFolded());
        if (f.type==OFTBinary && !gpkg) problem("二进制属性需要使用 GeoPackage。");
        // KML has two predeclared fields. Other drivers can also define
        // columns before CreateField, so source positions are not field IDs.
        auto* schema=layer->GetLayerDefn();
        const int existing=schema->GetFieldIndex(name.toUtf8());
        if(ext=="kml"&&existing>=0) {
            indices<<existing;continue;
        }
        int before=schema->GetFieldCount();
        OGRFieldDefn def(name.toUtf8(),ext=="kml"?OFTString:f.type);
        if (f.subtype!=OFSTNone&&ext!="kml") def.SetSubType(f.subtype);
        if(shp){def.SetWidth(sizes.at(column).width);def.SetPrecision(sizes.at(column).precision);}
        if (layer->CreateField(&def)!=OGRERR_NONE||layer->GetLayerDefn()->GetFieldCount()!=before+1)
            problem("无法写入字段 "+name,true);
        indices<<before;
    }
    int count=0;
    for (const auto& f: prepared.features) {
        if (count%256==0) progress(double(count)/prepared.features.size(),"写入新数据");
        if (f.values.size()!=prepared.fields.size()) problem("要素属性与字段结构不一致，已中止导出。");
        OGRFeatureUniquePtr dst(OGRFeature::CreateFeature(layer->GetLayerDefn()));
        if (!dst) problem("无法创建输出要素。");
        if (f.geom) {
            auto* g=f.geom->clone();
            if (type!=wkbUnknown && wkbFlatten(type)!=wkbFlatten(g->getGeometryType()))
                g=OGRGeometryFactory::forceTo(g,type);
            if (!g || dst->SetGeometryDirectly(g)!=OGRERR_NONE)
                problem("无法转换要素几何，已中止导出。",true);
        }
        for (int i=0;i<f.values.size();++i) {
            const auto& field=prepared.fields.at(i);
            const auto& value=f.values.at(i);
            if(!value.isNull()&&field.type==OFTString&&value.toString().contains(QChar::Null))
                problem("字段「"+field.name+"」含有空字符。请清理文字后导出。");
            if(!value.isNull()&&field.type==OFTReal&&!std::isfinite(value.toDouble()))
                problem("字段「"+field.name+"」含有 NaN 或无限值。请先清理或将该列转成文本。");
            if(shp&&field.type==OFTReal&&!value.isNull()){
                const auto encoded=QString::number(value.toDouble(),'f',sizes.at(i).precision);
                if(encoded.size()>sizes.at(i).width||(value.toDouble()!=0&&encoded.toDouble()==0))
                    problem(QString("第 %1 条「%2」写入 DBF 会溢出或舍入为零，请使用 GeoPackage 或设为文本。").arg(count+1).arg(field.name));
            }
            if(ext=="kml"&&!value.isNull())dst->SetField(indices[i],textValue(value,field).toUtf8().constData());
            else setValue(*dst,indices[i],field,value);
        }
        if (layer->CreateFeature(dst.get())!=OGRERR_NONE)
            problem(QString("第 %1 个要素写入失败。").arg(count+1),true);
        ++count;
    }
}


Dataset create(const QString& target,const QString& ext) {
    static const QMap<QString,QString> names{{"gpkg","GPKG"},{"shp","ESRI Shapefile"},{"geojson","GeoJSON"},
        {"json","GeoJSON"},{"csv","CSV"},{"kml","KML"},{"fgb","FlatGeobuf"}};
    if(!names.contains(ext))problem("输出格式请选 GPKG、SHP、GeoJSON、CSV、KML 或 FGB。");
    auto* driver=GetGDALDriverManager()->GetDriverByName(names.value(ext).toUtf8());
    if(!driver)problem("此安装包缺少对应的写入驱动。");
    CPLErrorReset();
    Dataset ds(driver->Create(target.toUtf8(),0,0,0,GDT_Unknown,nullptr));
    if(!ds)problem("无法新建输出文件。",true);
    return ds;
}
Dataset reopen(const QString& path) {
    CPLErrorReset();
    Dataset ds(GDALDataset::Open(path.toUtf8(),GDAL_OF_VECTOR|GDAL_OF_READONLY|GDAL_OF_VERBOSE_ERROR));
    if(!ds||ds->GetLayerCount()==0)problem("输出文件无法重新打开。",true);
    return ds;
}

bool attributeMatches(const QVariant& expected,const Field& field,const OGRFeature& f,int i,bool shp){
    const bool has=f.IsFieldSetAndNotNull(i);
    if(expected.isNull())return !has;
    if(!has)return shp&&field.type==OFTString&&expected.toString().trimmed().isEmpty();
    switch(field.type){
    case OFTInteger:case OFTInteger64:return expected.toLongLong()==f.GetFieldAsInteger64(i);
    case OFTReal:{
        const auto a=expected.toDouble(),b=f.GetFieldAsDouble(i);
        if(a==b)return true;
        if(!std::isfinite(b)||b==0||a==0)return false;
        return shp&&std::abs(a-b)<=std::max(1e-16,std::abs(a)*1e-12);
    }
    case OFTBinary:{
        int n=0;
        const auto* raw=f.GetFieldAsBinary(i,&n);
        return expected.toByteArray()==QByteArray(reinterpret_cast<const char*>(raw),n);
    }
    case OFTString:{
        auto a=expected.toString(),b=QString::fromUtf8(f.GetFieldAsString(i));
        if(shp){while(a.endsWith(' '))a.chop(1);while(a.startsWith(' '))a.remove(0,1);}
        return a==b;
    }
    case OFTDate:return expected.toString().replace('-','/')==QString::fromUtf8(f.GetFieldAsString(i));
    default:return true;
    }
}

void verifyLayer(OGRLayer* layer,const VectorData& prepared,const QString& ext) {
    if(!layer||layer->GetFeatureCount(TRUE)!=prepared.features.size())
        problem("输出记录数与输入不一致，已取消保存。");
    if(ext=="kml"){
        const auto names=actualFieldNames(prepared.fields,ext);
        auto* schema=layer->GetLayerDefn();
        layer->ResetReading();
        for(int i=0;i<prepared.features.size();++i) {
            if((i&511)==0)progress(double(i)/prepared.features.size(),"核对 KML 地标及扩展数据");
            OGRFeatureUniquePtr f(layer->GetNextFeature());
            if(!f)problem("读取 KML 失败。");
            for(int k=0;k<names.size();++k) {
                const auto& v=prepared.features.at(i).values.at(k);
                if(v.isNull())continue;
                const auto value=textValue(v,prepared.fields.at(k));
                if(value.isEmpty())continue;
                int index=schema->GetFieldIndex(names[k].toUtf8());
                if(index<0||QString::fromUtf8(f->GetFieldAsString(index))!=value)
                    problem(QString("KML 无法保留第 %1 条的字段「%2」，请改名、排除此列或改用 GeoPackage。")
                        .arg(i+1).arg(names.at(k)));
            }
        }
        return;
    }
    bool shp=ext=="shp";
    if(!shp&&ext!="gpkg")return;
    auto* def=layer->GetLayerDefn();
    auto fields=actualFieldNames(prepared.fields,ext);
    if(!fields.isEmpty()&&def->GetFieldCount()!=fields.size())problem("回读的属性字段数量有变，已中止导出。");
    for(int col=0;col<fields.size();++col){
        auto actual=QString::fromUtf8(def->GetFieldDefn(col)->GetNameRef());
        if(actual!=fields[col])problem("输出驱动更改了列名「"+fields[col]+"」。请使用其他列名或格式。");
    }
    if(!prepared.crs.isEmpty()&&(!layer->GetSpatialRef()||layer->GetSpatialRef()->IsEmpty()))
        problem("回读时丢失了坐标系，已取消导出。");
    layer->ResetReading();
    for(int row=0;row<prepared.features.size();++row){
        if((row&511)==0)progress(double(row)/prepared.features.size(),"回读并核对属性");
        const auto& input=prepared.features.at(row);
        OGRFeatureUniquePtr feature(layer->GetNextFeature());
        if(!feature)problem("无法回读已写入的要素。",true);
        if(present(input.geom)){
            auto* geom=feature->GetGeometryRef();
            if(!geom||geom->IsEmpty()||(input.geom->Is3D()&&!geom->Is3D())||(input.geom->IsMeasured()&&!geom->IsMeasured()))
                problem(QString("回读第 %1 条时几何或维度丢失，已取消保存。").arg(row+1));
        }
        for(int i=0;i<prepared.fields.size();++i) {
            if(!attributeMatches(input.values.at(i),prepared.fields.at(i),*feature,i,shp))
                problem(QString("第 %1 条的「%2」回读结果发生变化。请检查数值精度、选择文本列或更换格式。")
                    .arg(row+1).arg(fields.at(i)));
        }
    }
}
void exportSingle(const VectorData& data,const QString& path,bool xy) {
    const auto ext=QFileInfo(path).suffix().toLower();
    if(xy&&ext!="csv")problem("仅 CSV 表格支持导出独立的 X、Y 坐标列。");
    NewDataset target(path);
    const bool wgs=ext=="geojson"||ext=="json"||ext=="kml";
    auto prepared=wgs?project(data,parseCrs("4326")):data;
    auto ds=create(target.path(),ext);
    auto title=QFileInfo(path).completeBaseName();
    if(ext=="gpkg")title=portableTitle(title,{});
    const bool transaction=ext=="gpkg"&&ds->StartTransaction()==OGRERR_NONE;
    writeLayer(ds.get(),prepared,title,ext,xy);
    if(transaction&&ds->CommitTransaction()!=OGRERR_NONE)problem("无法提交输出数据。",true);
    if(ds->Close()!=CE_None)problem("输出数据未完整写入。",true);
    ds.reset();
    auto checked=reopen(target.path());
    verifyLayer(checked->GetLayer(0),prepared,ext);
    checked.reset();
    target.commit();
}
} // namespace

void exportVector(const VectorData& data,const QString& path) {exportSingle(data,path,false);}
void exportPlanned(const Layer& layer,const ExportPlan& plan,const QString& path) {
    exportSingle(prepareExport(layer,plan),path,plan.pointXY);
}
void exportPackage(const Layers& layers,const QString& path){
    if(layers.isEmpty())problem("请勾选要导出的矢量图层。");
    if(QFileInfo(path).suffix().compare("gpkg",Qt::CaseInsensitive)!=0)
        problem("多图层数据库请保存为 .gpkg。");
    NewDataset target(path);
    auto db=create(target.path(),"gpkg");
    auto titles=packageLayerNames(layers);
    for(int i=0;i<layers.size();++i) {
        const auto& layer=layers.at(i);
        if(layer.raster)problem("仅矢量图层可写入该数据库。");
        progress(double(i)/layers.size(),QString("写入图层 %1 / %2   %3").arg(i+1).arg(layers.size()).arg(titles[i]));
        const bool transaction=db->StartTransaction()==OGRERR_NONE;
        writeLayer(db.get(),layer.data,titles[i],"gpkg",false);
        if(transaction&&db->CommitTransaction()!=OGRERR_NONE)problem("无法提交图层「"+titles[i]+"」。",true);
    }
    if(db->Close()!=CE_None)problem("无法完成 GeoPackage 数据库写入。",true);
    db.reset();
    auto checked=reopen(target.path());
    if(checked->GetLayerCount()!=layers.size())problem("回读图层数量不一致。");
    for(int i=0;i<layers.size();++i)verifyLayer(checked->GetLayerByName(titles[i].toUtf8()),layers.at(i).data,"gpkg");
    checked.reset();
    target.commit();
}
} // namespace mygis
