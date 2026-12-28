#pragma once
#include "core/model.h"

class OGRSpatialReference;
namespace mygis {
OGRSpatialReference metricCrs(const VectorData& a,const VectorData* b=nullptr);

// 输入为实际参加分析的要素。不会改写原图层。结果的 CRS 与 A 一致，重投影除外。
// geometry、hull、envelope、centroid、surface、repair、explode 无参数。
// buffer、simplify 的 param 单位为米。dissolve 可用 text 指定分组字段。
// reproject 用 text 指定目标 EPSG 代码。以下操作必须指定 B：
// intersection、clip、difference、union（整体融合）、select、within、count、nearest。
// 失败及结果为空时抛出带 UTF-8 说明的 std::runtime_error。
VectorData analyzeVector(const QString& op, const VectorData& a,
                         const VectorData* b = nullptr, double param = 0,
                         const QString& text = {});

// 新建 .gpkg / .shp / .geojson / .json / .csv 文件。不会替换既有文件或同名配套文件。
void exportVector(const VectorData& data, const QString& path);

} // namespace mygis
