#include "map/layout_template.h"
#include "core/context.h"
#include "core/output.h"
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

namespace mygis {
namespace {
// Never pass through project JSON. Pick the fields that describe the paper,
// then remap only known part names to avoid carrying layer or text identities.
const QStringList keys{
    "paper","portrait","preset","legend","scale","north","labels","coordinates","neatline",
    "theme","inset","locator","ratio","columns","grid","northStyle","scaleStyle","legendSize",
    "legendOpacity","legendGap","accent","paperColor","ink","legendColor","counts","wideRamp"
};
const QStringList common{"map","title","subtitle","note","byline","crs","scale","north","inset","legend"};
QString slot(int index){return "text-"+QString::number(index+1);}
void putPart(Layout& target,const Layout& style,const QString& from,const QString& to){
    if(style.positions.contains(from))target.positions[to]=containPart(to,style.positions.value(from),target);
    if(style.fonts.contains(from)){
        auto format=style.fonts.value(from);
        // Installed typeface names only. Do not preserve arbitrary strings
        // resembling external font files, URLs or paths.
        static const QRegularExpression family(R"(^[\p{L}\p{M}\p{N} ._()-]{1,80}$)");
        if(!family.match(format.family).hasMatch()||format.family.contains(".."))format.family="Microsoft YaHei UI";
        target.fonts[to]=format;
    }
    if(!partVisible(style,from))showPart(target,to,false);
}
QJsonObject fieldsOf(const QJsonObject& json){
    QJsonObject out;
    for(const auto& key:keys)if(json.contains(key))out[key]=json.value(key);
    return out;
}
void checkName(const QString& path){
    if(QFileInfo(path).suffix().compare("mylayout",Qt::CaseInsensitive))
        problem("请选择扩展名为 .mylayout 的版式模板。");
}
}
QJsonObject makeLayoutTemplate(const Layout& layout){
    if(layout.plain)problem("请先选择 PDF、排版图片或 SVG，再另存版式。");
    const auto style=readLayout(fieldsOf(layoutJson(layout)));
    auto clean=style;
    for(const auto& key:common)putPart(clean,layout,key,key);
    if(layout.notes.size()>40)problem("模板最多支持 40 个文本框。");
    for(int i=0;i<layout.notes.size();++i)
        putPart(clean,layout,layout.notes.at(i).key,slot(i));
    auto json=layoutJson(clean);
    auto paper=fieldsOf(json);
    for(auto key:{"positions","fonts","hidden"})paper[key]=json.value(key);
    const auto role=layout.insetTerrain?"terrain":layout.insetMap.isNull()?"detail":"map";
    return {{"format","MYGIS layout template"},{"version",1},{"style",paper},
            {"slots",layout.notes.size()},{"insetKind",role},
            {"subtitle",!layout.subtitle.trimmed().isEmpty()},
            {"description",!layout.annotation.trimmed().isEmpty()}};
}
LayoutTemplate readLayoutTemplate(const QJsonObject& document){
    if(document["format"]!="MYGIS layout template"||document["version"].toInt()!=1||
       !document["style"].isObject())problem("无法识别版式模板，请用 MYGIS 另存版式。");
    const int count=document["slots"].toInt(-1);
    if(count<0||count>40)problem("版式模板的文本框数量不正确。");
    auto json=document["style"].toObject();
    auto fields=fieldsOf(json);
    auto design=readLayout(fields);
    if(design.paper!=json["paper"].toString()||design.preset!=json["preset"].toString())
        problem("版式模板的纸张或预设不受支持。");
    for(auto key:{"positions","fonts","hidden"})fields[key]=json.value(key);
    const auto source=readLayout(fields);
    for(const auto& key:common)putPart(design,source,key,key);
    for(int i=0;i<count;++i){
        const auto key=slot(i);
        design.notes<<LayoutNote{key,{}};
        putPart(design,source,key,key);
    }
    const auto kind=document["insetKind"].toString();
    if(kind!="map"&&kind!="terrain"&&kind!="detail")problem("无法识别副图类型。");
    design.insetTerrain=kind=="terrain";
    return {design,kind,document["subtitle"].toBool(),document["description"].toBool()};
}
LayoutTemplate loadLayoutTemplate(const QString& path){
    checkName(path);QFile file(path);
    if(!file.open(QIODevice::ReadOnly)||file.size()>256*1024)problem("无法读取模板，或文件超过 256 KB。");
    return readLayoutTemplate(QJsonDocument::fromJson(file.read(256*1024+1)).object());
}
void saveLayoutTemplate(const Layout& layout,const QString& path){
    checkName(path);
    auto bytes=QJsonDocument(makeLayoutTemplate(layout)).toJson();
    NewDataset output(path);
    {
        QFile file(output.path());
        if(!file.open(QIODevice::NewOnly|QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.flush())
            problem("保存版式模板失败。请检查可写位置和剩余空间。");
    }
    output.commit();
}
Layout applyTemplate(const Layout& current,const LayoutTemplate& layoutTemplate,QUuid map,bool terrain,bool showInset){
    const auto& style=layoutTemplate.style;
    auto fields=fieldsOf(layoutJson(style));
    auto local=layoutJson(current);
    for(auto it=fields.constBegin();it!=fields.constEnd();++it)local[it.key()]=it.value();
    auto result=readLayout(local);
    result.inset=style.inset&&showInset;
    result.insetTerrain=result.inset&&terrain;
    result.insetMap=result.inset?map:QUuid{};
    if(result.insetTerrain||result.insetMap.isNull())result.matchExtent=false;
    if(current.insetTerrain!=result.insetTerrain||current.insetMap!=result.insetMap)result.insetTitle.clear();
    result.hidden.clear();result.positions.clear();result.fonts.clear();
    for(const auto& key:common)putPart(result,style,key,key);
    // Existing text and map references stay local. A new slot starts empty.
    for(int i=0;i<style.notes.size();++i){
        if(i>=result.notes.size())
            result.notes<<LayoutNote{"text-"+QUuid::createUuid().toString(QUuid::WithoutBraces),{}};
        putPart(result,style,slot(i),result.notes.at(i).key);
    }
    for(int i=int(style.notes.size());i<result.notes.size();++i){
        const auto& key=result.notes.at(i).key;
        putPart(result,current,key,key);
    }
    return result;
}
} // namespace mygis
