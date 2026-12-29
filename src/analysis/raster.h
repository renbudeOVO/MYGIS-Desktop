#pragma once

#include "core/model.h"
#include <QImage>
#include <QVector>

namespace mygis {

// 统计的是原始像元值，排除掩膜、NoData 和非有限数值。stddev 为总体标准差。
struct RasterStats {
    double minimum = 0, maximum = 0, mean = 0, stddev = 0;
    quint64 count = 0;
    QVector<quint64> histogram; // [min,max] 等宽 256 桶，最大值记入最后一桶
};

struct RasterJob {
    QString op, output, targetCrs;
    int band = 1, otherBand = 1;
    QString otherPath; // 空串表示使用同一文件
    QString otherCrs;  // 工程为参考图层指定的原始坐标系
    QStringList inputCrs; // 与 paths 顺序一致的源坐标系
    QRectF extent;     // (xmin, ymin, width, height)
    QString extentCrs; // 空串表示原始坐标系
    double scale = 1, offset = 0;
    bool independentB = false;
    double scaleB = 1, offsetB = 0; // A and B can have distinct calibration metadata
    QString resampling = "near";
    double resolution = 0;
    QString format;       // GTiff, COG, ENVI, HFA, AAIGrid, PNG, JPEG
    QString dataType;     // empty means keep original
    QString interleave = "BSQ";
    QStringList paths;    // ordered source files for stack / mosaic
    QVector<int> bandOrder;
    QString formula;
    QVector<double> breaks;
    VectorData mask;
    bool assignNoData = false;
    bool tagNoDataOnly = false; // true = explicitly re-interpret a raw value without remapping samples
    double noData = 0;
    bool scaleToByte = false;
    bool addOverviews = false;
    QString qualityMode; // scl, landsat89, keep, reject
    QVector<int> qualityValues;
    bool alignQuality=false;
    bool calibrate=false; // apply each data band's stored scale and offset
    int components = 0; // PCA, 0 for all
    int classes = 5;
    QString heightUnit="auto";
    double azimuth=315, altitude=45, exaggeration=1;
    bool percentSlope=false;
    bool standardize = false; // spectral operations on stored pixel values
};

// 调用方在主线程初始化一次 GDAL。各接口独立打开只读句柄，可用于后台任务。
// 读取、计算失败抛 std::runtime_error（UTF-8）。所有波段编号从 1 开始。
RasterInfo readRaster(const QString& path);
QStringList subdatasets(const QString& path);
QString resolveRasterPath(const QString& path);
bool sameGrid(const RasterInfo& a, const RasterInfo& b);
VectorData polygonize(const RasterInfo& info,int band,bool eightConnected=false,int minPixels=1,Symbol* symbol=nullptr);
VectorData contours(const RasterInfo& info, int band, double interval);
VectorData zonalStatistics(const RasterInfo& info, int band, const VectorData& polygons);
VectorData samplePoints(const RasterInfo& info, int band, const VectorData& points);
void rasterize(const VectorData& data, const RasterInfo& reference, const QString& output,
               int field = -1, bool allTouched = false);
// mode 可用 auto / rgb / gray / equalize / pseudo，单通道使用 red。
struct RasterLegend {
    QString caption;
    QVector<QPair<QString,QColor>> items;
    QVector<QColor> ramp;
    // Labels stay paired with the actual colour stops, even when reversed.
    QString lowLabel,highLabel;
};
QVector<QPair<QString,QString>> rasterRamps();
QVector<QRgb> colorTable(const QString& name,bool reverse=false);
RasterLegend rasterLegend(const RasterInfo& info,const RasterStyle& style);

QImage renderRaster(const RasterInfo& info, const RasterStyle& style, const QString& mapCrs,
                    const QRectF& view, const QSize& size);
// point 为原始坐标系，越界返回空数组，缺失像元返回 NaN。
QVector<double> sampleRaster(const RasterInfo& info, const QPointF& point);
RasterStats rasterStats(const RasterInfo& info, int band);

// ndvi / add / subtract / multiply / divide 需同网格。坡度、坡向与山影接收已定位的 DEM。
// 地形工具在局部米制投影上计算，应用 DEM 波段定标参数及高度单位。
double heightToMetres(const QString& unit,const QString& choice="auto");
void runRaster(const RasterInfo& info, const RasterJob& job);

} // namespace mygis
