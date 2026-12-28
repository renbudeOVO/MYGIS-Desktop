#pragma once
#include "core/model.h"

namespace mygis {
struct PackOptions {
    bool includeHidden=true;
    bool includeHistory=false;
};
QString packProject(const Project& source,const QString& destination,const PackOptions& options={});
}

