#pragma once
#include "analysis/raster.h"
#include "analysis/surface.h"
namespace mygis {
struct Operation {
    QString id;
    QUuid first,second;
    bool selectionA=false,selectionB=false;
    bool repair=false;
    double parameter=0;
    QString field;
    QString resultName;
    RasterJob raster;
    SurfaceOptions surface;
    QVector<QUuid> sources;
    bool eightConnected=false;
};
struct OperationResult {
    Layer layer;
    QString details;
};
const Layer& requireLayer(const Project& p,QUuid id);
OperationResult execute(const Project& project,const Operation& operation);
bool pairOperation(const QString& id);
bool bandPair(const QString& id);
bool vectorOutput(const QString& id);
bool primaryRaster(const QString& id);
bool usesMask(const QString& id);
bool pointSurface(const QString& id);
bool multipleFiles(const QString& id);
}
