#pragma once
#include "core/geo.h"
#include "core/context.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <stdexcept>
#include <cstdio>
#include <cmath>

#define CHECK(x) do {if (!(x)) throw std::runtime_error( \
    QString("%1:%2 check failed: %3").arg(__FILE__).arg(__LINE__).arg(#x).toUtf8().constData());} while (false)
#define FAILS(expr) do {bool failure=false; try { (void)(expr); } catch (const std::exception&) {failure=true;} CHECK(failure);} while (false)

namespace fixture {
using namespace mygis;
inline Geometry geometry(const char* wkt) {
    OGRGeometry* raw=nullptr;
    CHECK(OGRGeometryFactory::createFromWkt(wkt,nullptr,&raw)==OGRERR_NONE);
    return owned(raw);
}
inline VectorData parcels() {
    VectorData d;
    d.crs=asWkt(parseCrs("4326"));
    d.fields={{"地名",OFTString},{"id64",OFTInteger64},{"rate",OFTReal},{"空值",OFTString}};
    d.features={
        {geometry("POLYGON((114 30,114.02 30,114.02 30.02,114 30.02,114 30),(114.005 30.005,114.005 30.015,114.015 30.015,114.015 30.005,114.005 30.005))"),
        {QString("汉口, A"),qint64(9007199254740993LL),2.75,QVariant()},84},
        {geometry("MULTIPOLYGON(((114.03 30,114.04 30,114.04 30.01,114.03 30.01,114.03 30)),((114.05 30,114.06 30,114.06 30.01,114.05 30.01,114.05 30)))"),
        {QString("江岸区"),qint64(2),-0.125,QString("公园")},22}
    };
    return d;
}
inline VectorData points() {
    VectorData d;
    d.crs="EPSG:4326";
    d.fields={{"地名",OFTString}};
    d.features={
        {geometry("POINT(114.001 30.002)"),{QString("北站")}, 15},
        {geometry("POINT(114.01 30.01)"),{QString("水中")}, 42},
        {geometry("POINT(114.055 30.004)"),{QString("南站")}, 53}
    };
    return d;
}
inline void write(const QString& path, const QByteArray& x) {
    QFile f(path); CHECK(f.open(QIODevice::WriteOnly)); CHECK(f.write(x)==x.size());
}
inline QByteArray read(const QString& path) {
    QFile f(path); CHECK(f.open(QIODevice::ReadOnly)); return f.readAll();
}
inline QString realData() { return qEnvironmentVariable("MYGIS_TEST_DATA"); }
}
#define GIS_TESTS(fn) int main(int argc,char** argv) { \
    QCoreApplication app(argc,argv); mygis::initializeGis(); \
    try { fn(); fputs("OK\n",stdout);return 0; } \
    catch(const std::exception& err) {fprintf(stderr,"%s\n",err.what());return 1;} \
}

