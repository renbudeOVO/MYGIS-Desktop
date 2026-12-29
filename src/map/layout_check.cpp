#include "map/layout_check.h"
#include <cmath>
#include <algorithm>
namespace mygis {
namespace {
double brightness(const QColor& color){
    auto linear=[](double c){return c<=.04045?c/12.92:std::pow((c+.055)/1.055,2.4);};
    return linear(color.redF())*.2126+linear(color.greenF())*.7152+linear(color.blueF())*.0722;
}
// Advisory only. Print stock, colour management and background imagery are
// unknown, so a warning on a solid fill never blocks export.
bool faint(QColor fg,QColor bg,bool gray){
    if(gray){
        const int f=qGray(fg.rgb()),b=qGray(bg.rgb());
        fg=QColor(f,f,f,fg.alpha());bg=QColor(b,b,b);
    }
    const auto a=brightness(bg)+.05;
    const auto b=(brightness(fg)+.05)*fg.alphaF()+a*(1-fg.alphaF());
    return std::max(a,b)/std::min(a,b)<2.8;
}
}
QVector<LayoutCheck> inspectPaper(const Layout& input,const QVector<LegendRow>& rows,
                                const QMap<QString,QRectF>& textBounds,QColor paper,
                                QColor ink,QColor accent,QColor panel){
    QVector<LayoutCheck> out;
    if(input.plain)return out;
    auto o=input;o.entryCount=int(rows.size());
    const auto parts=layoutParts(o);
    auto tip=[&](QString target,QString note,CheckLevel level=CheckLevel::Review){
        out.append(LayoutCheck{std::move(target),std::move(note),level});
    };
    QRectF map;QMap<QString,QString> names;
    QVector<QPair<QString,QRectF>> used;
    for(const auto& part:parts){
        const auto& key=part.key;
        names[key]=part.name;
        if(!part.enabled)continue;
        if(key=="map"){map=part.bounds;continue;}
        if(key=="legend"||key=="inset"||key=="north"||key=="scale"){
            auto r=part.bounds;
            if(key=="north"){
                // The compass keeps its aspect ratio inside a stretched box.
                auto center=r.center();auto d=std::min(r.width(),r.height());
                r.setSize({d,d});r.moveCenter(center);
            }
            used.append(qMakePair(key,r));
        }else if(auto b=textBounds.value(key);b.isValid())used.append(qMakePair(key,b));
        if(key.startsWith("text-")&&itemText(o,key).trimmed()=="双击输入文字")
            tip(key,"这里还保留着示例文字。双击输入说明，或删除这个文本框。");
    }
    int overlaps=0;
    for(int i=0;i<used.size()&&overlaps<8;++i){
        const auto& [a,box]=used.at(i);
        for(int j=i+1;j<used.size()&&overlaps<8;++j){
            const auto& [b,other]=used.at(j);
            const auto common=box.intersected(other);
            if(common.width()<5||common.height()<4)continue;
            double area=std::min(box.width()*box.height(),other.width()*other.height());
            if(common.width()*common.height()<.22*area)continue;
            tip(b,QString("「%1」与「%2」可能互相遮挡。拖动或缩小其中一项，再看清两处内容。").arg(names[a],names[b]));
            ++overlaps;
        }
    }
    for(auto it=textBounds.cbegin();it!=textBounds.cend();++it){
        const auto& key=it.key();
        auto f=textFormat(o,key);
        if(!f.background&&map.intersects(it.value()))continue;
        if(faint(f.color.isValid()?f.color:ink,key=="note"?panel:paper,o.grayscale))
            tip(key,"文字和衬底颜色接近。换一个文字颜色，或调整纸张颜色。");
    }
    if(o.legend&&!rows.isEmpty()){
        if(o.legendOpacity>=.75&&(faint(ink,panel,o.grayscale)||
            (!o.legendTitle.trimmed().isEmpty()&&faint(accent,panel,o.grayscale))))
            tip("legend","图例文字和底色接近。试着更换图例衬底，或到「版式」调深文字颜色。");
        QHash<QUuid,QHash<QRgb,QString>> seen;
        for(const auto& row:rows){
            const auto& e=row.entry;
            if(e.classIndex<0||!e.color.isValid())continue;
            QRgb color=o.grayscale?QRgb(qGray(e.color.rgb())):e.color.rgba();
            auto& labels=seen[row.layer];
            if(labels.contains(color)){
                tip("legend",QString("「%1」和「%2」%3同色。可在图层样式中更换分类色，或给图例补充说明。")
                        .arg(labels.value(color).left(34),e.text.left(34),o.grayscale?"转灰度后":""));
                break;
            }
            labels[color]=e.text;
        }
    }
    if(o.title.trimmed().isEmpty()||o.title=="未命名工程"||!partVisible(o,"title"))
        tip("title","还没有显示主题明确的标题。报告用图可写上地点和主题。",CheckLevel::Optional);
    if(o.byline.trimmed().isEmpty()||!partVisible(o,"byline"))
        tip("byline","公开或打印前，按需要补充数据来源、日期或制图人。",CheckLevel::Optional);
    if(!o.legend)tip("legend","当前隐藏了图例。读者不熟悉符号时，可以开启并挑选条目。",CheckLevel::Optional);
    if(!o.scale)tip("scale","当前隐藏了比例尺。涉及距离时建议加上图示比例尺。",CheckLevel::Optional);
    if(!o.north)tip("north","当前隐藏了指北针。需要说明方向时可以开启。",CheckLevel::Optional);
    if(o.selected)tip("page","会打印选中高亮。正式出图前请确认是否保留这些颜色。",CheckLevel::Optional);
    if(o.format=="png"&&o.dpi<150)
        tip("dpi","当前适合屏幕显示。若用于纸张打印，可提高分辨率。",CheckLevel::Optional);
    return out;
}
}
