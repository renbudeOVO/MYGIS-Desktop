#include "ui/layout_canvas.h"
#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <array>
#include <cmath>
namespace mygis {
namespace {
std::array<QPointF,8> handles(const QRectF& r){
    return {r.topLeft(),{r.center().x(),r.top()},r.topRight(),{r.right(),r.center().y()},
            r.bottomRight(),{r.center().x(),r.bottom()},r.bottomLeft(),{r.left(),r.center().y()}};
}
}
LayoutCanvas::LayoutCanvas(){
    setObjectName("layoutCanvas");setMinimumSize(350,260);setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    setAccessibleName("地图排版画布。拖动元素，方向键微调，双击编辑。");
}
void LayoutCanvas::setPage(Layout layout,QString key){
    const bool resetPage=layout.plain!=spec.plain||layout.paper!=spec.paper||layout.portrait!=spec.portrait;
    spec=std::move(layout);active=std::move(key);update();
    if(resetPage)reset();
}
void LayoutCanvas::setResult(const LayoutResult& result,const QString& message){
    image=result.image;world=result.mapView;error=message;
    labelSpots=result.spots;labelsReady=message.isEmpty();hoveredLabel=-1;
    if(activeSpot()<0)focusedLabel.clear();
    update();
}
void LayoutCanvas::invalidateLabels(){
    labelsReady=false;hoveredLabel=-1;
    if(operation==Drag::Label)finish();
}
void LayoutCanvas::adjustLabels(bool value){
    labeling=value;hoveredLabel=-1;hovered.clear();focusedLabel.clear();
    if(labeling){navigating=false;locating=false;}
    if(operation==Drag::Label)finish();
    setCursor(labeling?Qt::CrossCursor:Qt::ArrowCursor);update();
}
int LayoutCanvas::activeSpot()const{
    if(!labeling||focusedLabel.isEmpty())return -1;
    for(int i=0;i<labelSpots.size();++i)if(labelSpots[i].key==focusedLabel)return i;
    return -1;
}
int LayoutCanvas::labelAt(QPointF point)const{
    if(!labelsReady||!labeling)return -1;
    const auto sheet=pageBounds();
    const auto pos=(point-sheet.topLeft())*(sheetSize(spec).width()/sheet.width());
    for(int i=int(labelSpots.size())-1;i>=0;--i)
        if(labelSpots.at(i).bounds.adjusted(-1,-1,1,1).contains(pos))return i;
    return -1;
}
void LayoutCanvas::paintLabelHandles(QPainter& p)const{
    if(!labelsReady)return;
    p.save();p.setClipRect(screenBox("map"));
    auto sheet=pageBounds();
    const double scale=sheet.width()/sheetSize(spec).width();
    p.setBrush(Qt::NoBrush);
    for(int i=0;i<labelSpots.size();++i){
        const auto& mark=labelSpots.at(i);
        const QRectF area(sheet.topLeft()+mark.bounds.topLeft()*scale,mark.bounds.size()*scale);
        if(!area.intersects(rect()))continue;
        const bool current=i==hoveredLabel||mark.key==focusedLabel;
        if(!current&&!spec.labelEdits.contains(mark.key)){
            p.setPen(QPen(QColor(11,111,102,133),1,Qt::DotLine));p.drawLine(area.bottomLeft(),area.bottomRight());continue;
        }
        p.setPen(QPen(current?QColor("#087863"):QColor("#9c5a40"),current?1.7:1.2));
        p.drawRoundedRect(area,2,2);
    }
    if(operation==Drag::Label&&hoveredLabel>=0&&hoveredLabel<labelSpots.size()){
        const auto& mark=labelSpots.at(hoveredLabel);
        const auto box=project(mark.bounds).translated(delta);
        const auto anchor=sheet.topLeft()+mark.anchor*scale;
        p.setPen(QPen(QColor("#116a66"),1.2,Qt::DashLine));p.drawLine(anchor,box.center());
        p.setBrush(QColor(255,255,255,229));p.drawRoundedRect(box,3,3);
        auto f=p.font();f.setPixelSize(std::clamp(int(box.height()*.6),8,58));f.setBold(true);
        p.setFont(f);p.setPen(QColor("#15504c"));p.drawText(box,Qt::AlignCenter,mark.text);
    }
    p.restore();
}
void LayoutCanvas::locate(bool value){
    locating=value;
    if(value)navigating=false;
    setCursor(locating?Qt::CrossCursor:navigating?Qt::OpenHandCursor:Qt::ArrowCursor);
}
void LayoutCanvas::navigate(bool value){
    navigating=value;
    if(value)locating=false;
    setCursor(navigating?Qt::OpenHandCursor:locating?Qt::CrossCursor:Qt::ArrowCursor);
}
void LayoutCanvas::zoom(double factor,QPointF around){
    if(around.isNull())around=rect().center();
    auto previous=pageBounds();
    magnification=std::clamp(magnification*factor,.45,4.);
    auto target=pageBounds();
    pan+=(around-previous.center())*(1-target.width()/previous.width());
    update();emit magnificationChanged(qRound(magnification*100));
}
void LayoutCanvas::reset(){
    pan={};magnification=1;update();emit magnificationChanged(100);
}
QRectF LayoutCanvas::pageBounds()const{
    auto ideal=spec.plain&&!image.isNull()?QSizeF(image.size()):sheetSize(spec);
    auto dim=ideal.scaled(QSizeF(width()-55,height()-55),Qt::KeepAspectRatio)*magnification;
    QRectF r({},dim);r.moveCenter(QRectF(rect()).center()+pan);return r;
}
QRectF LayoutCanvas::box(const QString& key)const{
    for(const auto& part:layoutParts(spec))if(part.key==key&&part.enabled)return part.bounds;
    return {};
}
QRectF LayoutCanvas::project(const QRectF& r)const{
    if(!r.isValid())return {};
    auto sheet=pageBounds();auto k=sheet.width()/sheetSize(spec).width();
    return {sheet.topLeft()+r.topLeft()*k,r.size()*k};
}
QRectF LayoutCanvas::screenBox(const QString& key)const{return project(box(key));}
QString LayoutCanvas::hit(QPointF at)const{
    const auto items=layoutParts(spec);
    for(auto it=items.crbegin();it!=items.crend();++it){
        if(!it->enabled)continue;
        if((it->key=="note"||it->key=="byline"||it->key=="subtitle")&&itemText(spec,it->key).isEmpty()
           &&active!=it->key)continue;
        if(project(it->bounds).contains(at))return it->key;
    }
    return {};
}
int LayoutCanvas::handle(QPointF at)const{
    auto selected=screenBox(active);if(active.isEmpty()||!selected.isValid())return -1;
    int i=0;
    for(auto p:handles(selected)){
        if(std::abs(at.x()-p.x())<=6&&std::abs(at.y()-p.y())<=6)return i;
        ++i;
    }
    return -1;
}
QRectF LayoutCanvas::snapped(QRectF r,bool resize){
    snapX=snapY=-1;
    if(!snap||QApplication::keyboardModifiers().testFlag(Qt::AltModifier))return r;
    const auto sheet=sheetSize(spec);
    const auto tolerance=4*sheet.width()/pageBounds().width();
    QVector<double> xs{0,40,sheet.width()*.5,sheet.width()-40,sheet.width()};
    QVector<double> ys{0,40,sheet.height()*.5,sheet.height()-40,sheet.height()};
    for(const auto& item:layoutParts(spec)){
        if(!item.enabled||item.key==active)continue;
        const auto& b=item.bounds;
        xs<<b.left()<<b.center().x()<<b.right();ys<<b.top()<<b.center().y()<<b.bottom();
    }
    auto choose=[&](double v,const QVector<double>& anchors,double& guide,double& difference){
        for(auto a:anchors)if(std::abs(a-v)<std::abs(difference)){guide=a;difference=a-v;}
    };
    double dx=tolerance,dy=tolerance;
    if(!resize){
        for(auto v:{r.left(),r.center().x(),r.right()})choose(v,xs,snapX,dx);
        for(auto v:{r.top(),r.center().y(),r.bottom()})choose(v,ys,snapY,dy);
        r.translate(snapX<0?0:dx,snapY<0?0:dy);
    }else{
        const bool left=corner==0||corner>=6,right=corner>=2&&corner<=4;
        const bool top=corner<3,bottom=corner>=4&&corner<=6;
        if(left||right)choose(left?r.left():r.right(),xs,snapX,dx);
        if(top||bottom)choose(top?r.top():r.bottom(),ys,snapY,dy);
        if(snapX>=0){if(left)r.setLeft(snapX);else r.setRight(snapX);}
        if(snapY>=0){if(top)r.setTop(snapY);else r.setBottom(snapY);}
    }
    return r;
}
void LayoutCanvas::paintEvent(QPaintEvent*){
    QPainter p(this);p.fillRect(rect(),QColor("#e6ecee"));
    p.setRenderHint(QPainter::Antialiasing);p.setRenderHint(QPainter::SmoothPixmapTransform);
    const auto sheet=pageBounds();
    auto paper=sheet.translated(0,2);p.setPen(Qt::NoPen);
    for(int i=10;i>0;--i){p.setBrush(QColor(28,52,58,i>5?4:8));p.drawRoundedRect(paper.adjusted(-i*.7,-i*.4,i*.7,i*.8),i,i);}
    p.fillRect(sheet,Qt::white);
    if(!image.isNull())p.drawImage(sheet,image);
    if(image.isNull()||!error.isEmpty()){
        p.setPen(QColor(error.isEmpty()?"#5a7777":"#a24a3e"));p.drawText(sheet.adjusted(28,26,-28,-26),
            Qt::AlignCenter|Qt::TextWordWrap,error.isEmpty()?QString("正在绘制版面…"):error);
        if(!error.isEmpty())return;
    }
    if(spec.plain)return;
    if(labeling){paintLabelHandles(p);return;}
    auto moving=operation==Drag::Move||operation==Drag::Resize;
    auto selected=moving?project(proposed):screenBox(active);
    const auto map=screenBox("map");
    if(operation==Drag::View&&!image.isNull()){
        p.save();p.setClipRect(map);p.fillRect(map,QColor("#dfebe9"));
        p.drawImage(sheet.translated(delta),image);p.restore();
    }
    if(locating||navigating){
        p.setBrush(QColor(7,127,113,13));p.setPen(QPen(QColor("#00786d"),1.7,Qt::DashLine));p.drawRect(map);return;
    }
    if(!hovered.isEmpty()&&hovered!=active&&!moving){
        p.setBrush(QColor(7,127,113,12));p.setPen(QPen(QColor("#1d9186"),1,Qt::DashLine));p.drawRect(screenBox(hovered));
    }
    if(!selected.isValid())return;
    if(moving){
        p.setPen(QPen(QColor("#ad6386"),1,Qt::DashLine));
        auto scale=sheet.width()/sheetSize(spec).width();
        if(snapX>=0)p.drawLine(QPointF(sheet.left()+scale*snapX,sheet.top()),QPointF(sheet.left()+scale*snapX,sheet.bottom()));
        if(snapY>=0)p.drawLine(QPointF(sheet.left(),sheet.top()+scale*snapY),QPointF(sheet.right(),sheet.top()+scale*snapY));
        if(!image.isNull()){
            auto original=project(initial);
            const auto s=image.width()/sheet.width();
            QRectF from((original.topLeft()-sheet.topLeft())*s,original.size()*s);
            p.setOpacity(.79);p.drawImage(selected,image,from);p.setOpacity(1.);
        }
    }
    p.setPen(QPen(QColor("#058674"),1.6));p.setBrush(moving?QColor(15,127,115,13):Qt::transparent);p.drawRect(selected);
    p.setBrush(Qt::white);
    for(auto c:handles(selected))p.drawRect(QRectF(c.x()-3.3,c.y()-3.3,6.6,6.6));
}

void LayoutCanvas::mousePressEvent(QMouseEvent* e){
    setFocus();start=e->position();delta={};before=pan;
    if(labeling&&!spec.plain&&e->button()!=Qt::MiddleButton){
        hoveredLabel=labelAt(start);
        focusedLabel=hoveredLabel<0?QString{}:labelSpots.at(hoveredLabel).key;
        if(hoveredLabel>=0){
            if(e->button()==Qt::RightButton){emit editLabel(labelSpots.at(hoveredLabel));return;}
            if(e->button()==Qt::LeftButton){operation=Drag::Label;setCursor(Qt::ClosedHandCursor);update();return;}
        }else if(e->button()==Qt::LeftButton){update();return;}
    }
    if(e->button()==Qt::MiddleButton||e->button()==Qt::RightButton||spec.plain){
        operation=Drag::Sheet;setCursor(Qt::ClosedHandCursor);return;
    }
    auto m=screenBox("map");
    if(locating){
        if(m.contains(start)){
            locate(false);
            emit located({(start.x()-m.left())/m.width(),(start.y()-m.top())/m.height()});
        }
        return;
    }
    if(navigating&&m.contains(start)){operation=Drag::View;setCursor(Qt::ClosedHandCursor);return;}
    corner=handle(start);
    if(corner<0){
        auto key=hit(start);
        active=key;emit selected(key,false);
        if(key.isEmpty()){operation=Drag::Sheet;return;}
    }
    initial=box(active);proposed=initial;
    operation=corner>=0?Drag::Resize:Drag::Move;
    update();
}
void LayoutCanvas::mouseMoveEvent(QMouseEvent* e){
    delta=e->position()-start;
    if(operation==Drag::Sheet){pan=before+delta;update();return;}
    if(operation==Drag::View){update();return;}
    if(labeling){
        if(operation==Drag::Label&&hoveredLabel>=0){
            auto map=screenBox("map"),label=labelBox(hoveredLabel);
            if(map.contains(label)){
                delta.setX(std::clamp(delta.x(),map.left()-label.left(),map.right()-label.right()));
                delta.setY(std::clamp(delta.y(),map.top()-label.top(),map.bottom()-label.bottom()));
            }
        }else{
            hoveredLabel=labelAt(e->position());
            setCursor(hoveredLabel<0?Qt::CrossCursor:Qt::OpenHandCursor);
        }
        update();return;
    }
    if(operation==Drag::Idle){
        if(locating||navigating||spec.plain)return;
        auto key=hit(e->position());int i=handle(e->position());
        if(i>=0){
            static const Qt::CursorShape cursors[]={Qt::SizeFDiagCursor,Qt::SizeVerCursor,Qt::SizeBDiagCursor,Qt::SizeHorCursor};
            setCursor(cursors[i%4]);
        }else setCursor(key.isEmpty()?Qt::ArrowCursor:Qt::SizeAllCursor);
        if(key!=hovered){hovered=key;update();}return;
    }
    if(delta.manhattanLength()<2)return;
    auto d=delta*sheetSize(spec).width()/pageBounds().width();
    auto b=initial;
    if(operation==Drag::Resize){
        if(corner==0||corner>=6)b.setLeft(std::min(b.right()-10,b.left()+d.x()));
        if(corner>=2&&corner<=4)b.setRight(std::max(b.left()+10,b.right()+d.x()));
        if(corner<=2)b.setTop(std::min(b.bottom()-10,b.top()+d.y()));
        if(corner>=4&&corner<=6)b.setBottom(std::max(b.top()+10,b.bottom()+d.y()));
    }else b.translate(d);
    proposed=containPart(active,snapped(b,operation==Drag::Resize),spec);
    if(operation==Drag::Resize){
        if(corner==0||corner>=6)proposed.moveRight(initial.right());
        if(corner<=2)proposed.moveBottom(initial.bottom());
        proposed=containPart(active,proposed,spec);
    }
    update();
}
void LayoutCanvas::finish(){
    snapX=snapY=-1;operation=Drag::Idle;delta={};corner=-1;
    setCursor(navigating?Qt::OpenHandCursor:locating?Qt::CrossCursor:Qt::ArrowCursor);update();
}
void LayoutCanvas::mouseReleaseEvent(QMouseEvent* e){
    if(operation==Drag::Idle)return;
    if(e->position()!=start+delta)mouseMoveEvent(e);
    auto drag=operation;
    auto move=delta;
    finish();
    if(drag==Drag::Label&&hoveredLabel>=0&&hoveredLabel<labelSpots.size()&&move.manhattanLength()>2){
        auto spot=labelSpots.at(hoveredLabel);
        const auto offset=spot.bounds.center()-spot.anchor+move*sheetSize(spec).width()/pageBounds().width();
        emit moveLabel(spot,offset);return;
    }
    if((drag==Drag::Move||drag==Drag::Resize)&&initial!=proposed)emit placed(active,proposed);
    else if(drag==Drag::View&&world.isValid()&&move.manhattanLength()>1){
        auto m=screenBox("map");
        emit extentChanged(world.translated(-move.x()*world.width()/m.width(),move.y()*world.height()/m.height()));
    }
}
void LayoutCanvas::mouseDoubleClickEvent(QMouseEvent* e){
    finish();
    if(spec.plain){reset();return;}
    if(labeling){
        const auto chosen=labelAt(e->position());
        if(chosen>=0){focusedLabel=labelSpots.at(chosen).key;emit editLabel(labelSpots.at(chosen));}
        return;
    }
    if(navigating||locating){emit cancelMode();return;}
    auto key=hit(e->position());active=key;
    if(key.isEmpty())reset();else emit selected(key,true);
    update();
}
void LayoutCanvas::wheelEvent(QWheelEvent* e){
    const double f=std::pow(1.18,e->angleDelta().y()/120.);
    auto m=screenBox("map");
    if(navigating&&m.contains(e->position())&&world.isValid()){
        const auto size=world.size()/f;
        auto position=e->position()-m.topLeft();
        if(size.width()>1.e-9&&size.height()>1.e-9&&size.width()<1.e11){
            world=QRectF(world.left()+(world.width()-size.width())*position.x()/m.width(),
                       world.top()+(world.height()-size.height())*(1.-position.y()/m.height()),size.width(),size.height());
            emit extentChanged(world);
        }
    }else zoom(f,e->position());
    e->accept();
}
void LayoutCanvas::keyPressEvent(QKeyEvent* e){
    if(e->key()==Qt::Key_Escape&&(locating||navigating||labeling||operation!=Drag::Idle)){
        finish();emit cancelMode();return;
    }
    if(e->key()==Qt::Key_Home){reset();return;}
    if(e->key()==Qt::Key_Plus||e->key()==Qt::Key_Equal){zoom(1.2);return;}
    if(e->key()==Qt::Key_Minus){zoom(1./1.2);return;}
    if(labeling){
        auto index=activeSpot();
        if(index<0||operation!=Drag::Idle)return;
        const auto mark=labelSpots.at(index);
        if(e->key()==Qt::Key_Delete){if(labelsReady)emit hideLabel(mark);return;}
        if(e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter){if(labelsReady)emit editLabel(mark);return;}
        const double step=e->modifiers()&Qt::ShiftModifier?10.:1.;
        QPointF nudge;
        switch(e->key()){
        case Qt::Key_Up:nudge.setY(-step);break;
        case Qt::Key_Down:nudge.setY(step);break;
        case Qt::Key_Left:nudge.setX(-step);break;
        case Qt::Key_Right:nudge.setX(step);break;
        default:return;
        }
        const auto current=spec.labelEdits.value(mark.key);
        const auto offset=current.placed&&current.revision==mark.revision?current.offset:mark.bounds.center()-mark.anchor;
        auto bounds=mark.bounds;bounds.moveCenter(mark.anchor+offset+nudge);
        if(box("map").contains(bounds))emit moveLabel(mark,offset+nudge);
        return;
    }
    if(!active.isEmpty()&&!spec.plain){
        if(e->key()==Qt::Key_Delete){emit removed(active);return;}
        if(e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter){emit selected(active,true);return;}
        auto n=e->modifiers()&Qt::ShiftModifier?10.:1.;
        auto b=box(active);if(!b.isValid())return;
        switch(e->key()){
        case Qt::Key_Up:b.translate(0,-n);break;
        case Qt::Key_Down:b.translate(0,n);break;
        case Qt::Key_Left:b.translate(-n,0);break;
        case Qt::Key_Right:b.translate(n,0);break;
        default:QWidget::keyPressEvent(e);return;
        }
        emit placed(active,containPart(active,b,spec));return;
    }
    QWidget::keyPressEvent(e);
}
void LayoutCanvas::leaveEvent(QEvent*){hovered.clear();if(operation!=Drag::Label)hoveredLabel=-1;update();}
}
