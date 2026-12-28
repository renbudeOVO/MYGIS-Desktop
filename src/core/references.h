#pragma once
#include <QString>
#include <QVector>
#include <QPointF>

namespace mygis {
struct ReferenceEntry {
    QString code,name,aliases,area,searchable;
    bool projected=false;
    bool hasBounds=false;
    double west=0,south=0,east=0,north=0;
    bool covers(QPointF wgs84) const;
};
const QVector<ReferenceEntry>& referenceCatalog();
QVector<int> referenceSearch(const QString& query,int kind=0); // 0 all, 1 geographic, 2 projected
int utmFor(QPointF longitudeLatitude);
double coordinateValue(const QString& text,bool geographic,bool horizontal);
QString sexagesimal(double degrees,bool horizontal);
}

