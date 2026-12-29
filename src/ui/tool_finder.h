#pragma once
#include "ui/catalog.h"
namespace mygis {
struct ToolCategory {
    QString id, label, examples, icon, color;
    QStringList tools;
};
struct TaskStep {
    QString id, instruction;
};
struct TaskPath {
    QString id, title, subtitle, icon, color, intro;
    QVector<TaskStep> steps;
};
const ToolSpec* findTool(const QString& id);
const QVector<ToolCategory>& toolCategories();
const QVector<TaskPath>& taskPaths();
QString intentHint(const QString& input);
} // namespace mygis
