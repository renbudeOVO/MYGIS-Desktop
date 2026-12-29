#pragma once
#include "core/model.h"
#include <QImage>
#include <optional>
namespace mygis {
struct ReliefPoint {
    double x=0, y=0, z=0; // metres east, north and calibrated height
    float u=0, v=0;       // position in the optional georeferenced texture
};
struct ReliefGrid {
    int width=0,height=0,valid=0;
    double low=0,high=0;
    QRectF metricBounds,sourceBounds;
    QVector<ReliefPoint> vertices;
    QImage texture;
    QString name;
    bool assumedMetres=false;
};
struct ReliefOptions {
    int band=1;
    QString unit="auto",ramp="alpine";
    double rotation=32,elevation=36,vertical=2.5,zoom=1;
    double light=315,altitude=43;
    double textureMix=.84;
    QPointF shift;
    bool contours=false,base=true,night=false,reverse=false;
    double interval=0;
};
struct TerrainPlate {
    QImage image;
    ReliefOptions camera;
    QRectF extent;
    QString crs,source,texture;
    double low=0,high=0,step=0;
    bool assumedMetres=false;
};
TerrainPlate terrainPlate(const MapState& map,QSize size);
double recommendedHeight(const ReliefGrid& mesh);
struct ReliefFrame {
    QImage image;
    QVector<float> height;
    int triangles=0;
    double contourStep=0;
    std::optional<double> at(QPoint position) const;
};
ReliefGrid readRelief(const RasterInfo& info,int band,const QString& unit,int edge,
                     const QRectF& crop={});
void drapeRelief(ReliefGrid& grid,const Layer& source,const Layer* texture,
                 const Project* map=nullptr,int edge=1536);
ReliefFrame renderRelief(const ReliefGrid& grid,const ReliefOptions& opt,QSize size,bool moving=false);
QJsonObject reliefJson(const ReliefOptions& opt);
double reliefNorth(const ReliefOptions& opt);
ReliefOptions reliefOptions(const QJsonObject& json);
void saveRelief(const QString& output,const ReliefGrid& grid,const ReliefOptions& options,QSize size);
} // namespace mygis
