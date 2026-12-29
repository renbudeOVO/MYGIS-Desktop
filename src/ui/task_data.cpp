#include "ui/task_data.h"
#include "core/model.h"
#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>

namespace mygis {
namespace {
enum Kind { Other, Point, Line, Area, Raster };
Kind kindOf(const Layer& l) {
    if(l.raster)return Raster;
    switch(wkbFlatten(l.data.geometryType)){
    case wkbPoint:case wkbMultiPoint:return Point;
    case wkbLineString:case wkbMultiLineString:return Line;
    case wkbPolygon:case wkbMultiPolygon:return Area;
    default:return Other;
    }
}
bool contains(const QString& s,const QString& regex){
    return s.contains(QRegularExpression(regex,QRegularExpression::CaseInsensitiveOption));
}
QString metadata(const Layer& l) {
    return l.name+" "+l.image.bandNames.mid(0,64).join(" ");
}
bool derivedHeight(const QString& s){
    static const QRegularExpression rx("坡度|坡向|阴影|晕渲|hill[ _-]?shade|slope|aspect|彩色地形|指数|ndvi|ndwi|savi|地表温度|温度图|土地利用|地表覆盖",
                                       QRegularExpression::CaseInsensitiveOption);
    return rx.match(s).hasMatch();
}
bool namesHeight(const QString& s){
    // "demo.tif" and "modern" must not match DEM.
    static const QRegularExpression rx("高程|海拔|地表高度|(?:^|[^a-z])(?:dem|dsm|dtm|srtm|hgt)(?:[^a-z]|$)|elevat|height|altitude",
                                       QRegularExpression::CaseInsensitiveOption);
    return rx.match(s).hasMatch();
}
QString heightSource(const Layer& l){
    return l.name+" "+QFileInfo(l.image.path).fileName();
}
bool colorBand(const QString& s){
    static const QRegularExpression rx("红光|绿光|蓝光|红外|透明通道|(?:^|[^a-z])(?:red|green|blue|alpha|nir|swir|rgb)(?:[^a-z]|$)",
                                       QRegularExpression::CaseInsensitiveOption);
    return rx.match(s).hasMatch();
}
}
QString dataKind(const Layer& l){
    switch(kindOf(l)){
    case Raster:return QString("栅格 · %1 波段").arg(l.image.bands);
    case Point:return "点图层";
    case Line:return "线图层";
    case Area:return "面图层";
    default:return "矢量图层";
    }
}
int elevationBand(const Layer& l){
    if(!l.raster||l.image.bands<1||l.image.categorical)return 0;
    const auto source=heightSource(l);
    if(l.image.bands==1&&derivedHeight(source)&&l.rasterStyle.mode!="relief")return 0;
    const int end=std::min(l.image.bands,int(l.image.bandNames.size()));
    for(int i=0;i<end;++i){
        const auto& name=l.image.bandNames.at(i);
        if(namesHeight(name)&&!derivedHeight(name)&&!colorBand(name))return i+1;
    }
    if(l.image.bands!=1)return 0;
    const auto band=l.image.bandNames.value(0);
    if(derivedHeight(band)||colorBand(band))return 0;
    return namesHeight(source)?1:0;
}
QString heightCaution(const Layer& l,int band){
    if(l.image.categorical)return "分类编号通常不代表高度。";
    const auto name=l.image.bandNames.value(band-1);
    if(derivedHeight(name)||(l.image.bands==1&&derivedHeight(heightSource(l))&&l.rasterStyle.mode!="relief"))
        return "当前数据可能是坡度、阴影或指数等派生值。";
    if(colorBand(name))return "该波段看起来是颜色、红外或透明通道。";
    if(band>0&&band==elevationBand(l))return {};
    if(l.image.bands>1&&!namesHeight(name))return "多波段影像中未识别出所选波段的高程信息。";
    if(l.image.type=="Byte")return "8 位图像常用来记录亮度或分类编号。";
    return {};
}
bool elevationHint(const Layer& l){
    return elevationBand(l)>0;
}
bool infraredHint(const Layer& l){
    return l.raster&&l.image.bands>0&&!l.image.categorical&&
           contains(metadata(l),"近红外|near[ _-]?infrared|(?:^|[^a-z])nir(?:$|[^a-z])");
}
bool roadsHint(const Layer& l) {
    return kindOf(l)==Line&&contains(l.name,"道路|街道|路网|公路|路段|街巷|road|street|highway");
}
QVector<TaskInput> taskInputs(const MapState& map,const QString& task){
    QVector<TaskInput> out;
    auto best=[&](QString id,QString label,QString missing,auto score){
        TaskInput row{id,label,{},missing,{},false};
        int most=-1;
        for(const auto& layer:map.layers) {
            int s=score(layer);
            if(s<0)continue;
            s+=(layer.id==map.active?3:0)+(layer.shown()?1:0);
            if(s<=most)continue;
            most=s;row.layer=layer.id;row.name=layer.name;
            row.hint=layer.shown()?"":QStringLiteral("当前隐藏，分析时仍可选用。");
            row.caution=false;
        }
        out<<row;
    };
    auto check=[&](const QString& warning){
        auto& row=out.last();
        if(!row.layer.isNull()){row.hint=warning+row.hint;row.caution=true;}
    };
    auto active=[&](const Layer& l){return l.id==map.active?8:0;};
    auto rowLayer=[&]()->const Layer*{
        for(const auto& l:map.layers)if(l.id==out.last().layer)return &l;
        return nullptr;
    };
    if(task=="near"||task=="count"){
        best("point","设施点","添加车站、学校等点图层",[](const Layer& l){
            return kindOf(l)!=Point?-1:contains(l.name,"站点|设施|车站|学校|医院|门店|公交|stop|school|shop")?8:0;
        });
        best("area","分区面","添加地块或行政区面图层",[](const Layer& l){
            return kindOf(l)!=Area?-1:contains(l.name,"区划|街区|行政|地块|街道|县界|区界|parcel|district")?8:0;
        });
    } else if(task=="route"){
        best("network","道路线","添加相互连通的道路中心线",[](const Layer& l){
            if(kindOf(l)!=Line||contains(l.name,"等高线|等值线|岸线|河流|contour"))return -1;
            return roadsHint(l)?12:0;
        });
        if(auto* l=rowLayer();l&&!roadsHint(*l))check("请确认这条线是可通行的路网。");
    } else if(task=="clip"){
        best("boundary","边界面","按面裁剪需要行政区或其他边界面",[](const Layer& l){
            return kindOf(l)!=Area?-1:contains(l.name,"区划|行政|县|市界|边界|区界|地块|范围|bound|district")?10:0;
        });
        const auto boundary=out.last().layer;
        best("target","待裁剪","再添加一份待裁剪的矢量或影像",[&](const Layer& l){
            return l.id==boundary?-1:active(l);
        });
    } else if(task=="terrain"){
        best("elevation","高程","添加带真实高度的 DEM 栅格",[](const Layer& l){
            if(!l.raster||l.image.categorical||!l.image.georeferenced||l.crs().isEmpty())return -1;
            return elevationHint(l)?16:heightCaution(l,1).isEmpty()&&l.image.bands==1?0:-1;
        });
        if(auto* l=rowLayer();l&&!elevationHint(*l))check("找到单波段栅格，请核实像元是高程。");
    } else if(task=="satellite"){
        best("nir","多光谱","需红光、绿光和近红外，普通照片不适用",[](const Layer& l){
            if(!l.raster||l.image.bands<2||l.image.categorical||!l.image.georeferenced||l.crs().isEmpty())return -1;
            return infraredHint(l)?15:l.image.bands>=4?0:-1;
        });
        if(auto* l=rowLayer();l&&!infraredHint(*l))check("未识别近红外。请核对波段，透明通道不能用作近红外。");
    } else if(task=="align"){
        best("source","待检查","添加需要定位的数据",active);
        if(auto* l=rowLayer();l&&(l->crs().isEmpty()||(l->raster&&!l->image.georeferenced)))
            check("坐标信息不完整，需核对源坐标或配准。");
        const auto source=out.last().layer;
        best("reference","参照层","可添加一层位置可靠的数据作对照",[&](const Layer& l){
            return l.id!=source&&!l.crs().isEmpty()&&(!l.raster||l.image.georeferenced)?0:-1;
        });
    } else if(task=="design"){
        best("visible","可见图层","先添加数据或勾选要显示的图层",[&](const Layer& l){
            return l.shown()&&l.opacity>0?active(l):-1;
        });
    } else if(task=="convert"){
        best("raster","原始影像","请添加需要转换格式的影像",[&](const Layer& l){return l.raster?active(l):-1;});
    }
    return out;
}
} // namespace mygis
