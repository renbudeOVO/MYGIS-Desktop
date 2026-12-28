#include "analysis/registration.h"
#include "analysis/raster_internal.h"
#include "core/geo.h"
#include "core/output.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

namespace mygis {
namespace {
using namespace raster_detail;
constexpr int limit=512;
bool finitePoint(QPointF point) {
    return std::isfinite(point.x())&&std::isfinite(point.y());
}
double norm(QPointF p){return std::hypot(p.x(),p.y());}
bool validGeo(QPointF p) {
    return std::abs(p.x())<=180.00000001 && std::abs(p.y())<=90.00000001;
}
void validate(const Registration& input){
    if(input.size.isEmpty())problem("影像尺寸无效。");
    if(input.points.isEmpty()||input.points.size()>limit)
        problem(QString("请提供 1 至 %1 组同名点。").arg(limit));
    auto geographic=parseCrs(input.crs).IsGeographic();
    for(int i=0;i<input.points.size();++i){
        const auto& a=input.points[i];
        auto p=a.pixel;
        if(!finitePoint(p)||p.x()<0||p.y()<0||p.x()>input.size.width()||p.y()>input.size.height())
            problem(QString("第 %1 个点超出了影像范围。左上外角为 (0,0)，向右、向下递增。").arg(i+1));
        if(!finitePoint(a.target)||norm(a.target)>1e13)
            problem(QString("第 %1 个点的坐标无效。").arg(i+1));
        if(geographic&&!validGeo(a.target))
            problem(QString("第 %1 个点超出经纬度范围。请按经度、纬度顺序填写十进制度。").arg(i+1));
        for(int j=0;j<i;++j) {
            const auto& b=input.points[j];
            if(norm(p-b.pixel)<1e-6||a.target==b.target)
                problem(QString("第 %1 与第 %2 个点位置重复。请用独立位置验证精度。").arg(i+1).arg(j+1));
        }
    }
}
QByteArray encode(const Registration& input,const AffineFit* fit=nullptr) {
    QJsonObject doc{{"format","MYGIS control points"},{"version",1},
        {"width",input.size.width()},{"height",input.size.height()},
        {"crs",asWkt(parseCrs(input.crs))},{"pixelOrigin","top-left corner"}};
    QJsonArray points;
    for(int i=0;i<input.points.size();++i) {
        const auto& pt=input.points[i];
        QJsonObject point{{"column",pt.pixel.x()},{"row",pt.pixel.y()},
            {"x",pt.target.x()},{"y",pt.target.y()},{"check",pt.check}};
        if(fit)point["errorPixels"]=fit->residuals[i];
        points.append(point);
    }
    doc["points"]=points;
    if(fit) {
        doc["rmsePixels"]=fit->rmse;
        if(fit->checks)doc["checkRmsePixels"]=fit->checkRmse;
        QJsonArray gt;
        for(double v:fit->transform)gt.append(v);
        doc["geoTransform"]=gt;
        doc["warnings"]=QJsonArray::fromStringList(fit->warnings);
    }
    return QJsonDocument(doc).toJson();
}
void writePoints(const QString& path,const QByteArray& bytes){
    QFile file(path);
    if(!file.open(QIODevice::WriteOnly|QIODevice::NewOnly)||file.write(bytes)!=bytes.size()||!file.flush())
        problem("无法保存控制点文件，请检查写入权限与同名文件。");
    file.close();
}
} // namespace

QPointF AffineFit::map(QPointF p) const{
    const auto& g=transform;
    return {g[0]+p.x()*g[1]+p.y()*g[2],g[3]+p.x()*g[4]+p.y()*g[5]};
}
QString AffineFit::summary() const {
    auto value=[](double x){return x>=1000?QString::number(x,'g',5):QString::number(x,'f',3);};
    QString s=QString("%1 个控制点   ·   拟合均方根误差 %2 像素").arg(controls).arg(value(rmse));
    if(checks)s+=QString("   ·   %1 个检查点，均方根误差 %2 像素").arg(checks).arg(value(checkRmse));
    else s+="   ·   未独立验准";
    return s;
}

AffineFit fitRegistration(const Registration& input) {
    validate(input);
    AffineFit fit;
    QPointF origin,center;
    for(const auto& point:input.points) {
        if(point.check){++fit.checks;continue;}
        ++fit.controls;
        origin+=point.pixel;center+=point.target;
    }
    if(fit.controls<3)problem("至少需要 3 个不在同一直线上的控制点，检查点不参与拟合。");
    origin/=fit.controls;center/=fit.controls;
    // Remove the intercept by centring. Orthogonalise the shorter column
    // against the longer one before projecting X and Y on this basis.
    double xx=0,xy=0,yy=0;
    for(const auto& point:input.points)if(!point.check) {
        auto p=point.pixel-origin;
        xx+=p.x()*p.x(); yy+=p.y()*p.y(); xy+=p.x()*p.y();
    }
    const bool swap=yy>xx;
    if(swap)std::swap(xx,yy);
    if(!(xx>0))problem("请使用不同的控制点。");
    double projection=xy/xx;
    QPointF a,b;
    double zz=0;
    for(const auto& point:input.points)if(!point.check) {
        auto p=point.pixel-origin;
        double first=swap?p.y():p.x();
        double z=(swap?p.x():p.y())-first*projection;
        a+=first*(point.target-center);b+=z*(point.target-center);
        zz+=z*z;
    }
    double largest=(xx+yy+std::hypot(xx-yy,2*xy))*.5;
    // Singular value ratio of the centred control design. Narrow triangles
    // can fit exactly but are unsafe for extrapolation across a whole sheet.
    if(std::sqrt(xx*zz)<largest*.003)
        problem("控制点共线或接近共线。请在影像另一侧选点，让点位形成较大的三角形。");
    if(std::sqrt(xx*zz)/(double(fit.controls)*input.size.width()*input.size.height())<.01)
        fit.warnings<<"控制点覆盖范围偏小，远处可能错位。请在四角和内部均匀取点。";
    b/=zz;a=a/xx-b*projection;
    if(swap)std::swap(a,b);
    auto offset=center-origin.x()*a-origin.y()*b;
    fit.transform={offset.x(),a.x(),b.x(),offset.y(),a.y(),b.y()};
    const double det=a.x()*b.y()-a.y()*b.x();
    double inverse[6]{};
    if(!finitePoint(a)||!finitePoint(b)||!finitePoint(offset)||
       std::abs(det)<=1e-8*std::max(QPointF::dotProduct(a,a),QPointF::dotProduct(b,b))||
       !GDALInvGeoTransform(fit.transform.data(),inverse))
        problem("目标点共线或变换退化。请核对每个点的 X、Y 坐标。");
    fit.reflected=det>0;
    if(fit.reflected)fit.warnings<<"结果为镜像。请检查列、行方向和经纬度顺序。";
    if(parseCrs(input.crs).IsGeographic()) {
        for(int x:{0,input.size.width()})for(int y:{0,input.size.height()})
            if(!validGeo(fit.map({double(x),double(y)})))
                problem("影像边缘超出了经纬度范围。请核对控制点或改用适合本地的投影坐标系。");
    }
    for(const auto& point:input.points) {
        auto v=fit.map(point.pixel)-point.target;
        double error=std::hypot(inverse[1]*v.x()+inverse[2]*v.y(),inverse[4]*v.x()+inverse[5]*v.y());
        if(!std::isfinite(error))problem("配准解不稳定。请检查输入的点位和坐标。");
        fit.residuals<<error;
        fit.maximum=std::max(fit.maximum,error);
        (point.check?fit.checkRmse:fit.rmse)+=error*error;
    }
    fit.rmse=std::sqrt(fit.rmse/fit.controls);
    if(fit.checks)fit.checkRmse=std::sqrt(fit.checkRmse/fit.checks);
    if(fit.controls==3)fit.warnings<<"仅有三个控制点，拟合残差接近零不能证明配准准确。";
    if(fit.maximum>2)fit.warnings<<"有点位的偏差超过 2 像素。请检查表内高亮项。";
    return fit;
}
void saveRegistration(const Registration& input,const QString& path) {
    validate(input);
    NewDataset file(path);
    writePoints(file.path(),encode(input));file.commit();
}
Registration readRegistration(const QString& path,QSize expected) {
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)||file.size()>1024*1024)problem("无法读取控制点文件，文件上限为 1 MB。");
    auto doc=QJsonDocument::fromJson(file.readAll()).object();
    if(doc["format"].toString()!="MYGIS control points"||doc["version"].toInt()!=1||
        doc["pixelOrigin"].toString()!="top-left corner")
        problem("控制点文件格式无效。请选择 MYGIS 导出的控制点 JSON。");
    Registration result{{doc["width"].toInt(),doc["height"].toInt()},doc["crs"].toString(),{}};
    if(result.size!=expected)problem("控制点所用的影像尺寸与当前文件不同，请选择匹配的文件。");
    auto points=doc.value("points").toArray();
    if(points.size()>limit)problem("控制点数量超出限制。");
    for(auto row:points) {
        auto p=row.toObject();
        if(!p["check"].isBool())problem("控制点缺少用途信息。");
        result.points.append({{p["column"].toDouble(missing),p["row"].toDouble(missing)},
                              {p["x"].toDouble(missing),p["y"].toDouble(missing)},p["check"].toBool()});
    }
    validate(result);return result;
}
AffineFit registerImage(const RasterInfo& image,const Registration& input,const QString& output) {
    using namespace raster_detail;
    if(!QStringList{"tif","tiff"}.contains(QFileInfo(output).suffix().toLower()))
        problem("输出文件请使用 .tif 或 .tiff 扩展名。");
    if(input.size!=QSize(image.width,image.height))problem("图像大小与控制点记录不一致。");
    if(image.type=="混合"||image.locationArray)problem("请先将定位数组或混合波段转换为单一类型的栅格。");
    auto fit=fitRegistration(input);
    auto sr=parseCrs(input.crs);
    QStringList args{"-of","GTiff","-co","TILED=YES","-co","COMPRESS=DEFLATE","-co","BIGTIFF=IF_SAFER",
                     "-nogcp","-a_srs",asWkt(sr),"-a_gt"};
    for(auto c:fit.transform)args<<number(c);
    NewDataset destination(output);
    const auto file=QFileInfo(output);
    const auto base=file.absoluteDir().filePath(file.completeBaseName());
    for(const auto& other:QStringList{base+".tfw",base+".wld",output+"w",output+".aux.xml",
            output+".msk",output+".ovr",output+".points.json"}){
        if(QFileInfo::exists(other))
            problem("目标位置有同名的定位文件或其他配套文件。为防止混用旧数据，请换名保存。\n"+other);
    }
    progress(.03,"写入新坐标和原始像元");
    {
        RasterInput source(image);
        auto ds=translate(*source,destination.path(),args);
        for(auto name:{"RPC","GEOLOCATION"})
            if(ds->GetMetadata(name))check(ds->SetMetadata(nullptr,name),"无法清除旧定位参数。");
        check(ds->Close(),"配准文件写入不完整。");
    }
    auto saved=readRaster(destination.path());
    progress(.8,"复核栅格空间范围与原始像元");
    if(!sameCrs(saved.crs,input.crs)||!saved.georeferenced||saved.transform.size()!=6)
        problem("配准文件的坐标系回读不一致。");
    for(int i=0;i<6;++i)if(std::abs(saved.transform[i]-fit.transform[i])>1e-11*std::max(1.,std::abs(fit.transform[i])))
        problem("配准文件的仿射参数回读不一致。");
    verifySamples(image,saved);
    writePoints(destination.path()+".points.json",encode(input,&fit));
    destination.commit();
    return fit;
}
} // namespace mygis
