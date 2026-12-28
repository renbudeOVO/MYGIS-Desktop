#pragma once
#include <QVector>
#include <QStringList>
namespace mygis {
struct BatchOptions {
    QStringList files;
    QString folder;
    QString vectorExtension="gpkg";
    QString rasterFormat="GTiff";
    QString interleave="BSQ";
    bool overviews=false;
};
struct BatchItem {
    QString source,destination;
    QStringList notes;
    bool success=false;
};
struct BatchReport {
    QVector<BatchItem> items;
    bool cancelled=false;
};
QString rasterExtension(const QString& format);
BatchReport convertBatch(const BatchOptions& options);
}
