#include "ui/dialogs.h"
#include "ui/canvas.h"
#include "ui/widgets.h"
#include "ui/jobs.h"
#include "ui/tool_dialog.h"
#include "core/context.h"
#include "core/project.h"
#include "core/output.h"
#include "core/geo.h"
#include "analysis/raster.h"
#include <QDialog>
#include <QFileInfo>
#include <QMouseEvent>
#include <QLineEdit>
#include <QPainter>
#include <QScreen>
#include <QSlider>
#include <QStyle>
#include <cmath>

namespace mygis {
namespace {
class SwipeView final: public Canvas {
    Project& rhs;
    Canvas* other;
    bool splitting=false;
    QPointF previous;
    double ratio=.5;
    int direction=0;
    std::optional<QPointF> probe;
    double position(QPointF xy)const{return direction==1?xy.y():xy.x();}
    int span()const{return direction==1?height():width();}
    bool atSlider(QPointF p)const{
        return direction!=2&&std::abs(position(p)-ratio*span())<=13.;
    }
    void drag(QPointF p){
        if(dividerChanged)dividerChanged(qRound(1000*std::clamp(position(p)/span(),0.,1.)));
    }
    void sync(){
        rhs.view=view();other->redraw(true);update();
    }
    void composite(QPainter& p,const QTransform& tx,bool handle)const{
        p.save();
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        Canvas::paintRasterFrame(p,tx);
        auto& b=other->currentFrame();
        if(b.image.isNull()){p.restore();return;}
        const double loc=ratio*span();
        p.save();
        if(direction==0)p.setClipRect(QRectF(loc,0,width()-loc,height()));
        if(direction==1)p.setClipRect(QRectF(0,loc,width(),height()-loc));
        if(direction==2)p.setOpacity(ratio);
        if(direction!=2)p.fillRect(rect(),QColor("#f3f4ee"));
        p.drawImage(tx.mapRect(b.view),b.image);
        p.restore();
        p.setRenderHint(QPainter::Antialiasing);
        if(direction!=2&&ratio>0&&ratio<1) {
            auto split=direction==0?QLineF(loc,0,loc,height()):QLineF(0,loc,width(),loc);
            p.setPen(QPen(QColor(0,43,55,125),4));p.drawLine(split);
            p.setPen(QPen(Qt::white,2));p.drawLine(split);
            if(handle){
                p.save();p.translate(split.center());if(direction==1)p.rotate(90);
                p.setPen(QPen(Qt::white,2));p.setBrush(QColor("#075b59"));
                p.drawRoundedRect(QRectF(-19,-15,38,30),13,13);
                p.drawPolyline(QPolygonF{{-5,-5},{-10,0},{-5,5}});
                p.drawPolyline(QPolygonF{{5,-5},{10,0},{5,5}});p.restore();
            }
        }
        if(probe) {
            auto pos=tx.map(*probe);
            if(QRectF(rect()).contains(pos)){
                p.save();p.translate(pos);
                for(int i:{0,1}){
                    p.setPen(i?QPen(QColor("#ad4024"),1.8):QPen(Qt::white,4.3));p.setBrush(Qt::NoBrush);
                    p.drawEllipse(QPointF{},7,7);p.drawLine(-12,0,12,0);p.drawLine(0,-12,0,12);
                }
                p.restore();
            }
        }
        p.restore();
    }
public:
    std::function<void(int)> dividerChanged;
    std::function<void(QPointF)> sampled;
    std::function<void()> rendered;
    SwipeView(Project& a,Project& b):Canvas(a),rhs(b) {
        other=new Canvas(b,this);
        other->hide();other->setObjectName("secondFrame");setObjectName("swipeCanvas");
        connect(this,&Canvas::extentChanged,this,[this]{sync();});
        connect(other,&Canvas::drawError,this,[this]{update();if(rendered)rendered();});
        connect(this,&Canvas::drawError,this,[this]{if(rendered)rendered();});
    }
    void reload(){
        probe.reset();rhs.view=view();other->resize(size());
        reset();other->reset();
    }
    bool ready()const{
        return idle()&&other->idle()&&!currentFrame().image.isNull()&&!other->currentFrame().image.isNull();
    }
    QStringList errors()const{return currentFrame().errors+other->currentFrame().errors;}
    void setRatio(int value){ratio=value/1000.;update();}
    void setDirection(int index){direction=index;update();}
    void clearProbe(){probe.reset();update();}
    QImage snapshot(QString a,QString b)const{
        if(!ready()||!errors().isEmpty())problem("请等待两边的图层加载完成，检查是否存在绘制错误。");
        auto scale=devicePixelRatioF();
        QImage image(QSize(width(),height()+70)*scale,QImage::Format_RGB32);
        if(image.isNull())problem("无法分配对比图内存。");
        image.setDevicePixelRatio(scale);image.fill(QColor("#10383f"));
        QPainter p(&image);
        QFont f=font();f.setPixelSize(15);f.setWeight(QFont::DemiBold);p.setFont(f);p.setPen(Qt::white);
        p.drawText(17,23,p.fontMetrics().elidedText("A    "+a,Qt::ElideRight,width()-165));
        p.drawText(17,49,p.fontMetrics().elidedText("B    "+b,Qt::ElideRight,width()-165));
        p.drawText(QRect(width()-138,8,120,24),Qt::AlignRight,"MYGIS  2.0");
        QString kind=direction==0?"左 A · 右 B":direction==1?"上 A · 下 B":QString("B 透明叠加 %1%").arg(qRound(ratio*100));
        p.drawText(QRect(width()-153,34,135,24),Qt::AlignRight,kind);
        p.translate(0,70);p.setClipRect(rect());
        composite(p,toScreen(view(),size()),false);
        return image;
    }
protected:
    void paintRasterFrame(QPainter& p,const QTransform& tx)const override {composite(p,tx,true);}
    void resizeEvent(QResizeEvent* e) override {
        Canvas::resizeEvent(e);other->resize(size());sync();
    }
    void mousePressEvent(QMouseEvent* e)override{
        previous=e->position();
        if(e->button()==Qt::LeftButton&&atSlider(previous)){splitting=true;drag(previous);return;}
        Canvas::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e)override{
        if(splitting){drag(e->position());return;}
        Canvas::mouseMoveEvent(e);
        if(e->buttons()==Qt::NoButton)setCursor(atSlider(e->position())?
            (direction==0?Qt::SplitHCursor:Qt::SplitVCursor):Qt::ArrowCursor);
    }
    void mouseReleaseEvent(QMouseEvent* e)override{
        if(splitting){drag(e->position());splitting=false;return;}
        Canvas::mouseReleaseEvent(e);
        if(e->button()==Qt::LeftButton&&(e->position()-previous).manhattanLength()<=3){
            probe=toScreen(view(),size()).inverted().map(e->position());update();
            if(sampled)sampled(*probe);
        }
    }
    void focusOutEvent(QFocusEvent* e) override {splitting=false;Canvas::focusOutEvent(e);}
};

QComboBox* listBox(){
    auto* box=new QComboBox;
    box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    box->setMinimumContentsLength(5);box->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    return box;
}
struct Side {
    Project scene;
    QComboBox *layer=nullptr,*style=nullptr;
    QString tag;
    void setup(const Project& project,QVBoxLayout* body,QString name,int preferred){
        tag=name;layer=listBox();style=listBox();
        layer->setObjectName("compareLayer"+name);style->setObjectName("compareStyle"+name);
        auto* row1=row();row1->addWidget(text(name,"heading"));row1->addWidget(layer,3);row1->addWidget(style,2);
        layer->setAccessibleName("图层 "+name);style->setAccessibleName("样式 "+name);
        body->addLayout(row1);
        layer->addItem("当前地图 · 可见图层",-1);
        for(int i=0;i<project.layers.size();++i) {
            const auto& l=project.layers[i];
            layer->addItem(l.name,i);
            layer->setItemData(layer->count()-1,l.name+" · "+layerSummary(l),Qt::ToolTipRole);
        }
        choose(layer,preferred);styles(project);
    }
    void styles(const Project& project){
        QSignalBlocker block(style);style->clear();style->addItem("图层样式","default");
        int id=layer->currentData().toInt();
        style->setEnabled(id>=0&&project.layers[id].raster);
        if(!style->isEnabled())return;
        auto& info=project.layers[id].image;
        if(info.bands>=3)style->addItem("RGB  1 / 2 / 3","rgb");
        if(info.bands>=4)style->addItem("RGB  4 / 1 / 2","ir");
        for(int i=1;i<=info.bands;i++){
            style->addItem("灰度 · "+info.bandNames.value(i-1),"gray"+QString::number(i));
            style->addItem("伪彩 · "+info.bandNames.value(i-1),"pseudo"+QString::number(i));
        }
    }
    void refresh(const Project& project){
        int id=layer->currentData().toInt();
        scene.crs=project.crs;
        if(id<0){
            scene.layers=project.layers;scene.active=project.active;
            for(auto& l:scene.layers)l.selected.clear();
            return;
        }
        auto l=project.layers[id];l.visible=true;l.groupEnabled=true;l.opacity=1;l.selected.clear();
        auto mode=style->currentData().toString();
        if(l.raster&&mode!="default"){
            auto& s=l.rasterStyle;s={};
            if(mode=="ir"){s.mode="rgb";s.red=4;s.green=1;s.blue=2;}
            else if(mode=="rgb")s.mode="rgb";
            else if(mode.startsWith("gray")){s.mode="gray";s.red=mode.mid(4).toInt();}
            else {s.mode="pseudo";s.red=mode.mid(6).toInt();}
        }
        scene.active=l.id;scene.layers={l};
    }
    QString caption()const{
        return layer->currentText()+(style->currentIndex()>0?"    "+style->currentText():"");
    }
    QString sample(QPointF p)const{
        if(scene.layers.size()!=1||!scene.layers[0].raster)return "选用单幅栅格可取值";
        const auto& image=scene.layers[0].image;
        auto v=sampleRaster(image,Transform(scene.crs,image.crs)(p));
        if(v.isEmpty())return "范围外";
        QStringList list;
        for(int i=0;i<v.size();++i)
            list<<QString("B%1  %2").arg(i+1).arg(std::isfinite(v[i])?QString::number(v[i],'g',8):"无效");
        return list.join("     ");
    }
};
}

void compareLayers(QWidget* parent,const Project& project){
    if(project.layers.isEmpty())problem("请先打开数据。");
    Side a,b;
    QDialog dialog(parent);dialog.setWindowTitle("卷帘对比 · MYGIS");
    dialog.setWindowFlag(Qt::WindowMaximizeButtonHint);
    auto* root=column(&dialog,15,9);
    auto* header=row();header->addWidget(glyph("swap","#17827b",24));header->addWidget(text("卷帘对比","title"));
    header->addSpacing(12);auto* mode=new QComboBox;mode->setObjectName("comparisonMode");
    mode->addItems({"左右卷帘","上下卷帘","透明叠加"});header->addWidget(mode);
    auto* swap=button("交换","swap");auto* common=button("重叠范围","target");
    auto* whole=button("两图全貌","zoom");auto* save=button("导出 PNG","export");
    header->addWidget(swap);header->addWidget(common);header->addWidget(whole);header->addStretch();header->addWidget(save);
    auto* close=button("完成",{},"primary");header->addWidget(close);root->addLayout(header);
    int first=-1,second=-1;
    for(int i=0;i<project.layers.size();++i){
        const auto& l=project.layers[i];if(l.id==project.active){first=i;break;}
    }
    for(int i=0;i<project.layers.size();++i){
        const auto& l=project.layers[i];if(i!=first&&l.raster){second=i;break;}
    }
    if(first<0)first=0;
    if(second<0&&project.layers[first].raster)second=first;
    auto* selectors=row(nullptr,0,15);auto* firstOptions=column();auto* secondOptions=column();
    selectors->addLayout(firstOptions,1);selectors->addWidget(divider(true));selectors->addLayout(secondOptions,1);
    a.setup(project,firstOptions,"A",first);b.setup(project,secondOptions,"B",second);
    if(first==second&&b.style->count()>1)choose(b.style,project.layers[first].image.bands>=4?"ir":"pseudo1");
    root->addLayout(selectors);
    a.scene.view=b.scene.view=project.view;
    auto* map=new SwipeView(a.scene,b.scene);
    root->addWidget(map,1);
    auto* controls=row();auto* sliderTitle=text("卷帘位置","label");controls->addWidget(sliderTitle);
    auto* slider=new QSlider(Qt::Horizontal);slider->setObjectName("comparisonDivider");slider->setAccessibleName("卷帘位置或 B 图层占比");
    slider->setRange(0,1000);slider->setPageStep(100);slider->setValue(500);
    controls->addWidget(slider,1);
    auto* amount=text("50%","label");amount->setMinimumWidth(48);controls->addWidget(amount);
    auto* reset=button("居中");controls->addWidget(reset);root->addLayout(controls);
    auto* status=text({},"muted");status->setObjectName("comparisonStatus");
    status->setMinimumWidth(1);status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    auto* hide=button("清除取样");hide->hide();
    auto* footer=row();footer->addWidget(status,1);footer->addWidget(hide);root->addLayout(footer);
    auto* samples=new QLineEdit;samples->setObjectName("comparisonSamples");
    samples->setReadOnly(true);samples->hide();root->addWidget(samples);
    auto setStatus=[&](QString value){status->setText(value);status->setToolTip(value);};
    auto instructions=[&]{
        setStatus(QString(mode->currentIndex()==2?"用滑块调整 B 的不透明度。":"拖动分界线对比。")+
            "在图上拖动可平移，滚轮缩放，单击可查看两幅栅格在该位置的原始像元值。");
    };
    auto clear=[&]{
        samples->hide();hide->hide();map->clearProbe();instructions();
    };
    auto update=[&]{
        clear();a.refresh(project);b.refresh(project);
        if(!a.scene.view.isValid())a.scene.view=allBounds(a.scene);
        map->reload();setStatus("正在绘制两幅地图…");
    };
    map->rendered=[&]{
        auto errors=map->errors();
        if(!errors.isEmpty())setStatus(errors.join("   "));
        else if(map->ready()&&samples->isHidden())instructions();
    };
    map->sampled=[&](QPointF p){
        guard(&dialog,[&]{
            QString one,two;
            runTask(&dialog,"读取原始像元值",[&]{one=a.sample(p);two=b.sample(p);});
            setStatus(QString("取样位置    X  %1      Y  %2      ·      %3     ·     原始值，未应用波段定标")
                .arg(p.x(),0,'g',12).arg(p.y(),0,'g',12).arg(crsId(project.crs)));
            samples->setText("A     "+one+"         |         B     "+two);
            samples->setCursorPosition(0);samples->setToolTip(samples->text());samples->show();hide->show();
        });
    };
    map->dividerChanged=[&](int v){slider->setValue(v);};
    for(auto side:{&a,&b}){
        QObject::connect(side->layer,&QComboBox::currentIndexChanged,&dialog,[&,side]{side->styles(project);update();});
        QObject::connect(side->style,&QComboBox::currentIndexChanged,&dialog,update);
    }
    QObject::connect(swap,&QPushButton::clicked,&dialog,[&]{
        QSignalBlocker x(a.layer),y(b.layer),z(a.style),w(b.style);
        int firstIndex=a.layer->currentIndex(),firstStyle=a.style->currentIndex(),secondStyle=b.style->currentIndex();
        a.layer->setCurrentIndex(b.layer->currentIndex());b.layer->setCurrentIndex(firstIndex);
        a.styles(project);b.styles(project);
        a.style->setCurrentIndex(secondStyle);b.style->setCurrentIndex(firstStyle);update();
    });
    auto percentage=[&]{
        sliderTitle->setText(mode->currentIndex()==2?"B 不透明度":"卷帘位置");
        amount->setText(QString("%1%").arg(qRound(slider->value()/10.)));
    };
    QObject::connect(mode,&QComboBox::currentIndexChanged,&dialog,[&](int value){
        percentage();
        map->setDirection(value);if(samples->isHidden())instructions();
    });
    QObject::connect(slider,&QSlider::valueChanged,&dialog,[&](int value){
        map->setRatio(value);percentage();
    });
    QObject::connect(reset,&QPushButton::clicked,&dialog,[&]{slider->setValue(500);});
    auto extent=[&](bool both){
        guard(&dialog,[&]{
            auto x=allBounds(a.scene),y=allBounds(b.scene);
            QRectF bounds=both?x.united(y):x.intersected(y);
            if(!bounds.isValid())problem("两个范围没有重叠。请确认源坐标系和数据覆盖范围。");
            map->fit(bounds,.04);
        });
    };
    QObject::connect(common,&QPushButton::clicked,&dialog,[&]{extent(false);});
    QObject::connect(whole,&QPushButton::clicked,&dialog,[&]{extent(true);});
    QObject::connect(hide,&QPushButton::clicked,&dialog,clear);
    QObject::connect(save,&QPushButton::clicked,&dialog,[&]{
        guard(&dialog,[&]{
            auto bitmap=map->snapshot(a.caption(),b.caption());
            auto path=newFile(&dialog,"保存当前对比图",suggestFile("卷帘对比","png"),"PNG 图像 (*.png)");
            if(path.isEmpty())return;
            if(!path.endsWith(".png",Qt::CaseInsensitive))problem("请使用 .png 扩展名。");
            NewDataset target(path);
            if(!bitmap.save(target.path(),"PNG"))problem("保存对比图失败。");
            target.commit();setStatus("已保存展示用对比图到 "+QDir::toNativeSeparators(path));
        });
    });
    QObject::connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);
    dialog.resize(QSize(1120,785).boundedTo(dialog.screen()->availableGeometry().size()-QSize(56,76)));
    update();
    dialog.exec();
}
}
