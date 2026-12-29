#include "analysis/classify.h"
#include "core/context.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <QMap>

namespace mygis {
namespace {
QVector<double> natural(const QVector<double>& sorted,int classes) {
    // Weighted Jenks partitioning. Collapse identical values and bin large samples
    // into at most 512 contiguous quantile groups, never splitting a tie.
    struct Group {double end;double sum=0,square=0;int count=0;};
    QVector<Group> groups;
    const double mid=sorted[sorted.size()/2];
    const int stride=int((sorted.size()+511)/512);
    for(int i=0;i<sorted.size();++i) {
        if(!i || (groups.last().count>=stride && sorted[i]!=sorted[i-1]))groups.append(Group{sorted.at(i)});
        auto& g=groups.last();
        auto v=sorted[i]-mid;
        g.sum+=v;g.square+=v*v;g.end=sorted[i];++g.count;
    }
    const int n=int(groups.size());
    classes=std::min(n,classes);
    QVector<QVector<int>> cut(classes+1,QVector<int>(n+1));
    const auto inf=std::numeric_limits<double>::infinity();
    QVector<double> prev(n+1,inf);prev[0]=0;
    for(int c=1;c<=classes;++c) {
        progress();
        QVector<double> cost(n+1,inf);
        for(int i=c;i<=n;++i) {
            double sum=0,square=0,count=0;
            for(int k=i-1;k>=c-1;--k) {
                const auto& g=groups.at(k);
                sum+=g.sum;square+=g.square;count+=g.count;
                auto loss=prev[k]+std::max(0.,square-sum*sum/count);
                if(loss<cost[i]) {cost[i]=loss;cut[c][i]=k;}
            }
        }
        prev=std::move(cost);
    }
    QVector<double> result;
    for(int c=classes,i=n;c>1;--c) {
        i=cut[c][i];if(i<=0)problem("无法为此字段计算自然断点，请改用分位数。");
        result.prepend(groups[i-1].end);
    }
    return result;
}
}
QVector<QColor> colorsFor(int scheme,int count,bool reverse) {
    if(count<1 || count>128)problem("颜色数量超出范围。");
    static const QVector<QVector<QColor>> ramps{
        {"#147c77","#df8a39","#6174b4","#cc555c","#69a64f","#9662a4","#35a7be","#c68099","#987750","#678a95"},
        {"#ecf7ee","#9dd8c7","#4eb6a4","#13817d","#064861"},
        {"#fff3c2","#f9c776","#ef893e","#ce483d","#84143f"},
        {"#f0f4ff","#b4cfed","#628fc7","#464a93","#2c194b"},
        {"#245397","#70b5c7","#f7f2de","#f8aa67","#b5373d"},
        {"#432359","#2b6384","#168982","#69ba65","#f1e54b"}
    };
    auto ramp=ramps.value(scheme,ramps[1]);
    QVector<QColor> colors;
    for(int i=0;i<count;++i) {
        if(scheme==0) {
            if(i<ramp.size())colors<<ramp[i];
            else colors<<QColor::fromHsl((i*137)%360,137,132+(i%3)*15);
            continue;
        }
        double v=(ramp.size()-1)*(count==1?.5:double(i)/(count-1));
        int a=int(v);int b=qMin(int(ramp.size()-1),a+1);
        QColor x=ramp[a],y=ramp[b];
        auto lerp=[&](int u,int w){return qRound(u+(w-u)*(v-a));};
        colors<<QColor(lerp(x.red(),y.red()),lerp(x.green(),y.green()),lerp(x.blue(),y.blue()));
    }
    if(reverse)std::reverse(colors.begin(),colors.end());
    return colors;
}
void classify(Symbol& s,const VectorData& data,int field,const QString& method,int classes,int palette,bool reverse) {
    s.categories.clear();s.breaks.clear();s.palette.clear();s.captions.clear();
    s.classifyField=-1;s.scheme.clear();
    if(method.isEmpty())return;
    if(field<0 || field>=data.fields.size())problem("请选择分类字段。");
    if(classes<2 || classes>12)problem("数值分级需要 2 到 12 级。");
    s.classifyField=field;s.scheme=method;
    if(method=="category") {
        QMap<QString,int> unique;
        for(const auto& feature:data.features) {
            const auto& v=feature.values.at(field);
            if(!v.isNull())++unique[v.toString()];
            if(unique.size()>64)problem("此字段类别超过 64 种，建议选择其他分类字段或使用数值分级。");
        }
        if(unique.isEmpty())problem("该字段没有可用类别。");
        s.categories=unique.keys();s.palette=colorsFor(palette,int(s.categories.size()),reverse);
        return;
    }
    QVector<double> values;
    for(const auto& feature:data.features) {
        auto v=feature.values.at(field);
        if(v.isNull())continue;
        bool ok;
        auto x=v.toDouble(&ok);
        if(!ok || !std::isfinite(x))problem("字段包含非数值，请改用唯一值分类或数值字段。");
        values<<x;
    }
    if(values.isEmpty())problem("该字段没有可用的数值。");
    std::sort(values.begin(),values.end());
    if(method=="natural")s.breaks=natural(values,classes);
    else if(method=="quantile" || method=="interval") {
        for(int i=1;i<classes;++i) {
            auto x=method=="quantile"?values[(values.size()*i-1)/classes]:
                std::lerp(values.first(),values.last(),double(i)/classes);
            if((s.breaks.isEmpty()||s.breaks.last()<x)&&x<values.last())s.breaks<<x;
        }
    } else problem("未知的分级方式。");
    s.palette=colorsFor(palette,int(s.breaks.size()+1),reverse);
}
}
