#pragma once
#include <QString>
#include <QUuid>
#include <QVector>
namespace mygis {
struct Layer;
struct MapState;
// A hint never asserts that an input has been validated. Geometry is known,
// semantics, units and network connectivity must be checked by the operator.
struct TaskInput {
    QString id, role, name, hint;
    QUuid layer;
    bool caution=false;
};
QString dataKind(const Layer&);
// One-based suggestion, or zero when the source has no identifiable height band.
int elevationBand(const Layer&);
QString heightCaution(const Layer&,int band);
bool elevationHint(const Layer&);
bool infraredHint(const Layer&);
bool roadsHint(const Layer&);
QVector<TaskInput> taskInputs(const MapState& map, const QString& task);
}
