#include "analysis/selection.h"
#include "core/context.h"
#include <QDate>
#include <QLocale>
#include <algorithm>
#include <cmath>

namespace mygis {
bool needsValue(Comparison op) {
    using enum Comparison;
    return op!=Missing&&op!=Present&&op!=Blank&&op!=NotBlank;
}
QString comparisonName(Comparison op) {
    static const QStringList names{"包含","不包含","等于","不等于","大于","大于等于","小于","小于等于",
                                   "为空","非空","开头是","结尾是","空文本","非空文本"};
    return names.value(int(op));
}
QString attributeText(const QVariant& value) {
    if(value.isNull())return {};
    if(value.typeId()==QMetaType::Double)return QString::number(value.toDouble(),'g',QLocale::FloatingPointShortest);
    if(value.typeId()==QMetaType::QByteArray)return QString("二进制 · %1 字节").arg(value.toByteArray().size());
    return value.toString();
}
namespace {
template<class T>int order(const T& a,const T& b){return (a>b)-(a<b);}
QDate asDate(QString s){return QDate::fromString(s.replace('/','-'),Qt::ISODate);}
}
RowPredicate::RowPredicate(const QVector<Field>& fields,const Criterion& condition):criterion(condition) {
    using enum Comparison;
    if(condition.column< -1 || condition.column>=fields.size())problem("请选择有效的字段。");
    auto op=condition.op;
    if(comparisonName(op).isEmpty())problem("无法识别条件。");
    if(needsValue(op)&&condition.value.isEmpty())problem("请填写条件值。空值请选「为空」，空字符串请选「空文本」。");
    bool typed=op>=Equal&&op<=AtMost;
    for(int i=0;i<fields.size();++i){
        if(condition.column>=0&&condition.column!=i)continue;
        auto& field=fields[i];
        auto value=condition.value;
        QVariant expected=value;
        bool ok=true;
        QString hint;
        if(typed){
            if(field.type==OFTInteger||field.type==OFTInteger64){
                expected=value.toLongLong(&ok);hint="请填写十进制整数，长编号请逐位输入。";
            }else if(field.type==OFTReal){
                const double number=value.toDouble(&ok);
                ok=ok&&std::isfinite(number);expected=number;hint="请填写有限数值，小数点用英文句点。";
            }else if(field.type==OFTDate){
                auto date=asDate(value);ok=date.isValid();expected=date;hint="日期写成 2026-01-31。";
            }else if(field.type==OFTBinary){ok=false;hint="二进制列仅适合检查是否为空。";}
        }
        if(!ok&&condition.column>=0)problem("字段「"+field.name+"」"+hint);
        inputs.append({i,field.type,expected,ok});
    }
}
bool RowPredicate::test(const QVariant& v,const ComparisonInput& input) const{
    using enum Comparison;
    auto op=criterion.op;
    if(op==Missing)return v.isNull();
    if(op==Present)return !v.isNull();
    if(!input.valid||v.isNull())return false;
    const auto& keyword=criterion.value;
    if(op==Blank||op==NotBlank)return input.type==OFTString && v.toString().isEmpty()==(op==Blank);
    if(op==Contains||op==Excludes)return attributeText(v).contains(keyword,Qt::CaseInsensitive)==(op==Contains);
    if(op==StartsWith)return attributeText(v).startsWith(keyword,Qt::CaseInsensitive);
    if(op==EndsWith)return attributeText(v).endsWith(keyword,Qt::CaseInsensitive);
    int result=0;
    bool ok=true;
    if(input.type==OFTInteger||input.type==OFTInteger64)
        result=order(v.toLongLong(&ok),input.expected.toLongLong());
    else if(input.type==OFTReal){
        double number=v.toDouble(&ok);
        if(!std::isfinite(number))return false;
        result=order(number,input.expected.toDouble());
    }else if(input.type==OFTDate){
        auto date=asDate(v.toString());ok=date.isValid();result=order(date,input.expected.toDate());
    }else result=attributeText(v).compare(keyword,Qt::CaseInsensitive);
    if(!ok)return false;
    switch(op){
    case Equal:return result==0;
    case Different:return result!=0;
    case Greater:return result>0;
    case AtLeast:return result>=0;
    case Less:return result<0;
    case AtMost:return result<=0;
    default:return false;
    }
}
bool RowPredicate::matches(const Feature& feature)const {
    using enum Comparison;
    if(criterion.column>=0)return test(feature.values.value(criterion.column),inputs.first());
    // A negative search on all columns means no comparable, non-null value matches.
    bool negative=criterion.op==Different||criterion.op==Excludes;
    bool comparable=false;
    for(const auto& input:inputs){
        const auto value=feature.values.value(input.column);
        if(negative&&(value.isNull()||!input.valid))continue;
        comparable=true;
        if(test(value,input)!=negative)return !negative;
    }
    return negative&&comparable;
}
QSet<int> filterByAttributes(const VectorData& data,const QVector<Criterion>& criteria,bool matchAll,
                             const RowScope& scope){
    if(criteria.isEmpty())problem("请添加至少一个条件。");
    QVector<RowPredicate> predicates;
    for(const auto& criterion:criteria)predicates.emplaceBack(data.fields,criterion);
    QSet<int> hits;
    for(int i=0;i<data.features.size();++i){
        if(i%1024==0)progress(double(i)/data.features.size(),"核对属性条件");
        if(scope&&!scope->contains(i))continue;
        auto match=[&](const RowPredicate& p){return p.matches(data.features.at(i));};
        if(matchAll?std::all_of(predicates.cbegin(),predicates.cend(),match):
                    std::any_of(predicates.cbegin(),predicates.cend(),match))hits.insert(i);
    }
    return hits;
}
QSet<int> combineSelection(const QSet<int>& original,const QSet<int>& hits,SelectionMode mode){
    switch(mode){
    case SelectionMode::Replace:return hits;
    case SelectionMode::Add:return original|hits;
    case SelectionMode::Subtract:return original-hits;
    case SelectionMode::Intersect:return original&hits;
    }
    problem("无法识别选择方式。");
}
}
