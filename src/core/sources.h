#pragma once
#include "core/model.h"
namespace mygis {
QJsonObject describeSource(const Layer& layer);
QString describedSubset(QString name,const QString& source);
QStringList changedSource(const Layer& layer,const QJsonObject& saved);
QStringList changedFiles(const Project& project);
}

