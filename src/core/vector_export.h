#pragma once
#include "core/model.h"

namespace mygis {
struct ExportColumn {
    int index=0;
    QString name;
    bool asText=false;
};
struct ExportPlan {
    QVector<ExportColumn> fields;
    QString targetCrs;
    bool addId=false;
    bool selectedOnly=false;
    bool pointXY=false;
};
QStringList actualFieldNames(const QVector<Field>& fields,const QString& extension);
QStringList packageLayerNames(const Layers& layers);
VectorData prepareExport(const Layer& layer,const ExportPlan& plan);
void exportPlanned(const Layer& layer,const ExportPlan& plan,const QString& path);
void exportPackage(const Layers& layers,const QString& path);
} // namespace mygis
