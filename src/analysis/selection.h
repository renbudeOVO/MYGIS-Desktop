#pragma once
#include "core/model.h"
#include <optional>

namespace mygis {
// The first ten values are shared with the single condition attribute toolbar.
enum class Comparison {Contains, Excludes, Equal, Different, Greater, AtLeast, Less, AtMost,
                       Missing, Present, StartsWith, EndsWith, Blank, NotBlank};
enum class SelectionMode {Replace, Add, Subtract, Intersect};
struct Criterion {
    int column=-1;
    Comparison op=Comparison::Contains;
    QString value;
};
bool needsValue(Comparison op);
QString comparisonName(Comparison op);
QString attributeText(const QVariant& value);

class RowPredicate {
    struct ComparisonInput {
        int column;
        OGRFieldType type;
        QVariant expected;
        bool valid;
    };
    Criterion criterion;
    QVector<ComparisonInput> inputs;
    bool test(const QVariant& v,const ComparisonInput& input) const;
public:
    RowPredicate(const QVector<Field>& fields,const Criterion& condition);
    bool matches(const Feature& feature) const;
};

using RowScope=std::optional<QSet<int>>;
QSet<int> filterByAttributes(const VectorData& data,const QVector<Criterion>& criteria,bool matchAll,
                             const RowScope& scope=std::nullopt);
QSet<int> combineSelection(const QSet<int>& original,const QSet<int>& hits,SelectionMode mode);
QSet<int> filterByLocation(const VectorData& layer,const VectorData& reference,const QString& relation,
                          double distance=0,const RowScope& scope=std::nullopt);
}
