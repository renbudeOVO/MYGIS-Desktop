#pragma once
#include "core/model.h"

namespace mygis {
void constrainReaders();
void requireLocalFileName(const QString& input);
void validateCoordinates(const Geometry& geometry);
bool supportedFieldType(int type);
void validateField(const Field& field);
// Incremental accounting for in-memory vector layers. Estimates deliberately
// include the attribute array, geometry storage, and variable-length cells.
class LayerBudget {
    qint64 remaining;
public:
    LayerBudget();
    void add(const Feature& feature);
};
}
