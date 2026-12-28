#include "core/vector_io.h"
#include "core/validation.h"
#include "core/table.h"
#include <QStringDecoder>
#include "core/context.h"
#include "core/geo.h"
#include "core/output.h"

#include <ogrsf_frmts.h>
#include <cpl_string.h>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QMap>
#include <QTemporaryDir>
#include <QtEndian>
#include <algorithm>
#include <optional>
#include <cmath>

namespace mygis {
namespace {
using Dataset = GDALDatasetUniquePtr;

bool likelyUtf8(const QByteArray& bytes) {
    if (bytes.isValidUtf8()) return true;
    // A bounded read can stop in the middle of a Unicode sequence.
    for (int i = 1; i <= 3 && bytes.size() > i; ++i)
        if (static_cast<uchar>(bytes.at(bytes.size()-i)) >= 0xc2 &&
            QByteArrayView(bytes).first(bytes.size()-i).isValidUtf8()) return true;
    return false;
}

QString sibling(const QString& path, const QString& ext) {
    auto info = QFileInfo(path);
    return info.dir().absoluteFilePath(info.completeBaseName()+"."+ext);
}

Dataset open(const QString& path, const CPLStringList& opts = {}) {
    requireLocalFileName(path);
    if (!QFileInfo(path).exists()) problem("找不到数据，请检查路径是否已移动。\n"+path);
    CPLErrorReset();
    Dataset ds(GDALDataset::Open(path.toUtf8(), GDAL_OF_VECTOR | GDAL_OF_READONLY | GDAL_OF_VERBOSE_ERROR,
                                 nullptr,opts.List(),nullptr));
    if (!ds || ds->GetLayerCount()==0) problem("无法打开矢量图层。请检查格式和配套文件。\n"+path,true);
    return ds;
}

QVariant valueOf(const OGRFeature& f, int i, const Field& field) {
    if (!f.IsFieldSetAndNotNull(i)) return {};
    switch (field.type) {
    case OFTInteger: return f.GetFieldAsInteger(i);
    case OFTInteger64: return QVariant::fromValue(qint64(f.GetFieldAsInteger64(i)));
    case OFTReal: return f.GetFieldAsDouble(i);
    case OFTBinary: {
        int size = 0;
        auto* bytes = f.GetFieldAsBinary(i,&size);
        return QByteArray(reinterpret_cast<const char*>(bytes),size);
    }
    default: return QString::fromUtf8(f.GetFieldAsString(i));
    }
}

QString utf8Table(const QString& path, const QString& enc, QTemporaryDir& tmp) {
    if (enc.isEmpty() || enc.compare("UTF-8",Qt::CaseInsensitive)==0) return path;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) problem(file.errorString());
    QFile out(tmp.filePath("table."+QFileInfo(path).suffix()));
    if (!out.open(QIODevice::WriteOnly)) problem("无法在临时目录中转换表格编码。");
    if(enc.startsWith("UTF-16",Qt::CaseInsensitive)) {
        QStringDecoder decoder(QStringConverter::Utf16);
        while(!file.atEnd()) {
            progress();
            QByteArray raw=file.read(65536);
            if(raw.isEmpty()||raw.size()%2!=0)problem("UTF-16 表格内容不完整。");
            QString converted=decoder(raw);
            auto bytes=converted.toUtf8();
            if(decoder.hasError()||out.write(bytes)!=bytes.size())problem("UTF-16 表格转码失败。");
        }
        if(!out.flush())problem("无法保存临时表格。");
        return out.fileName();
    }
    while (!file.atEnd()) {
        progress();
        auto raw=file.readLine();
        auto* converted=CPLRecode(raw.constData(), enc.toUtf8().constData(), CPL_ENC_UTF8);
        if (!converted) problem("无法转换表格编码，请指定 UTF-8 或 GB18030。");
        const QByteArray bytes(converted);
        CPLFree(converted);
        if (out.write(bytes)!=bytes.size()) problem("表格转码失败，请检查磁盘空间。");
    }
    return out.fileName();
}

// A few older DBF writers leave an extra, undescribed field at the end of each row.
// The nominal numeric column can then contain partial text. Never convert that text
// to a plausible but invented integer. Retain the bytes from the declared range.
struct DbfCheck {
    QFile file;
    int header=0, stride=0;
    QMap<int,QPair<int,int>> uncertain;
    void inspect(const QString& path,VectorData& data) {
        file.setFileName(sibling(path,"dbf"));
        if (!file.open(QIODevice::ReadOnly)) return;
        auto head=file.read(32);
        if (head.size()!=32) return;
        header=qFromLittleEndian<quint16>(head.constData()+8);
        stride=qFromLittleEndian<quint16>(head.constData()+10);
        if (header<33 || stride<=1 || (header-33)/32!=data.fields.size()) return;
        auto defs=file.read(header-32);
        if (defs.size()!=header-32) return;
        int at=1;
        for (int i=0;i<data.fields.size();++i) {
            const auto bytes=static_cast<uchar>(defs.at(i*32+16));
            if (defs.at(i*32+11)=='N' || defs.at(i*32+11)=='F') uncertain[i]={at,bytes};
            at+=bytes;
        }
        if (at==stride) { uncertain.clear();return; }
        data.warnings << QString("DBF 记录长度为 %1 字节，字段合计 %2 字节。请核对属性后再用于统计。")
                         .arg(stride).arg(at);
        if (at>stride) problem("DBF 字段总宽度超出记录长度，请修复数据表。");
        for (int i:uncertain.keys()) {
            data.warnings << "存在结构异常，已按原始文本保留数值列 "+data.fields[i].name+"。";
            data.fields[i].type=OFTString;
            data.fields[i].subtype=OFSTNone;
        }
    }
    QVariant raw(qint64 fid,int field) {
        if (fid<0 || fid>=file.size()/stride) problem("无法定位 DBF 记录。");
        auto [pos,width]=uncertain.value(field);
        if (!file.seek(header+stride*fid+pos)) problem("无法读取 DBF 原始记录。");
        auto bytes=file.read(width).trimmed();
        if (bytes.isEmpty() || bytes==QByteArray(bytes.size(),'*')) return {};
        return QString::fromLatin1(bytes);
    }
};

bool hasGeometry(const VectorData& data) {
    return std::any_of(data.features.cbegin(), data.features.cend(), [](const Feature& f){return present(f.geom);});
}

VectorData readWkt(const QString& path,const QString& crs) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) problem(file.errorString());
    VectorData data;
    data.crs=crs;
    int line=0;
    while (!file.atEnd()) {
        ++line;
        progress();
        auto bytes=file.readLine().trimmed();
        if (bytes.startsWith("\xef\xbb\xbf")) bytes.remove(0,3);
        if (bytes.isEmpty() || bytes.toUpper()=="WKT") continue;
        OGRGeometry* raw=nullptr;
        if (OGRGeometryFactory::createFromWkt(bytes.constData(),nullptr,&raw)!=OGRERR_NONE || !raw)
            problem(QString("第 %1 行无法解析。WKT 文本应每行一个几何对象。").arg(line));
        data.features.append(Feature{owned(raw),{},line});
    }
    if (!hasGeometry(data)) problem("WKT 文件没有可用几何。");
    data.geometryType=inferredGeometry(data);
    return data;
}
}

QString detectEncoding(const QString& path) {
    const auto ext=QFileInfo(path).suffix().toLower();
    if (ext=="shp" || ext=="dbf") {
        QFile cpg(sibling(path,"cpg"));
        if (cpg.open(QIODevice::ReadOnly)) {
            auto name=QString::fromUtf8(cpg.read(256)).trimmed().toUpper();
            name.remove(QChar(0xfeff));
            if (name=="65001" || name=="UTF8") return "UTF-8";
            if (name=="936" || name=="CP936" || name=="GBK" || name=="GB2312") return "GB18030";
            if (!name.isEmpty()) return name;
        }
        QFile dbf(sibling(path,"dbf"));
        if (dbf.open(QIODevice::ReadOnly)) {
            auto h=dbf.read(32);
            if (h.size()==32) {
                const auto offset=qFromLittleEndian<quint16>(h.constData()+8);
                const auto ldid=static_cast<unsigned char>(h.at(29));
                if (ldid==0x7a || ldid==0x4d) return "GB18030";
                if (offset>=32 && dbf.seek(offset)) {
                    auto chunk=dbf.read(1024*1024);
                    if (likelyUtf8(chunk)) return "UTF-8";
                    if (ldid && ldid!=0x57) return {};
                    return "GB18030";
                }
            }
        }
    } else if (ext=="csv" || ext=="tsv") {
        QFile table(path);
        if (table.open(QIODevice::ReadOnly)) {
            auto raw=table.read(1024*1024);
            if(raw.startsWith("\xff\xfe")||raw.startsWith("\xfe\xff"))return "UTF-16";
            return likelyUtf8(raw)?"UTF-8":"GB18030";
        }
    }
    return {};
}

QStringList vectorLayers(const QString& path) {
    auto ds=open(path);
    QStringList names;
    for(int i=0;i<ds->GetLayerCount();++i)
        if (auto* layer=ds->GetLayer(i)) names << QString::fromUtf8(layer->GetName());
    return names;
}

VectorData tableRows(const QString& path,const TableRead& rules,int limit) {
    if(!isTable(path))problem("仅支持 CSV、TSV、XLSX 和 ODS 表格。");
    auto ext=QFileInfo(path).suffix().toLower();auto input=path;
    CPLStringList options;
    std::unique_ptr<QTemporaryDir> temp;
    if(ext=="csv" || ext=="tsv") {
        temp=std::make_unique<QTemporaryDir>();
        input=utf8Table(path,rules.encoding.isEmpty()?detectEncoding(path):rules.encoding,*temp);
        options.SetNameValue("SEPARATOR",rules.delimiter.toUtf8());
        options.SetNameValue("HEADERS",rules.header?"YES":"NO");
        options.SetNameValue("KEEP_GEOM_COLUMNS","YES");
        options.SetNameValue("AUTODETECT_TYPE","NO");
        options.SetNameValue("EMPTY_STRING_AS_NULL","YES");
    }else {
        options.SetNameValue("HEADERS",rules.header?"FORCE":"DISABLE");
        options.SetNameValue("FIELD_TYPES","STRING");
    }
    auto ds=open(input,options);
    auto* table=rules.sheet.isEmpty()?ds->GetLayer(0):ds->GetLayerByName(rules.sheet.toUtf8());
    if(!table)problem("不存在此工作表。");
    const auto* schema=table->GetLayerDefn();
    VectorData rows;
    if(const auto* sr=table->GetSpatialRef();sr&&!sr->IsEmpty()&&(sr->IsProjected()||sr->IsGeographic()))
        rows.crs=asWkt(*sr);
    if(rows.crs.isEmpty()&&(ext=="csv"||ext=="tsv")) {
        QFile prj(sibling(path,"prj"));
        if(prj.size()>0&&prj.size()<1024*1024&&prj.open(QIODevice::ReadOnly)){
            OGRSpatialReference sr;
            if(sr.importFromWkt(prj.readAll().constData())==OGRERR_NONE&&(sr.IsProjected()||sr.IsGeographic())){
                sr.AutoIdentifyEPSG();
                rows.crs=asWkt(sr);
            }
        }
    }
    int n=schema->GetFieldCount();
    if(n==0)problem("没有找到可用列。请检查表头和分隔符。");
    for(int i=0;i<n;++i) {
        auto title=QString::fromUtf8(schema->GetFieldDefn(i)->GetNameRef()).trimmed();
        title.remove(QChar(0xfeff));
        if(title.isEmpty())title=QString("列%1").arg(i+1);
        auto type=rules.readSchema?schema->GetFieldDefn(i)->GetType():OFTString;
        if(!supportedFieldType(type))type=OFTString;
        rows.fields.append({uniqueField(rows.fields,title),type});
    }
    CPLErrorReset();
    LayerBudget budget;
    while(OGRFeatureUniquePtr f{table->GetNextFeature()}) {
        if(rows.features.size()%512==0)progress(-1,"读取表格数据");
        Feature row;row.fid=rows.features.size()+1;row.values.reserve(n);
        for(int i=0;i<n;++i) {
            if(!f->IsFieldSetAndNotNull(i))row.values<<QVariant();
            else if(rows.fields[i].type!=OFTString)row.values.append(valueOf(*f,i,rows.fields[i]));
            else {
                auto raw=QByteArray(f->GetFieldAsString(i));
                if(!raw.isValidUtf8())problem("表格文字编码不匹配，请切换字符编码后重试。");
                row.values<<QString::fromUtf8(raw);
            }
        }
        budget.add(row);
        rows.features.append(std::move(row));
        if(limit>0 && rows.features.size()>=limit)break;
    }
    if(CPLGetLastErrorType()>=CE_Failure)problem("读取表格失败。请检查文件或字符编码。",true);
    return rows;
}

VectorData readVector(const QString& path,const ReadOptions& options) {
    const auto ext=QFileInfo(path).suffix().toLower();
    if (ext=="wkt" || ext=="txt") return readWkt(path,options.crs);
    const auto encoding=options.encoding.isEmpty() ? detectEncoding(path) : options.encoding;
    CPLStringList opts;
    QString input=path;
    std::unique_ptr<QTemporaryDir> tmp;
    if ((ext=="shp" || ext=="dbf") && !encoding.isEmpty())
        opts.SetNameValue("ENCODING",encoding.toUtf8());
    if (ext=="csv" || ext=="tsv") {
        tmp=std::make_unique<QTemporaryDir>();
        input=utf8Table(path,encoding,*tmp);
        opts.SetNameValue("AUTODETECT_TYPE","YES");
        opts.SetNameValue("AUTODETECT_SIZE_LIMIT","0");
        opts.SetNameValue("EMPTY_STRING_AS_NULL","YES");
        opts.SetNameValue("KEEP_GEOM_COLUMNS","NO");
        opts.SetNameValue("GEOM_POSSIBLE_NAMES","WKT,wkt,geometry,geom,geom_wkt");
        opts.SetNameValue("X_POSSIBLE_NAMES",options.x.isEmpty()?"x,X,lon,longitude,lng,经度":options.x.toUtf8().constData());
        opts.SetNameValue("Y_POSSIBLE_NAMES",options.y.isEmpty()?"y,Y,lat,latitude,纬度":options.y.toUtf8().constData());
    }
    auto ds=open(input,opts);
    auto* layer=options.layer.isEmpty() ? ds->GetLayer(0) : ds->GetLayerByName(options.layer.toUtf8());
    if (!layer) problem("找不到指定的子图层。");
    auto* def=layer->GetLayerDefn();
    VectorData data;
    data.geometryType=layer->GetGeomType();
    if (const auto* sr=layer->GetSpatialRef(); sr && !sr->IsEmpty() && (sr->IsProjected()||sr->IsGeographic()))
        data.crs=asWkt(*sr);
    if (!options.crs.isEmpty()) data.crs=asWkt(parseCrs(options.crs));
    for (int i=0;i<def->GetFieldCount();++i) {
        auto* f=def->GetFieldDefn(i);
        Field field{QString::fromUtf8(f->GetNameRef()), f->GetType(), f->GetWidth(), f->GetPrecision(), f->GetSubType()};
        if (field.type==OFTIntegerList || field.type==OFTInteger64List || field.type==OFTRealList ||
            field.type==OFTStringList || field.type==OFTWideStringList) {
            field.type=OFTString;
            field.subtype=OFSTNone;
        }
        data.fields.append(field);
    }
    DbfCheck dbf;
    if (ext=="shp"||ext=="dbf") {
        dbf.inspect(path,data);
        if (!dbf.uncertain.isEmpty()) {
            CPLStringList ignored;
            for (int field:dbf.uncertain.keys()) ignored.AddString(data.fields[field].name.toUtf8());
            layer->SetIgnoredFields(ignored.List());
        }
    }
    LayerBudget budget;
    const auto estimate=layer->GetFeatureCount(FALSE);
    if (estimate>0) data.features.reserve(std::min<GIntBig>(estimate,200000));
    CPLErrorReset();
    while (OGRFeatureUniquePtr f{layer->GetNextFeature()}) {
        if (data.features.size()%512==0)
            progress(estimate>0 ? double(data.features.size())/estimate : -1,"读取矢量要素");
        Feature item;
        item.fid=f->GetFID();
        if (auto* raw=f->StealGeometry()) {
            item.geom=owned(raw);
            validateCoordinates(item.geom);
            if (present(item.geom)) boundsOf(item.geom);
        }
        item.values.reserve(data.fields.size());
        for (int i=0;i<data.fields.size();++i) {
            if (dbf.uncertain.contains(i)) item.values.append(dbf.raw(item.fid,i));
            else item.values.append(valueOf(*f,i,data.fields[i]));
        }
        budget.add(item);
        data.features.append(std::move(item));
    }
    if (CPLGetLastErrorType() >= CE_Failure) problem("读取要素失败，未载入不完整的图层。",true);
    if (!data.features.isEmpty() && !hasGeometry(data))
        problem("没有找到可定位的几何。表格需要 WKT 列或 X、Y（经度、纬度）两列。");
    if (data.geometryType==wkbUnknown || data.geometryType==wkbNone) data.geometryType=inferredGeometry(data);
    return data;
}


OGRwkbGeometryType inferredGeometry(const VectorData& data) {
    OGRwkbGeometryType unified=wkbUnknown;
    for (const auto& f:data.features) {
        if (!present(f.geom)) continue;
        auto type=f.geom->getGeometryType();
        if (unified==wkbUnknown) { unified=type; continue; }
        if (type==unified) continue;
        const auto a=wkbFlatten(unified), b=wkbFlatten(type);
        if (a!=b && OGR_GT_GetCollection(a)!=b && OGR_GT_GetCollection(b)!=a) return wkbUnknown;
        if (a!=b && OGR_GT_GetCollection(a)==b) unified=type;
        if (wkbHasZ(type)) unified=wkbSetZ(unified);
        if (wkbHasM(type)) unified=wkbSetM(unified);
    }
    if (unified==wkbUnknown && data.features.isEmpty()) return data.geometryType;
    return unified;
}

} // namespace mygis
