#pragma once
#include "core/context.h"
#include "map/renderer.h"
#include "map/snap.h"
#include <QWidget>
#include <QTimer>
#include <QFutureWatcher>
#include <QPolygonF>

class QComboBox;
class QLabel;
class QToolButton;
namespace mygis {
enum class Mode { Explore,Pan,Select,Distance,Area,Point,Line,Polygon,Clip,Vertex,Route };
Geometry pathGeometry(const QPolygonF& shape,Mode mode);
QString instruction(Mode mode);
class Canvas : public QWidget {
    Q_OBJECT
    Project& project;
    Frame frame;
    QFutureWatcher<Frame> worker;
    TaskPtr cancel;
    QTimer debounce,drawNotice;
    // Qt may finish the future before it delivers finished() to this widget.
    bool awaitingFrame=false,showDrawing=false;
    quint64 wanted=0,started=0;
    Mode mode=Mode::Explore;
    QPointF anchor,mouse;
    QRectF startView;
    QPolygonF shape;
    bool panning=false,dragging=false,space=false,finished=false;
    QWidget* nav;
    QWidget* compass;
    QWidget* editAssist=nullptr;
    QComboBox* snapMode=nullptr;
    QLabel* editCaption=nullptr;
    QToolButton* finishPath=nullptr;
    std::optional<Candidate> snapped;
    void syncEditTools();
    void updateSnap(Qt::KeyboardModifiers modifiers);
    void paintSnap(QPainter& painter) const;
    QPointF cursorPoint() const;
    QString measurement;
    QWidget* measureBox=nullptr;
    QComboBox* measureUnit=nullptr;
    QLabel* measureValue=nullptr;
    VectorData measureData;
    void buildMeasureBox();
    void showMeasurement();
    void formatMeasurement();
    QPointF world(QPointF pos) const;
    void beginDraw();
    void track();
    void acceptSketch();
    void setCursorForMode();
    void hit(QPointF screen,Qt::KeyboardModifiers keys);
public:
    explicit Canvas(Project& p,QWidget* parent=nullptr);
    ~Canvas() override;
    void buildEditTools();
    void redraw(bool immediate=false);
    void reset();
    void fit(const QRectF& extent,double padding=.08);
    void zoom(double factor);
    void setMode(Mode tool);
    Mode currentMode() const {return mode;}
    bool idle() const {return !awaitingFrame && !debounce.isActive() && wanted==started;}
    const Frame& currentFrame() const {return frame;}
    QRectF view() const;
    void clearSketch();
signals:
    void positionChanged(QPointF pos);
    void scaleChanged(double metersPerPixel);
    void extentChanged();
    void selection(QUuid layer,QVector<int> rows,bool toggle,bool inspect);
    void sample(QUuid layer,QPointF location);
    void sketch(Geometry geometry);
    void clipRect(QRectF extent);
    void measurementLayer(VectorData data,QString caption);
    void routePoints(QPolygonF stops);
    void vertexEdit(QPointF position,double radius,bool insert);
    void vertexMove(QPointF from,QPointF to,double radius);
    void message(QString text);
    void drawError(QString text);
    void escape();
protected:
    virtual void paintRasterFrame(QPainter& painter,const QTransform& transform) const;
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void keyReleaseEvent(QKeyEvent*) override;
    void focusOutEvent(QFocusEvent*) override;
};
}
