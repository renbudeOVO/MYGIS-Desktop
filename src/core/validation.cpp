#include "core/validation.h"
#include "core/context.h"
#include "core/geo.h"
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <cpl_http.h>
#include <cpl_string.h>
#include <cpl_vsi.h>
#include <gdal_priv.h>
#include <algorithm>
#include <cmath>
#ifdef _WIN32
#include <windows.h>
#endif

namespace mygis {
namespace {
CPLHTTPResult* localOnly(const char*,CSLConstList options,GDALProgressFunc,void*,CPLHTTPFetchWriteFunc,void*,void*) {
    auto* result=static_cast<CPLHTTPResult*>(CPLCalloc(1,sizeof(CPLHTTPResult)));
    if(!CSLFetchNameValue(options,"CLOSE_PERSISTENT")){
        result->nStatus=1;
        result->pszErrBuf=CPLStrdup("MYGIS opens local datasets only.");
    }
    return result;
}
class CoordinateCheck final:public OGRDefaultConstGeometryVisitor {
public:
    bool valid=true;
    void visit(const OGRPoint* point)override{
        if(!point||point->IsEmpty())return;
        if(!std::isfinite(point->getX())||!std::isfinite(point->getY()))valid=false;
    }
};
}
void constrainReaders(){
    // These changes affect this application's GDAL driver manager only.
    CPLHTTPSetFetchCallback(localOnly,nullptr);
    auto** list=VSIGetFileSystemsPrefixes();
    for(int i=0;list&&list[i];++i){
        QByteArray prefix=list[i];
        for(auto remote:{"/vsicurl","/vsis3","/vsiaz","/vsiadls","/vsigs","/vsioss","/vsiswift",
                         "/vsihdfs","/vsiwebhdfs","/vsistdin","/vsistdout"}){
            if(prefix.startsWith(remote)){VSIRemovePluginHandler(list[i]);break;}
        }
    }
    CSLDestroy(list);
    auto* mgr=GetGDALDriverManager();
    QStringList skipped;
    for(auto driver:{"HTTP","WMS","WCS","WMTS","WFS","OAPIF","OGCAPI","GTI","PLMOSAIC","DAAS",
                     "PostgreSQL","PostGISRaster","MSSQLSpatial","MySQL","ODBC","DODS","AmigoCloud",
                     "CARTO","CSW","Elasticsearch","NGW","EEDA","EEDAI","ADBC","OGR_VRT","STACIT",
                     "STACTA","TileDB","RDA","GFT","MongoDBv3",
                     "PLSCENES","SENTINEL2_CLOUD","HANA","OCI","GEE","JPIPKAK","OData"})
        if(mgr->GetDriverByName(driver))skipped<<driver;
    if(!skipped.isEmpty()){
        CPLSetConfigOption("GDAL_SKIP",skipped.join(',').toUtf8());
        mgr->AutoSkipDrivers();
    }
}
void requireLocalFileName(const QString& input) {
    const auto path=QDir::fromNativeSeparators(input);
    if(path.isEmpty()||path.size()>32767||path.contains(QChar::Null)||
       path.contains('\n')||path.contains('\r')||path.startsWith("//")||
       path.startsWith("/vsi",Qt::CaseInsensitive))
        problem("请先把数据和配套文件复制到本机，再选择本地文件。");
#ifdef _WIN32
    int pos=path.indexOf(':');
    if(pos>=0&&(pos!=1||!path[0].isLetter()||path.size()<3||path[2]!='/'||path.indexOf(':',2)>=0))
        problem("请使用本地磁盘路径，不支持网址、虚拟文件系统或连接字符串。");
    static const QRegularExpression reserved(
        R"re((?:^|/)(?:CON|CONIN\$|CONOUT\$|PRN|AUX|NUL|COM[0-9¹²³]|LPT[0-9¹²³]) *(?:\.|/|$))re",
        QRegularExpression::CaseInsensitiveOption);
    if(reserved.match(path).hasMatch())problem("此路径包含系统保留的设备名。请使用常规文件名。");
#endif
}
void validateCoordinates(const Geometry& geometry) {
    if(!present(geometry))return;
    CoordinateCheck checks;
    static_cast<const OGRGeometry*>(geometry.get())->accept(&checks);
    if(!checks.valid)problem("要素的坐标含有非有限数值，未载入不完整的几何。");
}
bool supportedFieldType(int type){
    switch(type){
    case OFTString:case OFTWideString:case OFTDate:case OFTDateTime:
    case OFTTime:case OFTBinary:case OFTInteger:case OFTInteger64:case OFTReal:return true;
    default:return false;
    }
}
void validateField(const Field& f){
    if(!supportedFieldType(f.type)||f.name.isEmpty()||f.name.size()>4096||f.name.contains(QChar::Null)||
       f.width<0||f.precision<0||int(f.subtype)<0||int(f.subtype)>OFSTMaxSubType)
        problem("属性字段定义无效，请检查名称、字段类型和宽度。");
}
LayerBudget::LayerBudget(){
    remaining=2LL*1024*1024*1024;
#ifdef _WIN32
    MEMORYSTATUSEX status{};status.dwLength=sizeof(status);
    if(GlobalMemoryStatusEx(&status))
        remaining=std::clamp(qint64(status.ullAvailPhys/2),128LL*1024*1024,4LL*1024*1024*1024);
#endif
}
void LayerBudget::add(const Feature& f){
    remaining-=sizeof(Feature)+64+f.values.size()*sizeof(QVariant);
    if(f.geom)remaining-=qint64(f.geom->WkbSize())+96;
    for(const auto& v:f.values){
        if(v.typeId()==QMetaType::QString)remaining-=v.toString().size()*2+32;
        else if(v.typeId()==QMetaType::QByteArray)remaining-=v.toByteArray().size()+32;
    }
    if(remaining<0)problem("此矢量图层需要过多内存。请关闭其他大型工程，或按区域、字段拆分后再加载。");
}
}
