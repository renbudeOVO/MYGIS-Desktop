#pragma once
#include "core/model.h"
#include <QFrame>
class QLabel;
class QListWidget;
class QSlider;
class QLineEdit;
namespace mygis {
class LayersPane final : public QFrame {
    Q_OBJECT
    Project& project;
    QListWidget* list;
    QLineEdit* filter;
    QLabel* count;
    QLabel* description;
    QLabel* opacityText;
    QSlider* opacity;
    bool updating=false;
    void menu(const QPoint& pos);
    void filterItems();
public:
    explicit LayersPane(Project& project);
    void refresh();
    void syncSelection();
    void revealActive();
signals:
    void command(QString action);
    void activate(QUuid id);
    void orderChanged(QVector<QUuid> ids);
    void toggle(QUuid id);
    void opacityChanged(double value);
};
}
