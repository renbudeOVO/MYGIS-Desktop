#pragma once
#include <QFrame>
#include <QVector>
#include <QString>
class QLineEdit;
class QVBoxLayout;
class QButtonGroup;
namespace mygis {
enum class Domain {Vector,Raster,Bridge,Workflow};
struct ToolSpec {
    QString id,name,description,icon;
    Domain domain;
    QString keywords;
    QString note;
};
const QVector<ToolSpec>& catalog();
const ToolSpec& spec(const QString& id);
class Toolbox final : public QFrame {
    Q_OBJECT
    QLineEdit* search;
    QVBoxLayout* cards;
    QButtonGroup* filters;
    void rebuild();
public:
    Toolbox();
    void focusSearch();
    void showGroup(int index);
signals:
    void open(QString id);
    void closePane();
};
}
