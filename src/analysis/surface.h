#pragma once
#include "core/model.h"
#include <optional>

namespace mygis {
struct SurfaceOptions {
    bool density=false;
    int field=-1; // -1 gives each point weight one in a density map
    double radius=1000,cell=30; // metres
    double power=2;
    int minimum=3,maximum=12;
    std::optional<RasterInfo> reference;
};
struct SurfaceGrid {
    QString crs;
    QRectF extent;
    int width=0,height=0;
    double unit=1,dx=0,dy=0; // metres per map unit, then pixel size in map units
    double originX=0,originY=0;
    qint64 pixels()const {return qint64(width)*height;}
};
SurfaceGrid planSurface(const VectorData& data,const SurfaceOptions& options);
void buildSurface(const VectorData& data,const SurfaceOptions& options,const QString& target);
}
