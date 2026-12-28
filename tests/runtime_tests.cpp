#include "core/context.h"
#include "core/model.h"
#include <QCoreApplication>
#include <QDebug>
#include <gdal_priv.h>
#include <geodesic.h>
#include <geos_c.h>

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    mygis::initializeGis();
    qInfo() << "Qt" << qVersion() << "GDAL" << mygis::gdalVersion() << "GEOS" << GEOSversion();
    OGRSpatialReference sr;
    if (sr.importFromEPSG(4326) != OGRERR_NONE || !OGRGeometryFactory::haveGEOS()) return 1;
    geod_geodesic ellipsoid{};
    geod_init(&ellipsoid, 6378137, 1.0/298.257223563);
    double distance = 0;
    geod_inverse(&ellipsoid,0,0,0,1,&distance,nullptr,nullptr);
    if (std::abs(distance - 111319.49) > 0.1) return 2;
    for (const char* driver : {"GPKG","ESRI Shapefile","GeoJSON","CSV","GTiff","HFA","ENVI","COG"}) {
        if (!GetGDALDriverManager()->GetDriverByName(driver)) {
            qCritical() << "Missing GDAL driver" << driver;
            return 3;
        }
    }
    for (const char* d : {"HDF4","HDF5","netCDF","JP2OpenJPEG"}) {
        auto* driver = GetGDALDriverManager()->GetDriverByName(d);
        if (!driver || (!driver->pfnOpen && !driver->GetMetadataItem(GDAL_DCAP_OPEN))) return 4;
    }
    fprintf(stdout, "Qt %s, GDAL %s, GEOS %s, %d drivers\n",qVersion(),
            GDALVersionInfo("RELEASE_NAME"), GEOSversion(),GetGDALDriverManager()->GetDriverCount());
    return 0;
}

