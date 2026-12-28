#pragma once
#include "core/model.h"

namespace mygis {
struct ProfileOptions {
    int band=1;
    QString heightUnit="auto";
    double interval=0; // metres, zero selects a spacing from the raster
    bool bilinear=true;
};
struct ProfilePoint {
    QPointF lonLat;
    QPointF location; // coordinates in the raster CRS
    double distance=0,height=0,grade=0;
};
struct Profile {
    QVector<ProfilePoint> points;
    QString crs;
    double length=0,interval=0,minimum=0,maximum=0,ascent=0,descent=0;
    int valid=0;
};
Profile sampleProfile(const RasterInfo& image,const Geometry& path,const QString& pathCrs,
                      const ProfileOptions& options={});
VectorData profilePoints(const Profile& profile);
QByteArray profileCsv(const Profile& profile);
}
