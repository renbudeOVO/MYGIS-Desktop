#include "analysis/attributes.h"
#include "analysis/formula.h"
#include "analysis/vector.h"
#include "core/edit.h"
#include "core/context.h"
#include "core/output.h"
#include <QFile>
#include <QLocale>
#include <QMap>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace mygis {
namespace {
constexpr double nanValue=std::numeric_limits<double>::quiet_NaN();
void checkField(const VectorData& data,int column,bool requireNumeric=false) {
    if(column<0||column>=data.fields.size())problem("请选择有效字段。");
    auto type=data.fields.at(column).type;
    if(requireNumeric&&!numberField(type))problem("请使用数值字段。若导入的是表格，请先核对空值和数字格式。");
    if(!numberField(type)&&type!=OFTString&&type!=OFTDate&&type!=OFTDateTime&&type!=OFTTime)
        problem("列表和二进制属性不能作为匹配字段。");
}
double number(const QVariant& v) {
    if(v.isNull())return nanValue;
    if(v.typeId()==QMetaType::LongLong) {
        qint64 n=v.toLongLong();
        if(n>9007199254740991LL||n< -9007199254740991LL)
            problem("整数超过可精确计算范围。长编号请作为连接或分组字段。");
    }
    bool good=false;
    double x=v.toDouble(&good);
    return good && std::isfinite(x)?x:nanValue;
}
QString canonical(const QVariant& v) {
    if(v.typeId()==QMetaType::Double) {
        double x=v.toDouble();
        if(!std::isfinite(x))return {};
        return QString::number(x==0?0:x,'g',QLocale::FloatingPointShortest);
    }
    return v.toString();
}
void checkSelection(const VectorData& data,const QSet<int>& selection) {
    for(int i:selection)if(i<0||i>=data.features.size())problem("所选记录已发生变化，请重新选择。");
}
}

bool numberField(OGRFieldType t){return t==OFTInteger||t==OFTInteger64||t==OFTReal;}

CalculatedField calculateField(const VectorData& in,const QString& name,const QString& source,const QSet<int>& selection) {
    checkSelection(in,selection);
    Formula formula(source,Formula::Mode::Attributes);
    QVector<int> indices;
    bool measures=false,coords=false;
    for(const auto& key:formula.fields()) {
        if(key=="$length"||key=="$area"){indices<<(key=="$length"?-1:-2);measures=true;continue;}
        if(key=="$x"||key=="$y"){indices<<(key=="$x"?-3:-4);coords=true;continue;}
        int col=-1;
        for(int i=0;i<in.fields.size();++i) if(in.fields[i].name==key.mid(1)) {
            if(col!=-1)problem("字段名重复，无法确定引用。");
            col=i;
        }
        if(col<0)problem("找不到字段「"+key.mid(1)+"」，请核对大小写和空格。");
        checkField(in,col,true);
        indices<<col;
    }
    CalculatedField result;
    result.data=in;
    addAttribute(result.data,{name,OFTReal});
    VectorData geometry;
    QVector<int> rows;
    if(measures) {
        geometry.crs=in.crs;
        geometry.geometryType=in.geometryType;
        rows.resize(in.features.size());
        for(int i=0;i<in.features.size();++i) {
            if(!selection.isEmpty()&&!selection.contains(i))continue;
            rows[i]=int(geometry.features.size());
            geometry.features.append({in.features[i].geom,{},in.features[i].fid});
        }
        geometry=analyzeVector("geometry",geometry);
    }
    std::vector<double> values(indices.size());
    for(int i=0;i<in.features.size();++i) {
        if(i%512==0)progress(double(i)/in.features.size(),"计算新字段");
        if(!selection.isEmpty()&&!selection.contains(i))continue;
        const auto& feature=in.features.at(i);
        auto* g=feature.geom.get();
        const bool point=coords&&present(feature.geom);
        if(point&&wkbFlatten(g->getGeometryType())!=wkbPoint)problem("$x 和 $y 仅适用于单点。线、面请先生成代表点。");
        bool absent=false;
        for(int k=0;k<indices.size();++k) {
            int index=indices.at(k);
            double x=nanValue;
            if(index>=0)x=number(feature.values.value(index));
            else if(index>=-2)x=number(geometry.features.at(rows.at(i)).values.value(-1-index));
            else if(point)x=index==-3?g->toPoint()->getX():g->toPoint()->getY();
            values[k]=x;
            absent|=!std::isfinite(x);
        }
        double value=formula.evaluate(values);
        if(std::isfinite(value)){
            result.data.features[i].values.last()=value;
            ++result.computed;
        } else if(absent)++result.missing;
        else ++result.undefined;
    }
    return result;
}

MatchResult matchFields(const VectorData& left,const VectorData& right,const MatchOptions& opts) {
    checkField(left,opts.left);checkField(right,opts.right);
    if(right.fields.size()<2)problem("连接表中除匹配字段外，至少还需要一列属性。");
    if(left.fields.size()+right.fields.size()>4097)problem("连接后超过 4096 列，请精简字段后重试。");
    MatchResult result;
    auto keyFor=[&](const QVariant& v) {
        if(v.isNull())return QString();
        auto key=canonical(v);
        auto clean=key.trimmed();
        if(clean!=key)++result.extraSpaces;
        if(clean.isEmpty())return QString();
        if(opts.trim)key=clean;
        return opts.foldCase?key.toCaseFolded():key;
    };
    QHash<QString,int> lookup;
    for(int i=0;i<right.features.size();++i) {
        if(i%1024==0)progress(.3*i/right.features.size(),"检查连接字段和重复值");
        auto key=keyFor(right.features[i].values.value(opts.right));
        if(key.isEmpty()){++result.emptyKeys;continue;}
        if(auto it=lookup.constFind(key);it!=lookup.cend())
            problem(QString("连接表第 %1 和第 %2 条记录的匹配值「%3」重复。请先去重或汇总，避免丢失记录或重复计算面积。")
                .arg(it.value()+1).arg(i+1).arg(key.left(80)));
        lookup.insert(key,i);
    }
    if(lookup.isEmpty())problem("连接表中的匹配字段全为空。");
    result.data=left;
    for(int c=0;c<right.fields.size();++c) {
        if(c==opts.right)continue;
        Field attr=right.fields.at(c);
        attr.name=uniqueField(result.data.fields,(opts.prefix+attr.name).left(120));
        result.data.fields<<attr;
    }
    QSet<int> used;
    for(int i=0;i<left.features.size();++i) {
        if(i%512==0)progress(.3+.7*i/left.features.size(),"按字段匹配记录");
        auto key=keyFor(left.features.at(i).values.value(opts.left));
        int row=lookup.value(key,-1);
        if(row>=0){++result.matched;used.insert(row);}
        else {
            ++result.missing;
            if(result.examples.size()<4)result.examples<<(key.isEmpty()?"〈空值〉":key.left(32));
        }
        auto& fields=result.data.features[i].values;
        fields.resize(left.fields.size());
        for(int c=0;c<right.fields.size();++c)if(c!=opts.right)
            fields.append(row>=0?right.features.at(row).values.value(c):QVariant());
    }
    result.unused=int(right.features.size()-used.size());
    return result;
}

QList<QVariant> FieldGroup::values() const {
    QList<QVariant> r{key,total,count,total-count};
    if(count)r<<sum<<mean<<median<<minimum<<maximum<<sd;
    else r.resize(10);
    return r;
}

Summary summarize(const VectorData& data,int column,int group,const QSet<int>& selection,bool trim) {
    checkField(data,column,true);
    if(group!=-1)checkField(data,group);
    checkSelection(data,selection);
    Summary out;out.field=data.fields.at(column).name;
    if(group!=-1)out.category=data.fields.at(group).name;
    struct Sample {FieldGroup info;QVector<double> samples;};
    QMap<QString,Sample> buckets;
    for(int i=0;i<data.features.size();++i) {
        if(i%1024==0)progress(.78*i/data.features.size(),"按类别整理数值");
        if(!selection.isEmpty()&&!selection.contains(i))continue;
        const auto& fields=data.features.at(i).values;
        QVariant id=group<0?QVariant(QString("全部")):fields.value(group);
        QString label=canonical(id);
        if(id.typeId()==QMetaType::QString&&label!=label.trimmed()) {
            ++out.extraSpaces;
            if(trim){label=label.trimmed();id=label;}
        }
        auto& entry=buckets[id.isNull()?"0":"1"+label];
        entry.info.key=id;
        ++entry.info.total;
        double value=number(fields.value(column));
        if(std::isfinite(value))entry.samples<<value;
    }
    for(auto& b:buckets) {
        progress();
        auto& stats=b.info;
        stats.count=int(b.samples.size());
        if(stats.count>0) {
            double m2=0,error=0;
            int n=0;
            for(double x:std::as_const(b.samples)) {
                double delta=x-stats.mean;
                stats.mean+=delta/(++n);
                m2+=delta*(x-stats.mean);
                double s=stats.sum+x;
                error+=std::abs(stats.sum)>=std::abs(x)?(stats.sum-s)+x:(x-s)+stats.sum;
                stats.sum=s;
            }
            stats.sum+=error;
            stats.mean=stats.sum/n;
            stats.sd=std::sqrt(std::max(m2,0.)/n);
            if(!std::isfinite(stats.sd)||!std::isfinite(stats.sum))problem("数值过大，汇总时溢出。");
            auto [lo,hi]=std::minmax_element(b.samples.cbegin(),b.samples.cend());
            stats.minimum=*lo;stats.maximum=*hi;
            auto start=b.samples.begin(),mid=start+n/2;
            std::nth_element(start,mid,b.samples.end());
            stats.median=n%2?*mid:std::midpoint(*mid,*std::max_element(start,mid));
        }
        out.groups.append(stats);
    }
    if(out.groups.isEmpty())problem("没有可统计的记录。");
    return out;
}

QStringList summaryColumns(const Summary& s) {
    return {s.category.isEmpty()?"分组":s.category,"记录数","有效数","空值数","合计","平均值","中位数","最小值","最大值","总体标准差"};
}

void exportSummary(const Summary& summary,const QString& path) {
    NewDataset stage(path);
    QFile file(stage.path());
    if(!file.open(QFile::WriteOnly|QFile::NewOnly))problem("无法创建统计表。");
    if(file.write("\xef\xbb\xbf",3)!=3)problem("无法写入统计表。");
    auto write=[&](const QList<QVariant>& values,bool header=false) {
        QStringList row;
        for(int i=0;i<values.size();++i) {
            const auto& value=values.at(i);
            auto s=canonical(value);
            if(i==0&&value.isNull())s="〈空值〉";
            if(i==0&&!value.isNull()&&s.isEmpty())s="〈空字符串〉";
            if(header||value.typeId()==QMetaType::QString) {
                auto t=s.trimmed();
                if(!t.isEmpty()&&QString("=+-@").contains(t.front()))s.prepend('\'');
            }
            row<<("\""+s.replace("\"","\"\"")+"\"");
        }
        auto encoded=(row.join(",")+"\r\n").toUtf8();
        if(file.write(encoded)!=encoded.size())problem("写入统计表失败。");
    };
    QList<QVariant> labels;
    for(const auto& h:summaryColumns(summary))labels<<h;
    write(labels,true);
    for(const auto& g:summary.groups){progress();write(g.values());}
    if(!file.flush())problem("保存统计表失败。");
    file.close();stage.commit();
}
} // namespace mygis

