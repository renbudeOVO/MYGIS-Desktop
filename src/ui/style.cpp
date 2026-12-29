#include "ui/dialogs.h"
#include "ui/jobs.h"
#include "ui/widgets.h"
#include "analysis/classify.h"
#include "analysis/raster.h"
#include "core/geo.h"
#include "core/context.h"
#include "map/renderer.h"
#include <QFormLayout>
#include <QTimer>
#include <QSpinBox>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QScrollArea>
#include <QColorDialog>
#include <QScreen>
#include <QPainter>
#include <QListWidget>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>

namespace mygis {
namespace {
QDoubleSpinBox* number(double min,double max,double value,double step=.1,int digits=2) {
    auto* box=new QDoubleSpinBox;
    box->setLocale(QLocale::c());box->setDecimals(digits);box->setRange(min,max);box->setValue(value);
    box->setSingleStep(step);box->setKeyboardTracking(false);
    return box;
}
QComboBox* combo() {
    auto* box=new QComboBox;
    box->setMinimumContentsLength(10);box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    return box;
}
class Style final:public QDialog {
    Layer original;
    QLabel *preview,*description;
    QVBoxLayout* options=nullptr;
    QFormLayout* form=nullptr;
    QDoubleSpinBox *opacity=nullptr,*outline=nullptr,*radius=nullptr,*fill=nullptr,*low=nullptr,*high=nullptr,*gamma=nullptr;
    QComboBox *label=nullptr,*method=nullptr,*field=nullptr,*palette=nullptr,*mode=nullptr,*stretch=nullptr;
    QComboBox *bands[3]{};
    QComboBox* units=nullptr;
    QDoubleSpinBox *azimuth=nullptr,*altitude=nullptr,*vertical=nullptr;
    QCheckBox *reverse=nullptr,*smooth=nullptr,*hideZero=nullptr;
    QFormLayout *colorRows=nullptr;
    QSpinBox* classes=nullptr;
    QListWidget* legend=nullptr;
    QPushButton* color=nullptr;
    QColor mainColor;
    QTimer redraw;
    bool changed=false;
    QFutureWatcher<Frame> drawing;
    DisplayCache prior;
    TaskPtr task;
    int revisions=0,started=0;
    void section(QString name) {
        if(form)options->addWidget(divider());
        options->addWidget(text(name,"label"));
        form=new QFormLayout;form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setHorizontalSpacing(12);form->setVerticalSpacing(8);options->addLayout(form);
    }
    void setColor(QColor c) {
        mainColor=c;
        if(!color)return;
        QPixmap swatch(68,16);swatch.fill(c);color->setIcon(QIcon(swatch));color->setIconSize({68,16});
        color->setText(c.name().toUpper());
    }
    void vectorControls() {
        auto& s=original.symbol;
        auto kind=wkbFlatten(original.data.geometryType);
        bool line=kind==wkbLineString||kind==wkbMultiLineString;
        bool point=kind==wkbPoint||kind==wkbMultiPoint;
        section("符号与标注");
        color=button("");setColor(s.color);form->addRow("主颜色",color);
        connect(color,&QPushButton::clicked,this,[this] {
            auto c=QColorDialog::getColor(mainColor,this,"选择颜色");
            if(c.isValid()){setColor(c);schedule();}
        });
        outline=number(0,32,s.outline,.25);form->addRow(point?"白边宽度":"线条宽度",outline);
        if(point||kind==wkbUnknown) {
            radius=number(.25,60,s.pointSize,.25);form->addRow("点半径",radius);
        }
        if(!line&&!point) {
            fill=number(0,100,s.fill*100,5,0);fill->setSuffix(" %");form->addRow("填充浓度",fill);
        }
        label=combo();label->addItem("不显示文字",-1);
        for(int i=0;i<original.data.fields.size();++i)label->addItem(original.data.fields[i].name,i);
        choose(label,s.labelField);form->addRow("标注字段",label);
        section("按属性着色");
        method=combo();method->addItem("统一颜色",QString{});method->addItem("唯一值 · 按类别","category");
        method->addItem("自然断点 · 聚类分级","natural");method->addItem("分位数 · 等数量","quantile");
        method->addItem("等间距 · 等值域","interval");choose(method,s.scheme);
        if(s.classifyField>=0 && !s.palette.isEmpty() && method->currentIndex()==0)method->setCurrentIndex(3);
        field=combo();
        for(int i=0;i<original.data.fields.size();++i)field->addItem(original.data.fields[i].name,i);
        choose(field,s.classifyField);
        classes=new QSpinBox;classes->setRange(2,12);classes->setValue(s.breaks.isEmpty()?5:int(s.breaks.size()+1));
        palette=combo();
        QStringList names{"多彩","青碧","秋阳","靛蓝","冷暖","山海"};
        for(int i=0;i<names.size();++i) {
            QPixmap pm(84,16);
            QPainter painter(&pm);
            auto colors=colorsFor(i,7,false);
            for(int k=0;k<7;++k)painter.fillRect(12*k,0,12,16,colors[k]);
            painter.end();palette->addItem(QIcon(pm),names[i],i);
        }
        palette->setIconSize({84,16});palette->setCurrentIndex(s.scheme=="category"?0:1);
        reverse=new QCheckBox("反转色带");
        form->addRow("着色方式",method);form->addRow("分类字段",field);form->addRow("级数",classes);
        form->addRow("色带",palette);form->addRow("",reverse);
        auto classifyChanged=[this]{changed=true;schedule();};
        connect(method,&QComboBox::currentIndexChanged,this,[this,classifyChanged]{
            palette->setCurrentIndex(method->currentData().toString()=="category"?0:1);
            classifyChanged();
        });
        for(auto* box:{field,palette})connect(box,&QComboBox::currentIndexChanged,this,classifyChanged);
        connect(classes,&QSpinBox::valueChanged,this,classifyChanged);
        connect(reverse,&QCheckBox::toggled,this,classifyChanged);
    }
    void rasterControls() {
        auto& s=original.rasterStyle;
        section("波段显示");
        mode=combo();mode->addItem("自动 · 原始色表或合成","auto");mode->addItem("单波段灰度","gray");
        mode->addItem("单波段伪彩色","pseudo");mode->addItem("直方图均衡化","equalize");
        mode->addItem("高程分层设色与晕渲","relief");
        if(original.image.bands>=3)mode->addItem("RGB 彩色合成","rgb");
        choose(mode,s.mode);form->addRow("方式",mode);
        for(int i=0;i<3;++i) {
            bands[i]=combo();
            for(int j=0;j<original.image.bands;++j) {
                auto name=original.image.bandNames.value(j);
                if(name.isEmpty())name="波段 "+QString::number(j+1);
                else if(!name.startsWith("波段 "))name=QString::number(j+1)+" · "+name;
                bands[i]->addItem(name,j+1);
            }
            choose(bands[i],i==0?s.red:i==1?s.green:s.blue);
            form->addRow(QStringList{"主波段 / 红","绿通道","蓝通道"}[i],bands[i]);
        }
        colorRows=form;
        palette=combo();palette->setObjectName("rasterRamp");
        palette->setIconSize({70,16});
        for(const auto& [id,title]:rasterRamps()) {
            const auto colors=colorTable(id);
            QImage swatch(256,16,QImage::Format_RGB32);
            for(int y=0;y<16;++y)std::copy(colors.cbegin(),colors.cend(),reinterpret_cast<QRgb*>(swatch.scanLine(y)));
            palette->addItem(QIcon(QPixmap::fromImage(swatch.scaled(70,16))),title,id);
        }
        choose(palette,s.ramp);form->addRow("连续色带",palette);
        reverse=new QCheckBox("反转色带");reverse->setChecked(s.reversed);form->addRow({},reverse);
        units=combo();units->addItem("读取高程单位","auto");units->addItem("米","m");
        units->addItem("英尺","ft");units->addItem("美制测量英尺","us-ft");
        units->addItem("厘米","cm");units->addItem("毫米","mm");units->addItem("千米","km");
        choose(units,s.heightUnit);form->addRow("高度单位",units);
        azimuth=number(0,360,s.sunAzimuth,5,0);azimuth->setSuffix(" °");form->addRow("光源方位",azimuth);
        altitude=number(1,90,s.sunAltitude,5,0);altitude->setSuffix(" °");form->addRow("光源高度",altitude);
        vertical=number(.1,50,s.exaggeration,.25);vertical->setSuffix(" ×");form->addRow("垂直夸张",vertical);
        hideZero=new QCheckBox("零值显示为透明");hideZero->setChecked(s.hideZero);form->addRow({},hideZero);
        connect(reverse,&QCheckBox::toggled,this,&Style::schedule);
        connect(hideZero,&QCheckBox::toggled,this,&Style::schedule);
        section("对比度与细节");
        stretch=combo();stretch->addItem("自动","auto");stretch->addItem("去除两端各 2%","percent");
        stretch->addItem("样本最小值到最大值","range");stretch->addItem("自定义范围","manual");choose(stretch,s.stretch);
        form->addRow("拉伸",stretch);
        low=number(-1e15,1e15,s.minimum,1,6);high=number(-1e15,1e15,s.maximum,1,6);
        form->addRow("下限",low);form->addRow("上限",high);
        gamma=number(.05,12,s.gamma);form->addRow("伽马",gamma);
        smooth=new QCheckBox("双线性平滑显示");smooth->setChecked(s.smooth);
        form->addRow("",smooth);
        options->addWidget(text("样式只影响地图显示。分析和导出仍使用原始像元。分类图建议关闭平滑。","muted",true));
    }
    Layer read() {
        Layer l=original;l.opacity=opacity->value()/100.;
        if(l.raster) {
            auto& s=l.rasterStyle;
            s.mode=mode->currentData().toString();s.stretch=stretch->currentData().toString();
            s.red=bands[0]->currentData().toInt();s.green=bands[1]->currentData().toInt();s.blue=bands[2]->currentData().toInt();
            s.ramp=palette->currentData().toString();s.reversed=reverse->isChecked();s.hideZero=hideZero->isChecked()&&hideZero->isEnabled();
            s.minimum=low->value();s.maximum=high->value();s.gamma=gamma->value();s.smooth=smooth->isChecked();
            s.exaggeration=vertical->value();s.sunAzimuth=azimuth->value();s.sunAltitude=altitude->value();
            s.heightUnit=units->currentData().toString();
            if(s.stretch=="manual" && s.mode!="equalize" && s.maximum<=s.minimum)problem("上限必须大于下限。");
        } else {
            auto& s=l.symbol;
            s.color=mainColor;s.outline=outline->value();
            if(radius)s.pointSize=radius->value();
            if(fill)s.fill=fill->value()/100.;
            s.labelField=label->currentData().toInt();
            if(changed)classify(s,l.data,field->currentIndex(),method->currentData().toString(),
                                classes->value(),palette->currentIndex(),reverse->isChecked());
        }
        return l;
    }
    void schedule() {
        if(original.raster) {
            bool rgb=(mode->currentData()=="auto" && original.image.bands>=3) || mode->currentData()=="rgb";
            const bool relief=mode->currentData()=="relief";
            const bool ramp=mode->currentData()=="pseudo"||relief;
            colorRows->setRowVisible(units,relief);colorRows->setRowVisible(azimuth,relief);
            colorRows->setRowVisible(altitude,relief);colorRows->setRowVisible(vertical,relief);
            colorRows->setRowVisible(palette,ramp);colorRows->setRowVisible(reverse,ramp);
            hideZero->setEnabled(!rgb);
            colorRows->setRowVisible(bands[1],rgb);colorRows->setRowVisible(bands[2],rgb);
            stretch->setEnabled(mode->currentData()!="equalize");
            low->setEnabled(stretch->isEnabled()&&stretch->currentData()=="manual");high->setEnabled(low->isEnabled());
        } else {
            bool enable=method->currentIndex()>0;
            field->setEnabled(enable);palette->setEnabled(enable);reverse->setEnabled(enable);
            classes->setEnabled(enable && method->currentData()!="category");
            color->setEnabled(!enable);
        }
        ++revisions;
        if(task)task->stop=true;
        redraw.start(125);
    }
    void paintSample() {
        if(drawing.isRunning())return;
        started=revisions;
        try {
            auto layer=read();
            layer.visible=true;layer.groupEnabled=true;layer.selected.clear();
            legend->clear();
            const auto& s=layer.symbol;
            for(int i=0;i<s.palette.size();++i) {
                QPixmap pm(25,13);pm.fill(s.palette[i]);legend->addItem(new QListWidgetItem(QIcon(pm),legendCaption(layer,i)));
            }
            legend->setVisible(!s.palette.isEmpty());
            description->setText("正在绘制…");
            task=std::make_shared<Task>();
            drawing.setFuture(QtConcurrent::run([layer,job=task,cache=prior] {
                TaskScope scope(job.get());Frame frame;
                try {
                    Project scene;scene.crs=layer.crs();scene.layers={layer};scene.active=layer.id;
                    scene.view=layerExtent(layer,scene.crs);
                    return mygis::render(scene,RenderOptions{{600,482},1.5},cache);
                }catch(const Cancelled&){}
                catch(const std::exception& e){frame.errors<<QString::fromUtf8(e.what());}
                return frame;
            }));
        }catch(const std::exception& e){description->setText(QString::fromUtf8(e.what()));preview->clear();}
    }
public:
    Layer result;
    Style(QWidget* host,Layer l):QDialog(host),original(std::move(l)) {
        setWindowTitle("图层样式 · MYGIS");resize(744,qMin(712,screen()->availableGeometry().height()-76));
        auto* body=column(this,16,12);auto* heading=row();
        heading->addWidget(text("图层样式","title"));heading->addStretch();
        heading->addWidget(text(fontMetrics().elidedText(original.name,Qt::ElideMiddle,360),"muted"));body->addLayout(heading);
        auto* split=row(nullptr,0,13);body->addLayout(split,1);
        auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setMinimumWidth(326);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* inner=panel("surface");options=column(inner,15,11);
        opacity=number(0,100,original.opacity*100,5,0);opacity->setSuffix(" %");
        auto* line=row();line->addWidget(text("图层不透明度","label"));line->addStretch();line->addWidget(opacity);
        options->addLayout(line);
        options->addWidget(divider());
        if(original.raster)rasterControls();else vectorControls();
        options->addStretch();scroll->setWidget(inner);split->addWidget(scroll,1);
        auto* sample=panel("surface");auto* right=column(sample,14,10);
        right->addWidget(text("图层预览","label"));preview=new QLabel;preview->setAlignment(Qt::AlignCenter);
        preview->setMinimumSize(280,225);right->addWidget(preview);
        description=text({},"muted",true);right->addWidget(description);
        legend=new QListWidget;legend->setIconSize({25,13});legend->setSpacing(3);
        legend->hide();right->addWidget(legend,1);right->addStretch();
        split->addWidget(sample,1);
        auto* footer=row();footer->addStretch();
        auto* cancel=button("取消");auto* ok=button("应用样式","check","primary");
        footer->addWidget(cancel);footer->addWidget(ok);body->addLayout(footer);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(ok,&QPushButton::clicked,this,[this] {guard(this,[&]{result=read();accept();});});
        redraw.setSingleShot(true);connect(&redraw,&QTimer::timeout,this,&Style::paintSample);
        connect(&drawing,&QFutureWatcher<Frame>::finished,this,[this] {
            if(started!=revisions){if(!redraw.isActive())redraw.start(0);return;}
            auto frame=drawing.result();
            if(!frame.image.isNull()) {
                prior=frame.cache;
                preview->setPixmap(QPixmap::fromImage(frame.image.scaled(300,241,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
            }
            description->setText(frame.errors.isEmpty()?"预览按全图层范围绘制。":frame.errors.join("\n"));
        });
        for(auto* box:findChildren<QComboBox*>())connect(box,&QComboBox::currentIndexChanged,this,&Style::schedule);
        for(auto* box:findChildren<QDoubleSpinBox*>())connect(box,&QDoubleSpinBox::valueChanged,this,&Style::schedule);
        if(smooth)connect(smooth,&QCheckBox::toggled,this,&Style::schedule);
        schedule();
    }
    ~Style() override {
        if(task)task->stop=true;
        drawing.waitForFinished();
    }
};
}
bool editStyle(QWidget* host,Layer& layer) {
    Style dialog(host,layer);
    if(dialog.exec()!=QDialog::Accepted)return false;
    layer=dialog.result;
    return true;
}
}
