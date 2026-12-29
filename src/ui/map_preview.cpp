#include "ui/map_preview.h"
#include <QColorDialog>
#include <QMouseEvent>
#include <QPainter>
#include <QMenu>
#include <QWheelEvent>
#include <QtConcurrent/QtConcurrentRun>
#include <cmath>
namespace mygis {
MapPreview::MapPreview(){
    setObjectName("mapPreview");setAccessibleName("地图预览");
    setMinimumSize(284,170);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    setCursor(Qt::OpenHandCursor);delay.setSingleShot(true);
    connect(&delay,&QTimer::timeout,this,&MapPreview::start);
    connect(&rendering,&QFutureWatcher<Frame>::finished,this,&MapPreview::complete);
}
MapPreview::~MapPreview(){
    if(token)token->stop=true;
    rendering.waitForFinished();
}
void MapPreview::updateScene(const Project& project,bool resetView){
    auto prior=scene.view;
    scene=project;scene.otherMaps.clear();scene.mapIndex=0;
    home=project.view;
    if(!resetView&&prior.isValid())scene.view=prior;
    else frame={};
    schedule();
}
void MapPreview::reset(){scene.view=home;pan={};schedule();}
void MapPreview::schedule(){
    ++revision;
    if(token)token->stop=true;
    delay.start(60);update();
}
void MapPreview::start(){
    if(busy)return;
    busy=true;started=revision;
    token=std::make_shared<Task>();
    double dpr=std::min(2.,devicePixelRatioF());
    auto dim=size()*dpr;
    if(dim.width()>2600||dim.height()>1900){
        dim.scale(2600,1900,Qt::KeepAspectRatio);dpr=double(dim.width())/std::max(1,width());
    }
    rendering.setFuture(QtConcurrent::run([snapshot=scene,opt=RenderOptions{dim,dpr,scene.background,false,true},
                                          prior=frame.cache,task=token]{
        TaskScope scope(task.get());Frame result;
        try{return mygis::render(snapshot,opt,prior);}
        catch(const Cancelled&){}
        catch(const std::exception& e){result.errors<<QString::fromUtf8(e.what());}
        return result;
    }));
}
void MapPreview::complete(){
    busy=false;
    if(started!=revision){if(!delay.isActive())delay.start(0);return;}
    frame=rendering.result();
    if(!dragging)pan={};update();
    emit finished(frame.labelCount,frame.errors);
}
void MapPreview::paintEvent(QPaintEvent*){
    QPainter p(this);
    p.fillRect(rect(),scene.background);
    if(!frame.image.isNull()){
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(rect().translated(pan),mono?frame.image.convertToFormat(QImage::Format_Grayscale8):frame.image);
    }
    if(busy||delay.isActive()){
        p.setPen(Qt::NoPen);p.setBrush(QColor(245,251,248,231));p.drawRoundedRect(12,12,104,28,6,6);
        p.setPen(QColor("#42665e"));p.drawText(QRect(12,12,104,28),Qt::AlignCenter,"正在更新…");
    }
}
void MapPreview::resizeEvent(QResizeEvent*){schedule();}
void MapPreview::mousePressEvent(QMouseEvent* e){
    if(e->button()!=Qt::LeftButton)return;
    anchor=e->position().toPoint()-pan;dragging=true;setCursor(Qt::ClosedHandCursor);
}
void MapPreview::mouseReleaseEvent(QMouseEvent*){
    if(!dragging)return;
    dragging=false;setCursor(Qt::OpenHandCursor);
    if(pan.isNull())return;
    auto bounds=frame.view.isValid()?frame.view:fitBounds(scene.view,size());
    scene.view=bounds.translated(-pan.x()*bounds.width()/width(),pan.y()*bounds.height()/height());
    schedule();
}
void MapPreview::mouseMoveEvent(QMouseEvent* e){
    if(dragging){pan=e->position().toPoint()-anchor;update();}
}
void MapPreview::mouseDoubleClickEvent(QMouseEvent*){dragging=false;setCursor(Qt::OpenHandCursor);reset();}
void MapPreview::wheelEvent(QWheelEvent* e){
    zoom(std::pow(1.25,e->angleDelta().y()/120.),{e->position().x()/width(),e->position().y()/height()});
    e->accept();
}
void MapPreview::zoom(double factor,QPointF at){
    if(factor<=0||!std::isfinite(factor))return;
    auto bounds=fitBounds(scene.view,size());
    auto extent=bounds.size()/factor;
    if(extent.width()<1.e-9||extent.height()<1.e-9||extent.width()>1.e11)return;
    scene.view=QRectF(bounds.left()+(bounds.width()-extent.width())*at.x(),
                      bounds.top()+(bounds.height()-extent.height())*(1-at.y()),
                      extent.width(),extent.height());
    pan={};schedule();
}
ColorChip::ColorChip(QString name,QColor color,bool allowAuto):title(std::move(name)),automatic(allowAuto){
    setCursor(Qt::PointingHandCursor);setAccessibleName(title);setColor(color);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);setAutoDefault(false);
    connect(this,&QPushButton::clicked,this,[this]{
        auto c=QColorDialog::getColor(current.isValid()?current:QColor("#04786b"),this,title);
        if(c.isValid()){setColor(c);emit changed();}
    });
    if(automatic){
        setToolTip("单击选色，右键恢复自动");
        setContextMenuPolicy(Qt::CustomContextMenu);
        connect(this,&QWidget::customContextMenuRequested,this,[this](QPoint at){
            QMenu menu;auto* clear=menu.addAction("恢复自动颜色");
            if(menu.exec(mapToGlobal(at))==clear){setColor({});emit changed();}
        });
    }
}
void ColorChip::setColor(QColor color){
    current=color;
    QPixmap swatch(76,28);swatch.fill(Qt::transparent);
    QPainter p(&swatch);p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(35,70,77,40),1.5));p.setBrush(current.isValid()?current:Qt::white);
    p.drawRoundedRect(QRect(1,1,74,26),5,5);
    if(!current.isValid()){p.setPen(QPen(QColor("#c25241"),2.5));p.drawLine(4,24,72,4);}
    p.end();
    swatch.setDevicePixelRatio(2.);
    setIcon(QIcon(swatch));setIconSize({38,14});setText(current.isValid()?current.name().toUpper():"自动");
}
}
