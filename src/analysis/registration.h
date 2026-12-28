#pragma once

#include "core/model.h"
#include <QSize>
#include <array>

namespace mygis {
// Coordinates refer to continuous GDAL pixel corners. The first cell centre is (0.5,0.5).
struct TiePoint {
    QPointF pixel, target;
    bool check = false; // independent holdout, excluded from all fitting decisions
};
struct Registration {
    QSize size;
    QString crs;
    QVector<TiePoint> points;
};
struct AffineFit {
    std::array<double,6> transform{};
    QVector<double> residuals; // inverse-transformed error in pixels, in input order
    int controls=0, checks=0;
    double rmse=0, checkRmse=0, maximum=0;
    bool reflected=false;
    QStringList warnings;
    QPointF map(QPointF pixel) const;
    QString summary() const;
};
AffineFit fitRegistration(const Registration& input);
void saveRegistration(const Registration& input,const QString& path);
Registration readRegistration(const QString& path,QSize expected);
AffineFit registerImage(const RasterInfo& image,const Registration& input,const QString& output);
} // namespace mygis
