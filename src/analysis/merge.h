#pragma once
#include "core/model.h"

namespace mygis {
// Append rows. The first layer defines the output CRS. Provenance fields
// retain the layer label and original FID for each input feature.
VectorData mergeLayers(const Project& project,const QVector<QUuid>& order,bool selected);
}
