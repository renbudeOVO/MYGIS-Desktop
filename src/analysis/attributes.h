#pragma once
#include "core/model.h"

namespace mygis {
struct CalculatedField {
    VectorData data;
    int computed=0,missing=0,undefined=0;
};
bool numberField(OGRFieldType type);
// An empty selection means all rows. Unselected records are retained with a null in the new column.
CalculatedField calculateField(const VectorData& input,const QString& name,const QString& formula,
                               const QSet<int>& selection={});

struct MatchOptions {
    int left=-1,right=-1;
    bool trim=false,foldCase=false;
    QString prefix="表_";
};
struct MatchResult {
    VectorData data;
    int matched=0,missing=0,unused=0,emptyKeys=0,extraSpaces=0;
    QStringList examples;
};
// Strict many-to-one left join. The right side must have a unique, non-empty key
// for each match. Blank keys can never be matched to other blank keys.
MatchResult matchFields(const VectorData& left,const VectorData& right,const MatchOptions& opts);

struct FieldGroup {
    QVariant key;
    int total=0,count=0;
    double mean=0,sd=0,minimum=0,maximum=0,sum=0,median=0;
    QList<QVariant> values() const;
};
struct Summary {
    QList<FieldGroup> groups;
    QString field,category;
    int extraSpaces=0;
};
Summary summarize(const VectorData& data,int column,int group=-1,const QSet<int>& selection={},bool trim=false);
QStringList summaryColumns(const Summary& summary);
void exportSummary(const Summary& summary,const QString& path);
}
