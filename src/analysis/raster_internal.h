#pragma once
#include "analysis/raster.h"
#include "core/context.h"
#include <gdal_priv.h>
#include <cpl_string.h>
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>

namespace mygis::raster_detail {
using Dataset = GDALDatasetUniquePtr;
using Band = GDALRasterBand;
constexpr double missing = std::numeric_limits<double>::quiet_NaN();
[[noreturn]] void fail(QString reason,bool includeGdal=false);
void check(CPLErr error,const char* what);
Dataset openRaster(const QString& path);
// GDAL translates a source without a CRS into an in-memory VRT when the user
// has supplied a CRS in the project. Keep the base dataset alive until that VRT closes.
class RasterInput {
    Dataset native;
    Dataset view;
    bool geolocated=false;
public:
    bool usesLocationArray() const {return geolocated;}
    GDALDataset* source() const {return native.get();}
    RasterInput(const QString& path,const QString& expected={});
    explicit RasterInput(const RasterInfo& info);
    GDALDataset* get() const {return view?view.get():native.get();}
    GDALDataset& operator*() const {return *get();}
    GDALDataset* operator->() const {return get();}
};
Band& getBand(GDALDataset& ds,int id);
struct Grid {
    // 未配准普通图片使用左下角为 (0,0) 的本地像素坐标。
    double gt[6], inverse[6];
    bool hasTransform;

    explicit Grid(GDALDataset& ds) : hasTransform(ds.GetGeoTransform(gt) == CE_None) {
        if (!hasTransform) {
            if (ds.GetGCPCount() || ds.GetMetadata("RPC") || ds.GetMetadata("GEOLOCATION"))
                fail("该影像仅带有控制点、RPC 或定位数组，请先进行几何校正。");
            gt[0] = gt[2] = gt[4] = 0;
            gt[1] = 1;
            gt[3] = ds.GetRasterYSize();
            gt[5] = -1;
        }
        if (!GDALInvGeoTransform(gt, inverse)) fail("栅格地理变换不可逆。");
    }

    QRectF bounds(int w, int h) const {
        QPointF a(gt[0], gt[3]), b = a;
        for (int col : {0, w}) {
            for (int row : {0, h}) {
                double x = gt[0] + col * gt[1] + row * gt[2];
                double y = gt[3] + col * gt[4] + row * gt[5];
                a = {std::min(a.x(), x), std::min(a.y(), y)};
                b = {std::max(b.x(), x), std::max(b.y(), y)};
            }
        }
        return {a, b};
    }
};

inline bool validRect(const QRectF& rect) {
    return rect.isValid() && std::isfinite(rect.left()) && std::isfinite(rect.top())
           && std::isfinite(rect.right()) && std::isfinite(rect.bottom());
}

struct Tile { int x, y, w, h; };

// 统计与运算按块遍历原始分辨率；显示走独立的视口采样流程。
template<typename Function>
void forTiles(GDALDataset& ds, Function fn) {
    const int w = ds.GetRasterXSize(), h = ds.GetRasterYSize();
    for (int y = 0; y < h;) {
        int ny = std::min(512, h - y);
        for (int x = 0; x < w;) {
            int nx = std::min(512, w - x);
            progress();
            fn(Tile{x, y, nx, ny});
            x += nx;
        }
        y += ny;
    }
}


std::vector<double> values(Band& band,Tile tile,int outW=0,int outH=0,bool smooth=false);
QString number(double x);
CPLStringList arguments(const QStringList& args);
Dataset translate(GDALDataset& ds,const QString& output,const QStringList& args);
Dataset warp(GDALDataset& ds,const QString& output,const QStringList& args);
Dataset localGrid(GDALDataset& ds);
constexpr double emptySample=-1.23456789e30;
Dataset numericCopy(GDALDataset& ds,int band,const QString& path,bool calibrate,double multiplier=1);
Dataset terrain(GDALDataset& ds,const QString& path,const RasterJob& job);
Dataset mosaic(GDALDataset& first,const QString& path,const RasterJob& job);
Dataset spatial(GDALDataset& src,const QString& path,const RasterJob& job);
Dataset qualityFilter(GDALDataset& src,const QString& path,const RasterJob& job);
Dataset spectral(GDALDataset& src,const QString& path,const RasterJob& job);
Dataset conversion(GDALDataset& src,const QString& sourcePath,const QString& path,const QString& fmt,const RasterJob& job);
// Verifies every stored sample and mask, without requiring identical transforms.
void verifySamples(const RasterInfo& before,const RasterInfo& after);
bool gridEqual(GDALDataset& a,GDALDataset& b);
QStringList extentArgs(const QRectF& bounds);
QVector<double> atPoint(GDALDataset& ds,const Grid& grid,const QPointF& p,int only=0);
int bucket(double v,double lo,double hi);
struct Stretch {
    double low = 0, high = 255;
    std::array<int, 256> lut{};
    int color(double value, bool equalize) const {
        if (low == high) return 128;
        if (equalize) return lut[bucket(value, low, high)];
        return int(std::clamp((value - low) / (high - low), 0., 1.) * 255. + 0.5);
    }
};


Stretch displayStretch(const QString& path,Band& band,bool equalize,const RasterStyle& style);
}
