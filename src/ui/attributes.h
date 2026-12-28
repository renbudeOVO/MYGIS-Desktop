#pragma once
#include "core/model.h"
#include <QFrame>
#include <optional>
class QPushButton;
class QTableView;
class QLabel;
class QLineEdit;
class QComboBox;
class QCheckBox;
class QSortFilterProxyModel;

namespace mygis {
class AttributeModel;
class AttributePane final:public QFrame {
    Q_OBJECT
    Layer layer;
    QTableView* view;
    AttributeModel* model;
    QSortFilterProxyModel* proxy;
    QLabel* label;
    QLabel* summary;
    QLineEdit* search;
    QPushButton* markAll;
    QString conditionError;
    QComboBox* fields;
    QComboBox* compare;
    QCheckBox* selected;
    bool syncing=false;
    void filter();
    void updateSummary();
    void sync();
    QVector<int> visibleRows() const;
public:
    AttributePane();
    void setLayer(const Layer* active);
    void showLastColumn();
    std::optional<QSet<int>> restrictedRows(QUuid id) const;
signals:
    void closePane();
    void mark(QUuid id,QVector<int> rows);
    void change(QUuid layer,int row,int col,QVariant v);
    void command(QString action);
};
}
