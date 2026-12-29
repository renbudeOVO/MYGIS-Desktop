#pragma once
#include <QColor>
#include <QPoint>
#include <QString>
#include <QVector>
class QWidget;
namespace mygis {
struct Layer;
struct LayerKeyResult {
    QString action;
    int classIndex=-3;
    QColor color;
    QVector<int> rows;
};
LayerKeyResult viewLayerKey(QWidget* host,const Layer& snapshot,QPoint anchor);
} // namespace mygis
