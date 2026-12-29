#pragma once
#include "map/layout.h"
#include <QWidget>
namespace mygis {
class LayoutCanvas final:public QWidget{
    Q_OBJECT
    Layout spec;
    QImage image;
    QRectF world;
    QString active,hovered,error;
    double magnification=1;
    QPointF pan;
    enum class Drag{Idle,Move,Resize,Sheet,View,Label};
    Drag operation=Drag::Idle;
    bool snap=true,locating=false,navigating=false;
    int corner=-1;
    bool labeling=false,labelsReady=false;
    QVector<LabelSpot> labelSpots;
    QString focusedLabel;
    int activeSpot()const;
    int hoveredLabel=-1;
    int labelAt(QPointF point)const;
    void paintLabelHandles(QPainter& painter)const;
    QPointF start,delta,before;
    QRectF initial,proposed;
    double snapX=-1,snapY=-1;
    QString hit(QPointF p)const;
    int handle(QPointF p)const;
    QRectF box(const QString& key)const;
    QRectF project(const QRectF& units)const;
    QRectF snapped(QRectF bounds,bool resize);
    void finish();
    void paintEvent(QPaintEvent*)override;
    void mousePressEvent(QMouseEvent*)override;
    void mouseMoveEvent(QMouseEvent*)override;
    void mouseReleaseEvent(QMouseEvent*)override;
    void mouseDoubleClickEvent(QMouseEvent*)override;
    void wheelEvent(QWheelEvent*)override;
    void keyPressEvent(QKeyEvent*)override;
    void leaveEvent(QEvent*)override;
public:
    LayoutCanvas();
    void setPage(Layout layout,QString key);
    void setResult(const LayoutResult& result,const QString& message={});
    void setSnap(bool value){snap=value;update();}
    void locate(bool value);
    void adjustLabels(bool value);
    void invalidateLabels();
    const QVector<LabelSpot>& labels()const{return labelSpots;}
    QRectF labelBox(int index)const{return project(labelSpots.value(index).bounds);}
    void navigate(bool value);
    void zoom(double factor,QPointF around={});
    void reset();
    QRectF pageBounds()const;
    QRectF screenBox(const QString& key)const;
signals:
    void selected(QString id,bool editText);
    void placed(QString id,QRectF bounds);
    void removed(QString id);
    void located(QPointF relative);
    void extentChanged(QRectF view);
    void moveLabel(mygis::LabelSpot spot,QPointF offset);
    void editLabel(mygis::LabelSpot spot);
    void hideLabel(mygis::LabelSpot spot);
    void magnificationChanged(int percent);
    void cancelMode();
};
}
