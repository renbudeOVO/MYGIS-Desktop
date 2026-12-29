#pragma once
#include "core/model.h"
#include <QMap>

namespace mygis {
// Page-local overrides. Offsets are measured in logical paper units, relative
// to the feature, so a higher export DPI cannot change their printed position.
struct LabelEdit {
    QString revision,text;
    QPointF offset;
    bool placed=false,hidden=false,leader=true;
    QColor ink;
    double size=0,angle=0;
    bool operator==(const LabelEdit&)const=default;
};
using LabelEdits=QMap<QString,LabelEdit>;
struct LabelSpot {
    QString key,revision,original,text;
    QPointF anchor;
    QRectF bounds;
};
struct LabelReport {
    QVector<LabelSpot> spots;
    int stale=0,overlaps=0,outside=0;
};
QString labelRevision(const Layer& layer,int row);
QJsonObject labelEditsJson(const LabelEdits& changes);
LabelEdits loadLabelEdits(const QJsonObject& input);
} // namespace mygis
