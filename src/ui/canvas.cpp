#include "ui/canvas.h"
#include "core/edit.h"
#include "ui/widgets.h"
#include "core/geo.h"
#include "analysis/vector.h"
#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStackedLayout>
#include <QWheelEvent>
#include <QtConcurrent/QtConcurrentRun>
#include <cmath>

namespace mygis {
namespace {
bool drawing(Mode mode) {
    return mode==Mode::Distance || mode==Mode::Area || mode==Mode::Point ||
           mode==Mode::Line || mode==Mode::Polygon;
}
class Compass : public QWidget {
    double angle=0;
public:
    void setAngle(std::optional<double> a){angle=a.value_or(0);setVisible(a.has_value());update();}
    explicit Compass(QWidget* parent):QWidget(parent) {setFixedSize(54,57);hide();setAttribute(Qt::WA_TransparentForMouseEvents);}
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        QFont f("Segoe UI");f.setPixelSize(12);f.setBold(true);p.setFont(f);
        p.translate(27,29);p.rotate(angle);
        p.save();p.translate(0,-20);p.rotate(-angle);
        QPainterPath letter;letter.addText(-5,4,f,"N");
        p.strokePath(letter,QPen(Qt::white,2.5));p.fillPath(letter,QColor("#264750"));
        p.restore();p.translate(-17,-30);
        p.setPen(QPen(Qt::white,1.8));p.setBrush(QColor("#103840"));
        p.drawPolygon(QPolygonF{{17,16},{28,45},{17,38},{6,45}});
        p.setPen(Qt::NoPen);p.setBrush(QColor("#e9f4f2"));p.drawPolygon(QPolygonF{{17,21},{25,42},{17,37}});
    }
};

void paintScale(QPainter& p,QPointF at,double step) {
    if (!(step>0) || !std::isfinite(step)) return;
    const auto magnitude=std::pow(10.,std::floor(std::log10(step*112)));
    const double q=step*112/magnitude;
    const auto meters=(q<2 ? 1.:q<5 ? 2.:5.)*magnitude;
    const double w=meters/step;
    p.save();p.translate(at);
    p.setPen(Qt::NoPen);p.setBrush(QColor(255,255,255,225));
    p.drawRoundedRect(QRectF(-7,-25,std::max(58.,w)+14,32),5,5);
    p.setPen(QColor("#274651"));
    auto f=p.font();f.setPixelSize(11);f.setWeight(QFont::DemiBold);p.setFont(f);
    p.drawText(QRectF(-4,-24,std::max(66.,w+8),16),Qt::AlignCenter,readableDistance(meters));
    p.setPen(QPen(QColor("#274651"),1.6));
    p.drawPolyline(QPolygonF{{0,-6},{0,0},{w,0},{w,-6}});
    p.drawLine(QPointF(w/2,0),QPointF(w/2,-3));
    p.restore();
}
}

Geometry pathGeometry(const QPolygonF& shape, Mode mode) {
    if(shape.isEmpty()) problem("请先在地图上标记位置。");
    if(mode==Mode::Point) return owned(new OGRPoint(shape[0].x(),shape[0].y()));
    if(mode==Mode::Line || mode==Mode::Distance) {
        if(shape.size()<2) problem("请至少绘制两个不同的点。");
        auto g=std::make_unique<OGRLineString>();
        for(auto pt:shape) g->addPoint(pt.x(),pt.y());
        return owned(g.release());
    }
    if(shape.size()<3) problem("请至少绘制三个点。");
    OGRLinearRing ring;
    for(auto pt:shape) ring.addPoint(pt.x(),pt.y());
    ring.closeRings();
    auto poly=std::make_unique<OGRPolygon>();poly->addRing(&ring);
    if(!poly->IsValid() || poly->get_Area()<=0) problem("边界发生交叉或没有面积，请调整顶点。");
    return owned(poly.release());
}
QString instruction(Mode mode) {
    switch(mode) {
    case Mode::Explore:return "单击查看属性，拖动平移，滚轮缩放";
    case Mode::Pan:return "拖动地图平移，滚轮缩放";
    case Mode::Select:return "拖框选择当前图层，按 Ctrl 可加选或取消";
    case Mode::Distance:case Mode::Area:return "单击添加节点，双击结束 · 右键撤回 · Esc 清除";
    case Mode::Point:return "单击地图添加点，Esc 完成";
    case Mode::Line:case Mode::Polygon:return "单击绘制 · 双击或回车完成 · 右键撤回";
    case Mode::Clip:return "在地图上拖框选择裁剪范围";
    case Mode::Route:return "点起点和终点 · Shift 加途经点 · 右键撤回 · Esc 退出";
    case Mode::Vertex:return "拖动顶点 · 双击边线插点 · 右击顶点删除 · Ctrl 临时捕捉";
    }
    return {};
}

Canvas::Canvas(Project& p,QWidget* parent) : QWidget(parent),project(p) {
    setMouseTracking(true);setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(240,180);setObjectName("mapCanvas");
    setAttribute(Qt::WA_OpaquePaintEvent);
    debounce.setSingleShot(true);
    drawNotice.setSingleShot(true);drawNotice.setInterval(320);
    connect(&drawNotice,&QTimer::timeout,this,[this]{
        if(!idle()){showDrawing=true;update();}
    });
    connect(&debounce,&QTimer::timeout,this,&Canvas::beginDraw);
    connect(&worker,&QFutureWatcher<Frame>::finished,this,[this] {
        awaitingFrame=false;
        if (wanted!=started) {if(!debounce.isActive()) debounce.start(0);return;}
        drawNotice.stop();showDrawing=false;
        auto next=worker.result();
        if (!next.image.isNull()) frame=std::move(next);
        else {frame.image={};frame.cache.clear();frame.errors=next.errors;}
        emit drawError(frame.errors.join("\n"));
        static_cast<Compass*>(compass)->setAngle(frame.image.isNull()?std::nullopt:frame.trueNorth);
        emit scaleChanged(frame.metersPerPixel);
        update();
    });
    nav=panel("floating");nav->setParent(this);
    auto* buttons=column(nav,3,1);
    auto* in=tool("plus",{},"放大");auto* out=tool("minus",{},"缩小");
    auto* home=tool("zoom",{},"显示全部图层");
    for(auto* b:{in,out,home}) {b->setFixedSize(31,32);buttons->addWidget(b);}
    nav->adjustSize();
    connect(in,&QToolButton::clicked,this,[this]{zoom(1.5);});
    connect(out,&QToolButton::clicked,this,[this]{zoom(1/1.5);});
    connect(home,&QToolButton::clicked,this,[this] {
        try {fit(allBounds(project));} catch(const std::exception& ex) {emit message(QString::fromUtf8(ex.what()));}
    });
    compass=new Compass(this);
    buildMeasureBox();
}
Canvas::~Canvas() {
    if (cancel) cancel->stop=true;
    worker.waitForFinished();
}
void Canvas::reset() {
    clearSketch();frame=Frame{};
    dragging=panning=false;
    if(!project.layers.isEmpty() && !project.view.isValid()) project.view=fitBounds(allBounds(project),size(),.08);
    redraw(true);
}

QRectF Canvas::view() const {
    return fitBounds(project.view,size());
}
QPointF Canvas::world(QPointF pos) const {
    return toScreen(view(),size()).inverted().map(pos);
}
void Canvas::redraw(bool immediate) {
    snapped.reset();++wanted;
    if (cancel) cancel->stop=true;
    debounce.start(immediate?0:65);update();
}
void Canvas::beginDraw() {
    if(awaitingFrame)return;
    started=wanted;
    if (project.layers.isEmpty()) {
        drawNotice.stop();showDrawing=false;
        frame={};compass->hide();emit scaleChanged(0);emit drawError({});update();return;
    }
    const double dpr=devicePixelRatioF();
    RenderOptions options{size()*dpr,dpr};options.background=project.background;
    Project scene=project;scene.view=view();
    cancel=std::make_shared<Task>();
    awaitingFrame=true;
    if(!showDrawing&&!drawNotice.isActive())drawNotice.start();
    worker.setFuture(QtConcurrent::run([scene,options,cache=frame.cache,ctx=cancel]() {
        TaskScope task(ctx.get());
        try { return mygis::render(scene,options,cache); }
        catch(const Cancelled&) {return Frame{};}
        catch(const std::exception& e) {Frame fail;fail.errors<<QString::fromUtf8(e.what());return fail;}
    }));
}

void Canvas::fit(const QRectF& r,double padding) {
    if (!r.isValid()) return;
    project.view=fitBounds(r,size(),padding);
    redraw();emit extentChanged();
}
void Canvas::zoom(double factor) {
    if(project.layers.isEmpty() || factor<=0) return;
    auto rect=view();
    const auto center=rect.center();
    rect.setSize(rect.size()/factor);
    rect.moveCenter(center);
    if(rect.width()>1e-10 && rect.width()<1e13) fit(rect,0);
}
void Canvas::setMode(Mode next) {
    clearSketch();
    mode=next;syncEditTools();
    setCursorForMode();
    setFocus();
    emit message(instruction(mode));
}
void Canvas::clearSketch() {
    shape.clear();measurement.clear();measureData={};finished=false;
    snapped.reset();measureBox->hide();syncEditTools();update();
}
void Canvas::setCursorForMode() {
    if (panning) setCursor(Qt::ClosedHandCursor);
    else if (mode==Mode::Pan || space) setCursor(Qt::OpenHandCursor);
    else if (mode==Mode::Explore) setCursor(Qt::ArrowCursor);
    else setCursor(Qt::CrossCursor);
}

void Canvas::resizeEvent(QResizeEvent*) {
    syncEditTools();
    nav->move(width()-nav->width()-15,78);
    compass->move(width()-compass->width()-6,13);
    redraw();
}
void Canvas::paintRasterFrame(QPainter& painter,const QTransform& transform)const{
    painter.drawImage(transform.mapRect(frame.view),frame.image);
}
void Canvas::paintEvent(QPaintEvent*) {
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(),QColor("#f3f4ee"));
    auto tx=toScreen(view(),size());
    if (!frame.image.isNull() && !project.layers.isEmpty()) {
        p.setRenderHint(QPainter::SmoothPixmapTransform,true);
        paintRasterFrame(p,tx);
        paintScale(p,{25.,double(height()-20)},frame.metersPerPixel*devicePixelRatioF()*view().width()/frame.view.width());
    } else if(project.layers.isEmpty()) {
        p.fillRect(rect(),QColor("#f2f6f6"));
        p.setPen(QPen(QColor("#dbe5e7"),1.2));
        for(int x=12;x<width();x+=24) for(int y=12;y<height();y+=24)p.drawPoint(x,y);
    }
    if (dragging && (mode==Mode::Select||mode==Mode::Clip) && !panning) {
        p.setBrush(QColor(10,144,128,32));p.setPen(QPen(QColor("#088578"),1.5,Qt::DashLine));
        p.drawRect(QRectF(anchor,mouse).normalized());
    }
    auto cursorScreen=snapped?tx.map(snapped->position):mouse;
    if(mode==Mode::Vertex) {
        auto draw=frame.cache.value(project.active);
        if(draw)for(const auto& layer:std::as_const(project.layers)) {
            if(layer.id!=project.active||!layer.shown()||layer.opacity<=0||layer.selected.size()!=1||
               draw->source.features.constData()!=layer.data.features.constData())continue;
            int i=*layer.selected.cbegin();
            if(i<0||i>=draw->map.features.size())continue;
            p.setPen(QPen(QColor("#db582a"),1.5));p.setBrush(Qt::white);
            try {
                const auto nodes=vertices(draw->map.features.at(i).geom);
                for(auto pt:nodes) {
                    auto xy=tx.map(pt);
                    if(rect().contains(xy.toPoint()))p.drawEllipse(xy,4.1,4.1);
                }
            }catch(const std::exception&) {}
        }
    }
    if(mode==Mode::Vertex && dragging && !panning) {
        p.setPen(QPen(QColor("#e16e37"),2,Qt::DashLine));p.drawLine(anchor,cursorScreen);
    }
    if(!shape.isEmpty()) {
        auto points=tx.map(shape);
        if (!finished && !panning) points << cursorScreen;
        p.setPen(QPen(QColor("#ed642c"),2.4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.setBrush(QColor(245,122,56,62));
        if(mode==Mode::Route)p.setPen(QPen(QColor("#37596b"),1.4,Qt::DashLine));
        if ((mode==Mode::Polygon || mode==Mode::Area) && points.size()>2) p.drawPolygon(points);
        else p.drawPolyline(points);
        p.setBrush(Qt::white);
        for(int i=0;i<shape.size();++i) p.drawEllipse(points.at(i),3.8,3.8);
        if(mode==Mode::Route)for(int i=0;i<shape.size();++i) {
            auto pos=points[i];
            p.setPen(QPen(Qt::white,2));p.setBrush(QColor("#007b70"));p.drawEllipse(pos,11,11);
            p.drawText(QRectF(pos.x()-12,pos.y()-12,24,24),Qt::AlignCenter,i?QString::number(i):"起");
        }
        if (!measurement.isEmpty() && !measureBox->isVisible()) {
            int w=p.fontMetrics().horizontalAdvance(measurement)+22;
            p.setPen(Qt::NoPen);p.setBrush(QColor("#143d46"));
            QRect area((width()-w)/2,height()-62,w,32);
            p.drawRoundedRect(area,6,6);
            p.setPen(Qt::white);p.drawText(area,Qt::AlignCenter,measurement);
        }
    }
    paintSnap(p);
    if(showDrawing){
        const QString hint=frame.image.isNull()?"正在绘制地图…":"正在更新地图…";
        int w=p.fontMetrics().horizontalAdvance(hint)+22;
        QRect area(width()-w-13,height()-40,w,27);
        p.setPen(Qt::NoPen);p.setBrush(QColor(23,60,68,225));p.drawRoundedRect(area,6,6);
        p.setPen(Qt::white);p.drawText(area,Qt::AlignCenter,hint);
    }
}


void Canvas::hit(QPointF screen,Qt::KeyboardModifiers keys) {
    const bool toggle=keys.testFlag(Qt::ControlModifier)||keys.testFlag(Qt::ShiftModifier);
    const bool boxSelect=mode==Mode::Select && (anchor-screen).manhattanLength()>5;
    const auto point=world(screen);
    auto find=[&](const Layer& l)->bool {
        if(!l.shown()||l.opacity<=0) return false;
        if(l.raster) {
            if(mode==Mode::Explore && layerExtent(l,project.crs).contains(point)) {
                emit sample(l.id,point);return true;
            }
            return false;
        }
        auto d=frame.cache.value(l.id);
        if(!d || d->source.features.constData()!=l.data.features.constData() || d->mapCrs!=project.crs ||
             d->source.crs!=l.data.crs) return false;
        QVector<int> hits;
        if (boxSelect) hits=selectBox(*d,QRectF(world(anchor),point).normalized());
        else {
            const double radius=std::max(6.,l.symbol.pointSize+3)*view().width()/width();
            hits=pick(*d,point,radius);
            if (hits.size()>1) hits.resize(1);
        }
        if (hits.isEmpty()) return false;
        emit selection(l.id,hits,toggle,!boxSelect && mode==Mode::Explore);
        return true;
    };
    try {
        for (const auto& l:project.layers) if(l.id==project.active && find(l))return;
        if(mode==Mode::Explore) for (const auto& l:project.layers)
            if (l.id!=project.active && find(l)) return;
        if(!toggle) emit selection(project.active,{},false,false);
        emit message("当前位置未命中可见要素。");
    } catch (const std::exception& e) {emit message(QString::fromUtf8(e.what()));}
}
void Canvas::track() {
    if(mode!=Mode::Distance && mode!=Mode::Area) return;
    if(!finished)measureBox->hide();
    measureData={};
    auto sample=shape;
    if(!finished && (sample.isEmpty() || sample.last()!=cursorPoint())) sample << cursorPoint();
    if (sample.size()<2 || (mode==Mode::Area && sample.size()<3)) {measurement.clear();return;}
    try {
        auto geom=pathGeometry(sample,mode);
        if (project.crs.isEmpty()) {
            measurement=QString::number(mode==Mode::Area?geom->toPolygon()->get_Area():geom->toLineString()->get_Length(),'g',7)
                  +(mode==Mode::Area?" 平方图层单位":" 图层单位");
            return;
        }
        VectorData temp;temp.crs=project.crs;temp.features.append({geom,{},1});
        auto result=analyzeVector("geometry",temp);
        if(finished) {
            if(mode==Mode::Area) {
                double area=result.features.first().values[1].toDouble();
                result.fields.append({"公顷",OFTReal});result.fields.append({"亩",OFTReal});
                result.features[0].values<<area/10000.<<area*.0015;
            }
            measureData=result;
            showMeasurement();
        }
        const auto& v=result.features[0].values;
        measurement=mode==Mode::Area ? "面积 "+readableArea(v[1].toDouble())+"  ·  周长 "+readableDistance(v[0].toDouble())
                                     : "总长 "+readableDistance(v[0].toDouble());
    } catch (const std::exception& e) {measurement=QString::fromUtf8(e.what());}
}

void Canvas::buildMeasureBox() {
    measureBox=panel("floating");measureBox->setParent(this);measureBox->move(14,14);
    auto* body=column(measureBox,11,7);
    auto* top=row();
    top->addWidget(text("椭球测量","label"));top->addStretch();
    measureUnit=new QComboBox;measureUnit->setObjectName("measureUnit");
    measureUnit->setMinimumWidth(102);
    top->addWidget(measureUnit);body->addLayout(top);
    measureValue=text({},"heading");measureValue->setObjectName("measureResult");
    measureValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
    body->addWidget(measureValue);
    auto* foot=row();
    auto* copy=button("复制");auto* save=button("存为图层",{},"primary");auto* clear=button("清除");
    foot->addWidget(copy);foot->addWidget(save);foot->addWidget(clear);body->addLayout(foot);
    connect(copy,&QPushButton::clicked,this,[this]{
        QApplication::clipboard()->setText(measureValue->text());emit message("测量结果已复制。");
    });
    connect(clear,&QPushButton::clicked,this,[this]{clearSketch();setFocus();emit message(instruction(mode));});
    connect(save,&QPushButton::clicked,this,[this]{
        if(!measureData.features.isEmpty())emit measurementLayer(measureData,measureValue->text().section('\n',0,0));
    });
    connect(measureUnit,&QComboBox::currentIndexChanged,this,&Canvas::formatMeasurement);
    measureBox->hide();
}
void Canvas::showMeasurement() {
    {
        QSignalBlocker block(measureUnit);
        measureUnit->clear();
        measureUnit->addItems(mode==Mode::Area?QStringList{"平方米","公顷","亩","平方千米"}:
                                               QStringList{"米","千米","英尺","海里"});
        measureUnit->setCurrentIndex(0);
    }
    formatMeasurement();measureBox->show();measureBox->raise();
}
void Canvas::formatMeasurement() {
    if(measureData.features.isEmpty()||measureUnit->currentIndex()<0)return;
    const auto& values=measureData.features[0].values;
    const double factorsArea[]={1.,.0001,.0015,.000001};
    const double factorsLine[]={1.,.001,1./.3048,1./1852.};
    const bool area=mode==Mode::Area;
    double value=values[area?1:0].toDouble()*(area?factorsArea:factorsLine)[measureUnit->currentIndex()];
    QString amount=QString::number(value,'f',value>=1000.?2:4);
    if(amount.size()>14 || (value>0&&value<.0001))amount=QString::number(value,'g',8);
    auto summary=QString(area?"面积  ":"总长  ")+amount+" "+measureUnit->currentText();
    if(area)summary+="\n周长  "+readableDistance(values[0].toDouble());
    measureValue->setText(summary);
    measureBox->adjustSize();
}
void Canvas::acceptSketch() {
    if(mode==Mode::Route){
        if(shape.size()>=2) {auto ordered=shape;clearSketch();emit routePoints(ordered);}
        return;
    }
    if (shape.isEmpty()) return;
    try {
        auto g=pathGeometry(shape,mode);
        if(mode==Mode::Area||mode==Mode::Distance) {
            finished=true;snapped.reset();syncEditTools();track();emit message(measurement+"   ·   单击重新测量");update();
        } else {clearSketch();emit sketch(g);}
    } catch(const std::exception& e) {emit message(QString::fromUtf8(e.what()));}
}

void Canvas::mousePressEvent(QMouseEvent* e) {
    setFocus();anchor=mouse=e->position();startView=view();
    if (e->button()==Qt::RightButton) {
        if(mode==Mode::Vertex){emit vertexEdit(world(mouse),9.*view().width()/width(),false);return;}
        if(!shape.isEmpty()) {shape.removeLast();finished=false;syncEditTools();track();update();}
        return;
    }
    dragging=e->button()==Qt::LeftButton || e->button()==Qt::MiddleButton;
    panning=dragging&&(e->button()==Qt::MiddleButton || e->modifiers().testFlag(Qt::AltModifier) ||
                        space || mode==Mode::Pan);
    setCursorForMode();
}
void Canvas::mouseMoveEvent(QMouseEvent* e) {
    mouse=e->position();
    if (dragging && mode==Mode::Explore && (mouse-anchor).manhattanLength()>4) panning=true;
    if (panning && dragging && !project.layers.isEmpty()) {
        auto delta=mouse-anchor;
        project.view=startView.translated(-delta.x()*startView.width()/width(),delta.y()*startView.height()/height());
        setCursorForMode();
    }
    const bool prior=snapped.has_value();
    updateSnap(e->modifiers());
    emit positionChanged(cursorPoint());
    if(prior||snapped)update();
    if (!panning && !shape.isEmpty() && !finished) track();
    if(dragging||!shape.isEmpty())update();
}
void Canvas::mouseReleaseEvent(QMouseEvent* e) {
    if(!dragging)return;
    const bool pan=panning;
    mouse=e->position();dragging=panning=false;setCursorForMode();
    if (pan) {redraw(true);emit extentChanged();return;}
    if (e->button()!=Qt::LeftButton) return;
    if (mode==Mode::Select || mode==Mode::Explore) hit(mouse,e->modifiers());
    else if(drawing(mode)) {
        if (finished) clearSketch();
        updateSnap(e->modifiers());
        auto point=cursorPoint();
        if(shape.isEmpty()||shape.back()!=point) shape<<point;
        if(mode==Mode::Point)acceptSketch();
        else track();
    } else if(mode==Mode::Route) {
        shape<<world(mouse);
        if(shape.size()>1 && !e->modifiers().testFlag(Qt::ShiftModifier)) {
            auto ordered=shape;clearSketch();emit routePoints(ordered);
        }else emit message("请点击终点，按住 Shift 添加途经点，右键撤回。");
    } else if(mode==Mode::Clip) {
        auto r=QRectF(world(anchor),world(mouse)).normalized();
        if(r.isValid()) emit clipRect(r);else emit message("请按住鼠标左键拖出裁剪范围。");
    } else if(mode==Mode::Vertex && (anchor-mouse).manhattanLength()>1) {
        dragging=true;updateSnap(e->modifiers());dragging=false;auto point=cursorPoint();snapped.reset();
        emit vertexMove(world(anchor),point,10.*view().width()/width());
    }
    update();
}
void Canvas::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button()!=Qt::LeftButton) return;
    if(mode==Mode::Vertex){dragging=false;emit vertexEdit(world(e->position()),8.*view().width()/width(),true);}
    else if (drawing(mode)) acceptSketch();
    else if(mode==Mode::Pan || mode==Mode::Explore) zoom(1.6);
}
void Canvas::wheelEvent(QWheelEvent* e) {
    if (project.layers.isEmpty()) return;
    const double factor=std::pow(1.28,std::clamp(e->angleDelta().y()/120.,-6.,6.));
    const auto p=world(e->position());auto r=view();
    QRectF scaled(p+(r.topLeft()-p)/factor,r.size()/factor);
    if (scaled.width()>1e-10 && scaled.width()<1e13) fit(scaled,0);
    e->accept();
}
void Canvas::keyPressEvent(QKeyEvent* e) {
    if(e->key()==Qt::Key_Control){updateSnap(Qt::ControlModifier);update();return;}
    if(e->key()==Qt::Key_Escape) {clearSketch();emit escape();return;}
    if(e->key()==Qt::Key_Space) {space=true;snapped.reset();setCursorForMode();update();return;}
    if(e->key()==Qt::Key_Return || e->key()==Qt::Key_Enter) {acceptSketch();return;}
    if(e->key()==Qt::Key_Backspace && !shape.isEmpty()) {shape.removeLast();finished=false;syncEditTools();track();update();return;}
    if(e->key()==Qt::Key_Plus||e->key()==Qt::Key_Equal) {zoom(1.5);return;}
    if(e->key()==Qt::Key_Minus) {zoom(1/1.5);return;}
    QWidget::keyPressEvent(e);
}
void Canvas::keyReleaseEvent(QKeyEvent* e) {
    if(e->key()==Qt::Key_Control){updateSnap({});update();return;}
    if(e->key()==Qt::Key_Space && !e->isAutoRepeat()) {space=false;setCursorForMode();}
    else QWidget::keyReleaseEvent(e);
}
void Canvas::focusOutEvent(QFocusEvent* e) {
    snapped.reset();space=panning=dragging=false;setCursorForMode();QWidget::focusOutEvent(e);
}
} // namespace mygis
