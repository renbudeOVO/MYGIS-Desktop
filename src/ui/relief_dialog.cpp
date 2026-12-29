#include <QJsonArray>
#include "ui/dialogs.h"
#include "ui/compact_fields.h"
#include "ui/jobs.h"
#include "ui/task_data.h"
#include "ui/widgets.h"
#include "analysis/raster.h"
#include "core/context.h"
#include "core/geo.h"
#include "core/maps.h"
#include "map/relief.h"
#include <QCheckBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QScrollArea>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <cmath>
#include <functional>

namespace mygis {
namespace {
QString idOf(const Layer& l){return l.id.toString(QUuid::WithoutBraces);}
const Layer* raster(const Project& scene,const QString& id){
    for(const auto& l:scene.layers)if(l.raster&&idOf(l)==id)return &l;
    return nullptr;
}
QIcon rampIcon(const QString& id){
    const auto colors=colorTable(id);
    QImage band(256,16,QImage::Format_RGB32);
    for(int y=0;y<16;++y)
        std::copy(colors.cbegin(),colors.cend(),reinterpret_cast<QRgb*>(band.scanLine(y)));
    return QIcon(QPixmap::fromImage(band.scaled(60,15)));
}

class TerrainView final:public QWidget {
    ReliefFrame frame;
    QPointF previous;
    ReliefOptions shown;
    std::optional<double> readout;
    QString error;
    bool loading=true;
public:
    std::function<void(QPointF,bool)> turn;
    std::function<void(double)> scale;
    std::function<void()> reset,finish;
    TerrainView(){
        setObjectName("terrainView");setMinimumSize(360,280);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        setFocusPolicy(Qt::StrongFocus);setMouseTracking(true);setCursor(Qt::OpenHandCursor);
        setAccessibleName("立体地形，方向键旋转，加减号缩放，Home 键复位");
    }
    void message(QString msg){
        frame={};error=msg;loading=msg.isEmpty();readout.reset();update();
    }
    void showFrame(ReliefFrame next,ReliefOptions opt){
        shown=opt;frame=std::move(next);error.clear();loading=false;readout.reset();update();
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const bool night=shown.night;
        if(frame.image.isNull()){
            p.fillRect(rect(),QColor("#eef4f3"));p.setPen(QColor(loading?"#53746e":"#9e4d35"));
            p.drawText(rect().adjusted(32,20,-32,-20),Qt::AlignCenter|Qt::TextWordWrap,
                       loading?"正在准备地形…":error);
            return;
        }
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(rect(),frame.image);
        auto ink=QColor(night?"#e4f0ef":"#25454a");
        auto glass=night?QColor(36,66,74,219):QColor(255,255,255,222);
        p.setPen(Qt::NoPen);p.setBrush(glass);
        p.drawEllipse(QPointF(width()-54,54),36,36);
        p.save();p.translate(width()-54,54);
        const auto angle=reliefNorth(shown);
        p.rotate(angle);p.setBrush(QColor("#de6e43"));p.drawPolygon(QPolygonF{{0,-16},{6,3},{-6,3}});
        p.setBrush(ink);p.drawPolygon(QPolygonF{{0,16},{6,3},{-6,3}});
        p.translate(0,-24);p.rotate(-angle);p.setPen(ink);
        auto ft=font();ft.setPixelSize(12);ft.setWeight(QFont::DemiBold);p.setFont(ft);
        p.drawText(QRect(-12,-10,24,20),Qt::AlignCenter,"N");p.restore();
        p.setFont(ft);p.setBrush(glass);p.setPen(Qt::NoPen);
        auto label=readout?QString("采样高程  %1 m").arg(*readout,0,'f',1):QString("移入山体查看高程");
        QRectF badge(16,height()-46,p.fontMetrics().horizontalAdvance(label)+28,30);
        p.drawRoundedRect(badge,9,9);p.setPen(ink);p.drawText(badge,Qt::AlignCenter,label);
        label=QString("垂直 %1×   ·   缩放 %2%").arg(shown.vertical).arg(qRound(shown.zoom*100));
        badge.setWidth(p.fontMetrics().horizontalAdvance(label)+28);badge.moveRight(width()-16);
        p.setPen(Qt::NoPen);p.drawRoundedRect(badge,9,9);p.setPen(ink);p.drawText(badge,Qt::AlignCenter,label);
    }
    void mousePressEvent(QMouseEvent* e) override{
        previous=e->position();setCursor(Qt::ClosedHandCursor);setFocus();readout.reset();
    }
    void mouseMoveEvent(QMouseEvent* e) override{
        if(e->buttons()&(Qt::LeftButton|Qt::RightButton)){
            const auto delta=e->position()-previous;previous=e->position();
            if(turn)turn(delta,(e->buttons()&Qt::RightButton)||(e->modifiers()&Qt::ShiftModifier));
        }else if(!frame.image.isNull()){
            readout=frame.at({int(e->position().x()*frame.image.width()/width()),
                              int(e->position().y()*frame.image.height()/height())});
            update();
        }
    }
    void leaveEvent(QEvent*) override{readout.reset();update();}
    void mouseReleaseEvent(QMouseEvent*) override{setCursor(Qt::OpenHandCursor);if(finish)finish();}
    void mouseDoubleClickEvent(QMouseEvent*) override{if(reset)reset();}
    void wheelEvent(QWheelEvent* e) override{
        if(scale)scale(std::pow(1.13,e->angleDelta().y()/120.));e->accept();
    }
    void keyPressEvent(QKeyEvent* e) override{
        switch(e->key()){
        case Qt::Key_Home:reset();return;
        case Qt::Key_Plus:case Qt::Key_Equal:scale(1.1);return;
        case Qt::Key_Minus:scale(1./1.1);return;
        case Qt::Key_Left:turn({-14,0},false);return;
        case Qt::Key_Right:turn({14,0},false);return;
        case Qt::Key_Up:turn({0,-14},false);return;
        case Qt::Key_Down:turn({0,14},false);return;
        default:QWidget::keyPressEvent(e);
        }
    }
    void resizeEvent(QResizeEvent*) override{if(finish)finish();}
};

struct TerrainResult {
    ReliefGrid mesh;
    ReliefFrame frame;
    ReliefOptions options;
    QString error;
    int dataset=0,revision=0;
};
class TerrainDialog final:public QDialog {
    const Project& scene;
    TerrainView* view;
    QComboBox *source,*band,*unit,*ramp,*texture,*range,*quality;
    QDoubleSpinBox *yaw,*pitch,*vertical,*azimuth,*altitude,*interval,*blend;
    QCheckBox *base,*lines,*night,*reverse,*verified;
    QPushButton *add,*apply,*save;
    QLabel *details,*hint;
    QFormLayout* material;
    QTimer schedule,settle;
    QFutureWatcher<TerrainResult> worker;
    TaskPtr token;
    ReliefGrid mesh;
    QPointF shift;
    double zoom=1;
    int dataset=0,revision=0,ready=-1;
    bool coarse=false,autoHeight=true,blocked=true,running=false;
    QString lastError;
    QComboBox* select(const char* object){
        auto* box=new QComboBox;box->setObjectName(object);
        box->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);
        box->setMinimumContentsLength(5);box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        return box;
    }
    QDoubleSpinBox* number(double v,double a,double b,double step,const QString& suffix,int digits=0){
        auto* spin=new CompactDouble;spin->setLocale(QLocale::c());spin->setKeyboardTracking(false);
        spin->setDecimals(digits);spin->setRange(a,b);spin->setSingleStep(step);spin->setValue(v);
        spin->setSuffix(suffix);spin->setMinimumWidth(76);
        return spin;
    }
    void optionsPanel(QVBoxLayout* col){
        const auto j=scene.relief;
        auto opt=reliefOptions(j);
        auto section=[&](QString label){
            if(col->count())col->addWidget(divider());
            col->addWidget(text(label,"label"));
            auto* f=new QFormLayout;f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
            f->setVerticalSpacing(6);f->setHorizontalSpacing(9);col->addLayout(f);return f;
        };
        auto* f=section("高程来源");
        source=select("terrainSource");band=select("terrainBand");unit=select("terrainUnit");range=select("terrainExtent");
        int priority=-1,best=0;
        for(const auto& l:scene.layers)if(l.raster){
            auto weight=(l.id==scene.active?3:0)+(l.image.bands==1?5:0)+(elevationHint(l)?12:heightCaution(l,1).isEmpty()?0:-10)
                        +(l.image.georeferenced&&!l.crs().isEmpty()?25:0);
            if(weight>priority){best=source->count();priority=weight;}
            source->addItem(l.name,idOf(l));
            source->setItemData(source->count()-1,l.name,Qt::ToolTipRole);
        }
        source->setCurrentIndex(best);choose(source,j["source"].toString());
        autoHeight=source->currentData().toString()!=j["source"].toString();
        f->addRow("栅格",source);f->addRow("波段",band);
        unit->addItem("自动读取","auto");unit->addItem("米","m");unit->addItem("厘米","cm");
        unit->addItem("毫米","mm");unit->addItem("英尺","ft");unit->addItem("美制测量英尺","us-ft");unit->addItem("千米","km");
        choose(unit,opt.unit);f->addRow("单位",unit);
        range->addItem("完整范围",false);range->addItem("当前地图视野",true);
        choose(range,j["crop"].toBool());f->addRow("范围",range);
        hint=text("","muted",true);hint->setMaximumWidth(260);col->addWidget(hint);
        verified=new QCheckBox("已核实此波段记录的是高度");
        verified->setObjectName("confirmHeight");verified->hide();col->addWidget(verified);
        f=section("观察角度");
        auto* order=row(nullptr,0,5);
        for(const auto& label:QStringList{"斜视","正北","俯看"}){
            auto* bt=button(label,{},"segment");order->addWidget(bt,1);
            connect(bt,&QPushButton::clicked,this,[this,label]{
                if(label=="斜视")resetView();
                else{yaw->setValue(0);if(label=="俯看")pitch->setValue(90);request();}
            });
        }
        f->addRow(order);
        auto* pair=row(nullptr,0,5);
        yaw=number(opt.rotation,-360,360,5," °");yaw->setObjectName("terrainYaw");yaw->setWrapping(true);
        pitch=number(opt.elevation,5,90,3," °");pitch->setObjectName("terrainPitch");
        pair->addWidget(yaw);pair->addWidget(pitch);f->addRow("旋转 / 仰角",pair);
        vertical=number(opt.vertical,.1,50,.25," ×",2);vertical->setObjectName("terrainVertical");
        auto* chooseHeight=row(nullptr,0,5);chooseHeight->addWidget(vertical,1);
        for(auto value:{1.,0.}){
            auto* b=button(value==1?"1×":"推荐",{},"segment");chooseHeight->addWidget(b);
            connect(b,&QPushButton::clicked,this,[this,value]{
                vertical->setValue(value==1?value:mesh.valid?recommendedHeight(mesh):1.5);
            });
        }
        f->addRow("夸张",chooseHeight);
        connect(vertical,&QDoubleSpinBox::valueChanged,this,[this]{if(!blocked)autoHeight=false;});
        f=section("表面与光照");material=f;
        ramp=select("terrainRamp");ramp->setIconSize({60,15});
        for(const auto& [id,name]:rasterRamps())ramp->addItem(rampIcon(id),name,id);
        choose(ramp,opt.ramp);f->addRow("配色",ramp);
        texture=select("terrainTexture");f->addRow("贴图",texture);
        blend=number(opt.textureMix*100,0,100,5," %");f->addRow("贴图强度",blend);
        pair=row(nullptr,0,5);
        azimuth=number(opt.light,0,360,15," °");altitude=number(opt.altitude,1,90,5," °");
        azimuth->setToolTip("正北 0°，顺时针计。西北光为 315°。");altitude->setToolTip("太阳高度角");
        pair->addWidget(azimuth);pair->addWidget(altitude);f->addRow("方位 / 高度",pair);
        auto* resetLight=button("恢复西北光 315°",{},"link");f->addRow("",resetLight);
        connect(resetLight,&QPushButton::clicked,this,[this]{azimuth->setValue(315);altitude->setValue(43);});
        lines=new QCheckBox("等高线");lines->setChecked(opt.contours);lines->setObjectName("terrainContours");
        interval=number(opt.interval,0,1e6,10," m",1);interval->setSpecialValueText("自动间距");
        f->addRow(lines,interval);
        base=new QCheckBox("底座");base->setChecked(opt.base);night=new QCheckBox("深色");night->setChecked(opt.night);
        reverse=new QCheckBox("反转配色");reverse->setChecked(opt.reverse);
        auto* checks=row();checks->addWidget(base);checks->addWidget(night);checks->addWidget(reverse);f->addRow(checks);
        shift=opt.shift;zoom=opt.zoom;
        refreshSources(autoHeight?0:opt.band,j["texture"].toString());
        col->addStretch();
    }
    void refreshSources(int channel,const QString& choice){
        const auto* l=raster(scene,source->currentData().toString());
        if(!l)return;
        QSignalBlocker b(band),t(texture);
        source->setToolTip(l->name);
        band->clear();texture->clear();
        for(int i=0;i<l->image.bands;++i){
            auto label=l->image.bandNames.value(i);
            band->addItem(label.isEmpty()?QString("波段 %1").arg(i+1):QString("%1  ·  %2").arg(i+1).arg(label),i+1);
        }
        choose(band,channel>0&&channel<=l->image.bands?channel:std::max(1,elevationBand(*l)));
        texture->addItem("仅高程配色","");texture->addItem("其余可见图层","map");
        for(const auto& other:scene.layers)if(other.raster&&l->id!=other.id)
            texture->addItem(other.name,idOf(other));
        choose(texture,choice);
    }
    ReliefOptions read()const{
        ReliefOptions v;
        v.band=band->currentData().toInt();v.unit=unit->currentData().toString();
        v.ramp=ramp->currentData().toString();v.rotation=yaw->value();v.elevation=pitch->value();
        v.vertical=vertical->value();v.shift=shift;v.zoom=zoom;
        v.contours=lines->isChecked();v.interval=interval->value();v.light=azimuth->value();
        v.altitude=altitude->value();v.base=base->isChecked();v.night=night->isChecked();
        v.reverse=reverse->isChecked();v.textureMix=blend->value()/100.;
        return v;
    }
    void resetView(){
        blocked=true;shift={};zoom=1;yaw->setValue(32);pitch->setValue(36);
        blocked=false;request();
    }
    void allow(bool enabled){add->setEnabled(enabled);apply->setEnabled(enabled);save->setEnabled(enabled);}
    bool needsHeight()const{return !verified->isHidden()&&!verified->isChecked();}
    void reload(){
        if(blocked)return;
        if(token)token->stop=true;
        schedule.stop();settle.stop();allow(false);ready=-1;
        ++dataset;mesh={};lastError.clear();view->message({});
        const auto* layer=raster(scene,source->currentData().toString());
        const auto caution=layer?heightCaution(*layer,band->currentData().toInt()):QString{};
        verified->setVisible(!caution.isEmpty());
        if(needsHeight()){
            details->setText("请先核对高程来源");
            hint->setText(caution+" 请从上方选择 DEM，或核对文件说明后确认。");
            view->message("地形需要每个像元的真实高度。\n\n请选择高程栅格和波段。\n要把照片铺在山上，请先选择 DEM，再在「贴图」中选影像。");
            return;
        }
        details->setText("正在读取高程…");hint->clear();
        request();
    }
    void request(bool fast=false){
        if(blocked||needsHeight())return;
        material->setRowVisible(blend,!texture->currentData().toString().isEmpty());
        interval->setEnabled(lines->isChecked());
        allow(false);
        ++revision;coarse=fast;
        if(fast)settle.start(185);else settle.stop();
        if(!schedule.isActive())schedule.start(fast?8:28);
    }
    void draw(){
        if(running||blocked||needsHeight())return;
        const auto sourceId=source->currentData().toString();
        const auto textureId=texture->currentData().toString();
        const bool crop=range->currentData().toBool();
        auto size=view->size()*std::min(1.65,view->devicePixelRatioF());
        if(coarse)size=view->size();
        if(size.width()>2600||size.height()>1900)size.scale(2600,1900,Qt::KeepAspectRatio);
        auto options=read();
        running=true;token=std::make_shared<Task>();
        worker.setFuture(QtConcurrent::run([scene=scene,mesh=mesh,options,size,sourceId,textureId,crop,
                             coarse=coarse,token=token,dataset=dataset,revision=revision,autoHeight=autoHeight]() mutable{
            TaskScope scope(token.get());
            TerrainResult out;out.dataset=dataset;out.revision=revision;
            try{
                if(mesh.vertices.isEmpty()){
                    auto* dem=raster(scene,sourceId);
                    if(!dem)problem("请选择一份高程数据。");
                    QRectF box;
                    if(crop){
                        if(!scene.view.isValid())problem("当前地图还没有视野范围。");
                        box=Transform(scene.crs,dem->crs())(scene.view);
                        if(!box.isValid())problem("当前视野无法转换为高程坐标。");
                    }
                    mesh=readRelief(dem->image,options.band,options.unit,600,box);
                    mesh.name=dem->name;
                    if(!textureId.isEmpty()){
                        const bool map=textureId=="map";
                        drapeRelief(mesh,*dem,raster(scene,textureId),map?&scene:nullptr,1620);
                    }
                }
                if(autoHeight)options.vertical=recommendedHeight(mesh);
                out.mesh=std::move(mesh);out.options=options;
                out.frame=renderRelief(out.mesh,options,size,coarse);
            }catch(const std::exception& e){out.error=QString::fromUtf8(e.what());}
            return out;
        }));
    }
    void completed(){
        running=false;const auto outcome=worker.result();
        if(outcome.dataset==dataset){
            if(!outcome.error.isEmpty()){
                lastError=outcome.error;view->message(lastError);details->setText("请检查所选波段、贴图或显示范围。");
                allow(false);
            }else{
                lastError.clear();mesh=outcome.mesh;
                if(autoHeight){QSignalBlocker lock(vertical);vertical->setValue(outcome.options.vertical);autoHeight=false;}
                view->showFrame(outcome.frame,outcome.options);ready=outcome.revision;
                const auto* l=raster(scene,source->currentData().toString());
                QStringList warning;
                if(l&&!elevationHint(*l)&&!verified->isChecked())warning<<"请确认该波段存储的是高程值。";
                if(mesh.assumedMetres)warning<<"文件未标注高度单位，暂按米显示。";
                const double variation=(mesh.high-mesh.low)/std::max(mesh.metricBounds.width(),mesh.metricBounds.height());
                if(variation>2.||variation<.001)warning<<"起伏相对范围异常，请核对单位。";
                if(outcome.frame.contourStep>0&&(mesh.high-mesh.low)/outcome.frame.contourStep>80)warning<<"等高线较密，建议自动间距。";
                if(warning.isEmpty())warning<<"高度已换算成米。夸张只改变显示。";
                hint->setText(warning.join(" "));
                QString line=QString("采样  %1 × %2    ·    %3 – %4 m").arg(mesh.width).arg(mesh.height)
                        .arg(mesh.low,0,'f',1).arg(mesh.high,0,'f',1);
                if(outcome.frame.contourStep>0)line+=QString("    ·    等高距 %1 m").arg(outcome.frame.contourStep);
                details->setText(line);
                allow(ready==revision&&!coarse);
            }
        }
        if(outcome.revision!=revision&&!schedule.isActive())schedule.start(0);
    }
    void acceptView(bool asLayer){
        if(ready!=revision||mesh.valid<3||!lastError.isEmpty())return;
        addLayer=asLayer;
        settings=reliefJson(read());
        settings["source"]=source->currentData().toString();settings["texture"]=texture->currentData().toString();
        settings["crop"]=range->currentData().toBool();
        if(settings["crop"].toBool()){
            const auto bounds=mesh.sourceBounds;
            settings["cropRect"]=QJsonArray{bounds.x(),bounds.y(),bounds.width(),bounds.height()};
            if(const auto* l=raster(scene,source->currentData().toString()))settings["cropCrs"]=l->crs();
        }
        accept();
    }
    void exportImage(){
        if(ready!=revision||mesh.valid<3)return;
        auto name=newFile(this,"导出立体示意图 · 不含地理定位",suggestFile(mesh.name+" · 立体地形","png"),"PNG 图片 (*.png)");
        if(name.isEmpty())return;
        const auto size=quality->currentData().toSize();
        const auto options=read();
        if(tryTask(this,"绘制立体示意图",[file=name,grid=mesh,options,size]{saveRelief(file,grid,options,size);}))
            details->setText("已保存立体示意图    ·    "+QFileInfo(name).fileName());
    }
public:
    QJsonObject settings;
    bool addLayer=false;
    TerrainDialog(QWidget* parent,const Project& project):QDialog(parent),scene(project){
        setObjectName("terrainDialog");setWindowTitle("立体地形  ·  "+scene.mapName);
        setWindowFlags(windowFlags()|Qt::WindowMaximizeButtonHint);
        auto* outer=column(this,0,0);auto* bar=panel();auto* top=row(bar,12,10);
        top->addWidget(glyph("cube","#167d70",23));top->addWidget(text("立体地形","heading"));
        top->addWidget(text("2.5D","badge"));top->addWidget(contextHelp(this,"立体地形与晕渲"));top->addStretch();
        details=text("","muted");details->setMinimumWidth(0);details->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        details->setAlignment(Qt::AlignRight|Qt::AlignVCenter);top->addWidget(details,20);
        outer->addWidget(bar);outer->addWidget(divider());
        auto* body=row(nullptr,0,0);outer->addLayout(body,1);
        auto* area=column(nullptr,0,0);
        view=new TerrainView;area->addWidget(view,1);
        auto* tips=panel();auto* tools=row(tips,8,6);
        auto* reset=tool("zoom","复位","恢复初始视角");reset->setObjectName("terrainReset");
        tools->addWidget(reset);
        tools->addStretch();tools->addWidget(text("左键旋转   /   右键平移   /   滚轮缩放","muted"));
        area->addWidget(tips);body->addLayout(area,1);body->addWidget(divider(true));
        auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
        scroll->setFixedWidth(332);scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* sidebar=panel();auto* controls=column(sidebar,14,10);optionsPanel(controls);
        scroll->setWidget(sidebar);body->addWidget(scroll);outer->addWidget(divider());
        auto* foot=panel();auto* actions=row(foot,12,6);outer->addWidget(foot);
        quality=select("terrainExportSize");quality->setFixedWidth(155);
        for(auto size:{QSize(1600,1000),QSize(2400,1500),QSize(3840,2400)})
            quality->addItem(QString("%1 × %2").arg(size.width()).arg(size.height()),size);
        quality->setCurrentIndex(1);actions->addWidget(quality);
        save=button("导出 PNG","export");save->setObjectName("exportTerrain");actions->addWidget(save);
        save->setToolTip("立体图仅供展示，不能用于量测。带地理参考的输出请用地图排版。");
        actions->addStretch();
        auto* close=button("取消");actions->addWidget(close);
        add=button("加入二维晕渲","plus");add->setObjectName("addRelief");actions->addWidget(add);
        add->setToolTip("按当前色带、光照和夸张制作晕渲图层。原高程和分析结果不变。");
        apply=button("保存视角",{},"primary");apply->setProperty("action","saveTerrain");actions->addWidget(apply);
        for(auto* bt:findChildren<QPushButton*>())bt->setAutoDefault(false);
        connect(save,&QPushButton::clicked,this,[this]{guard(this,[&]{exportImage();});});
        connect(apply,&QPushButton::clicked,this,[this]{acceptView(false);});
        connect(add,&QPushButton::clicked,this,[this]{acceptView(true);});
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        connect(reset,&QToolButton::clicked,this,[this]{resetView();});
        connect(verified,&QCheckBox::toggled,this,[this]{reload();});
        connect(source,&QComboBox::currentIndexChanged,this,[this]{
            blocked=true;verified->setChecked(false);refreshSources(0,{});unit->setCurrentIndex(0);autoHeight=true;
            shift={};zoom=1;blocked=false;reload();
        });
        for(auto* box:{band,unit,range,texture})connect(box,&QComboBox::currentIndexChanged,this,[this,box]{
            if(box==band){QSignalBlocker lock(verified);verified->setChecked(false);}
            if(box!=texture)autoHeight=true;
            if(box==range){shift={};zoom=1;}
            reload();
        });
        for(auto* spin:{yaw,pitch,vertical,azimuth,altitude,blend,interval})
            connect(spin,&QDoubleSpinBox::valueChanged,this,[this]{request(true);});
        for(auto* b:{reverse,base,lines,night})
            connect(b,&QCheckBox::toggled,this,[this]{request();});
        connect(ramp,&QComboBox::currentIndexChanged,this,[this]{request();});
        schedule.setSingleShot(true);settle.setSingleShot(true);
        connect(&schedule,&QTimer::timeout,this,[this]{draw();});
        connect(&settle,&QTimer::timeout,this,[this]{request();});
        connect(&worker,&QFutureWatcher<TerrainResult>::finished,this,[this]{completed();});
        view->turn=[this](QPointF delta,bool pan){
            if(pan){
                shift.setX(std::clamp(shift.x()+delta.x()/view->width(),-3.,3.));
                shift.setY(std::clamp(shift.y()+delta.y()/view->height(),-3.,3.));
            }else{
                blocked=true;
                yaw->setValue(std::remainder(yaw->value()-delta.x()*.45,360.));
                pitch->setValue(pitch->value()-delta.y()*.32);
                blocked=false;
            }
            request(true);
        };
        view->scale=[this](double factor){zoom=std::clamp(zoom*factor,.25,5.);request(true);};
        view->reset=[this]{resetView();};view->finish=[this]{request();};
        resize(QSize(1180,792).boundedTo(screen()->availableGeometry().size()-QSize(40,68)));
        blocked=false;reload();
    }
    ~TerrainDialog()override{
        if(token)token->stop=true;
        worker.waitForFinished();
    }
};
} // namespace
bool reliefDialog(QWidget* parent,Project& scene){
    TerrainDialog dialog(parent,scene);
    if(dialog.exec()!=QDialog::Accepted)return false;
    if(!dialog.addLayer&&scene.relief==dialog.settings)return false;
    scene.relief=dialog.settings;
    if(dialog.addLayer){
        const auto* src=raster(scene,scene.relief["source"].toString());
        if(!src)problem("没有找到原始高程栅格。");
        auto layer=*src;
        layer.id=QUuid::createUuid();layer.name=src->name+" · 晕渲";layer.visible=true;
        layer.groupEnabled=true;layer.groupId={};layer.opacity=1;
        const auto o=reliefOptions(scene.relief);
        auto& style=layer.rasterStyle;style=RasterStyle{};
        style.mode="relief";style.ramp=o.ramp;style.smooth=true;style.stretch="range";
        style.red=o.band;style.heightUnit=o.unit;style.exaggeration=o.vertical;
        style.sunAltitude=o.altitude;style.sunAzimuth=o.light;style.reversed=o.reverse;
        // Do not split a group and do not obscure roads or labels.
        int index=int(scene.layers.size());
        for(int i=0;i<scene.layers.size();++i){
            const auto& item=scene.layers.at(i);
            if(item.raster&&item.shown()&&item.opacity>0){
                index=i;layer.groupId=item.groupId;
                if(item.id!=src->id)layer.opacity=.65;
                break;
            }
        }
        scene.active=layer.id;
        scene.layers.insert(index,layer);syncGroups(scene);revealLayer(scene,layer.id);
    }
    return true;
}
} // namespace mygis
