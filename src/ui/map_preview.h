#pragma once
#include "core/context.h"
#include "map/renderer.h"
#include <QWidget>
#include <QFutureWatcher>
#include <QTimer>
#include <QPushButton>
namespace mygis {
class MapPreview final:public QWidget {
    Q_OBJECT
    QFutureWatcher<Frame> rendering;
    QTimer delay;
    TaskPtr token;
    Frame frame;
    Project scene;
    QRectF home;
    int revision=0,started=0;
    bool busy=false,dragging=false,mono=false;
    QPoint anchor,pan;
    void schedule();
    void start();
    void complete();
    void paintEvent(QPaintEvent*)override;
    void resizeEvent(QResizeEvent*)override;
    void mousePressEvent(QMouseEvent*)override;
    void mouseMoveEvent(QMouseEvent*)override;
    void mouseReleaseEvent(QMouseEvent*)override;
    void mouseDoubleClickEvent(QMouseEvent*)override;
    void wheelEvent(QWheelEvent*)override;
public:
    MapPreview();
    ~MapPreview()override;
    void updateScene(const Project& project,bool reset=false);
    void reset();
    void zoom(double factor,QPointF at={.5,.5});
    bool idle()const{return !busy&&!delay.isActive()&&revision==started;}
    void grayscale(bool on){mono=on;update();}
signals:
    void finished(int labels,QStringList errors);
};
class ColorChip final:public QPushButton{
    Q_OBJECT
    QColor current;
    QString title;
    bool automatic;
public:
    ColorChip(QString name,QColor color,bool allowAuto=false);
    QSize minimumSizeHint()const override{
        auto s=QPushButton::minimumSizeHint();s.setWidth(qMin(s.width(),108));return s;
    }
    void setColor(QColor color);
    QColor color()const{return current;}
signals:
    void changed();
};
}
