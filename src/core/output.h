#pragma once

#include <QDir>
#include <QTemporaryDir>

namespace mygis {
// Stage an entire output dataset (including .dbf/.shx/.prj/.hdr and any other sidecars)
// on the destination volume. No pre-existing file is removed or replaced.
class NewDataset {
    QDir destination;
    QString filename;
    QTemporaryDir temporary;
public:
    explicit NewDataset(const QString& target);
    QString path() const;
    QString folder() const;
    QStringList commit();
};
}

