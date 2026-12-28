#pragma once
#include "check.h"
#include "analysis/raster.h"
#include <gdal_priv.h>

namespace fixture {
inline RasterInfo grid(const QString& name,int nb=2,double x=500000,GDALDataType type=GDT_UInt16,int n=8) {
    auto* driver=GetGDALDriverManager()->GetDriverByName("GTiff");
    GDALDatasetUniquePtr ds(driver->Create(name.toUtf8(),n,n,nb,type,nullptr));
    CHECK(ds);
    double gt[]={x,10,0,3300000,0,-10};
    auto sr=parseCrs("32650");
    CHECK(ds->SetSpatialRef(&sr)==CE_None);
    CHECK(ds->SetGeoTransform(gt)==CE_None);
    for (int c=1;c<=nb;++c) {
        QVector<double> raw(n*n);
        for(int i=0;i<raw.size();++i) raw[i]=(type==GDT_Byte?10.:1000.)*c+i;
        raw[0]=0;
        auto* band=ds->GetRasterBand(c);
        CHECK(band->SetNoDataValue(0)==CE_None);
        CHECK(band->RasterIO(GF_Write,0,0,n,n,raw.data(),n,n,GDT_Float64,0,0)==CE_None);
    }
    ds.reset();
    return readRaster(name);
}
}

