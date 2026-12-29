#pragma once
#include <QFrame>
#include <QUuid>
#include <QVector>
#include <QString>
#include <QStringList>
class QLineEdit;
class QVBoxLayout;
class QButtonGroup;
class QScrollArea;
namespace mygis {
struct Project;
enum class Domain {Vector,Raster,Bridge,Workflow};
struct ToolSpec {
    QString id,name,description,icon;
    Domain domain;
    QString keywords;
    QString note;
};
const QVector<ToolSpec>& catalog();
const QVector<ToolSpec>& mapCommands();
const ToolSpec& spec(const QString& id);
int relevance(const QString& query,const QString& title,const QString& keywords,const QString& body);
QVector<const ToolSpec*> matchingTools(const QString& query);
class Toolbox final : public QFrame {
    Q_OBJECT
    QLineEdit* search;
    QVBoxLayout* cards;
    QButtonGroup* filters;
    QScrollArea* scroll;
    const Project& project;
    QString section, context;
    int previousScroll=0;
    QStringList pins, recent;
    void rebuild(bool reset=true);
    void activate(const QString& id);
    void detail(const QString& page);
protected:
    bool eventFilter(QObject*,QEvent*) override;
public:
    explicit Toolbox(const Project& project);
    void sync();
    void focusSearch();
    void showGroup(int index);
signals:
    void open(QString id);
    void chooseLayer(QUuid layer);
    void closePane();
};
}
