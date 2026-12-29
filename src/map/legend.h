#pragma once
#include "core/model.h"
namespace mygis {
struct LegendEntry {
    QColor color;
    QString text;
    int kind=0; // area, point, line or raster ramp. Negative codes are headers and notes.
    QVector<QColor> ramp;
    int classIndex=-3; // -2 for null, -1 for unclassified, -3 for a non-selectable entry
    int count=-1;
    QString lowLabel,highLabel;
};
QVector<LegendEntry> layerLegend(const Layer& layer);
} // namespace mygis
