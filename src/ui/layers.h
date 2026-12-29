#pragma once
#include "core/maps.h"
#include <QFrame>
class QLabel;
class QTreeWidget;
class QTreeWidgetItem;
class QSlider;
class QLineEdit;
namespace mygis {
class LayersPane final:public QFrame {
    Q_OBJECT
    Project& project;
    QTreeWidget* list;
    QLineEdit* filter;
    QLabel* count;
    QLabel* description;
    QLabel* selection;
    QWidget* soloBar;
    QWidget* activeTools;
    QWidget* controls;
    QLabel* opacityText;
    QSlider* opacity;
    bool updating=false;
    QUuid displayedMap;
    QHash<QUuid,QString> searches;
    QHash<QUuid,int> offsets;
    void syncActions();
    QHash<QUuid,QTreeWidgetItem*> rows;
    void menu(const QPoint& pos,QTreeWidgetItem* target=nullptr);
    void filterItems();
    void orderFromTree();
public:
    explicit LayersPane(Project& project);
    void refresh();
    void syncSelection();
    void revealActive();
    QVector<QUuid> selectedIds() const;
signals:
    void command(QString action);
    void activate(QUuid id);
    void keyRequested(QUuid id,QPoint anchor);
    void orderChanged(mygis::LayerTree tree);
    void manage(QString action,QUuid group,QVector<QUuid> ids,int map);
    void toggle(QUuid id);
    void opacityChanged(double value);
};
} // namespace mygis
