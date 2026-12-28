#pragma once
#include "core/model.h"
namespace mygis {
void classify(Symbol& symbol,const VectorData& data,int field,const QString& method,int classes,int palette,bool reverse);
QVector<QColor> colorsFor(int scheme,int count,bool reverse);
}
