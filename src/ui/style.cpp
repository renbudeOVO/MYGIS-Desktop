#include "ui/dialogs.h"
#include "ui/compact_fields.h"
#include "ui/jobs.h"
#include "ui/widgets.h"
#include "analysis/classify.h"
#include "analysis/raster.h"
#include "core/geo.h"
#include "core/context.h"
#include "map/renderer.h"
#include "map/symbols.h"
#include "core/project.h"
#include "core/output.h"
#include "ui/map_preview.h"
#include <QFontComboBox>
#include <QJsonDocument>
#include <QLineEdit>
#include <QFileDialog>
#include <QHeaderView>
#include <QTableWidget>
#include <QTabWidget>
#include <QTabBar>
#include <QSlider>
#include <QDialog>
#include <QFormLayout>
#include <QTimer>
#include <QSpinBox>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QScrollArea>
#include <QColorDialog>
#include <QScreen>
#include <QPainter>

namespace mygis {
namespace {
QDoubleSpinBox* number(double min,double max,double value,double step=.1,int digits=2) {
    auto* box=new CompactDouble;
    box->setLocale(QLocale::c());box->setDecimals(digits);box->setRange(min,max);box->setValue(value);
    box->setSingleStep(step);box->setKeyboardTracking(false);
    return box;
}
QComboBox* combo() {
    auto* box=new QComboBox;
    box->setMinimumContentsLength(6);box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    return box;
}
QString geometryKind(const Layer& layer){
    const auto type=wkbFlatten(layer.data.geometryType);
    if(layer.raster)return "raster";
    if(type==wkbPoint||type==wkbMultiPoint)return "point";
    if(type==wkbLineString||type==wkbMultiLineString)return "line";
    if(type==wkbPolygon||type==wkbMultiPolygon)return "area";
    return "mixed";
}
void writeStyleFile(const Layer& l,const QString& path){
    NewDataset out(path);
    QJsonObject saved{{"format","MYGIS style"},{"version",1},{"kind",geometryKind(l)},{"style",styleJson(l)}};
    {
        QFile file(out.path());
        auto bytes=QJsonDocument(saved).toJson();
        if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.flush())problem("无法写入样式文件。");
    }
    out.commit();
}
Layer readStyleFile(const Layer& original,const QString& path){
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)||file.size()>1024*1024)problem("无法读取样式文件或文件过大。");
    auto raw=QJsonDocument::fromJson(file.readAll()).object();
    if(raw["format"]!="MYGIS style"||raw["version"].toInt()!=1||!raw["style"].isObject())problem("文件不是支持的 MYGIS 样式。");
    if(raw["kind"].toString()!=geometryKind(original))problem("请选择相同几何类型的样式，例如把线样式应用于道路。");
    auto layer=original;const auto payload=raw["style"].toObject();applyStyle(layer,payload);
    if(layer.raster){
        const auto& mode=layer.rasterStyle.mode;
        const int last=mode=="rgb"?std::max({payload["red"].toInt(),payload["green"].toInt(),payload["blue"].toInt()}):payload["red"].toInt();
        if(last>layer.image.bands)problem("该样式使用的波段编号超出了此栅格的范围。");
    }else if((payload["label"].toInt(-1)>=0&&layer.symbol.labelField<0)||
             (payload["classify"].toInt(-1)>=0&&layer.symbol.classifyField<0))
        problem("该样式引用的标注或分类字段不存在。请换用属性结构相同的图层。");
    return layer;
}
class Style final:public QDialog {
    Layer original;
    const Project* context;
    MapPreview* preview;
    QCheckBox *isolate;
    QTabWidget* tabs;
    QLabel *description,*classHint=nullptr;
    QVBoxLayout* options=nullptr;
    QFormLayout *form=nullptr,*colorRows=nullptr;
    QDoubleSpinBox *opacity=nullptr,*outline=nullptr,*radius=nullptr,*fill=nullptr,*low=nullptr,*high=nullptr,*gamma=nullptr;
    QComboBox *label=nullptr,*method=nullptr,*field=nullptr,*palette=nullptr,*mode=nullptr,*stretch=nullptr;
    QComboBox *bands[3]{},*units=nullptr;
    QDoubleSpinBox *azimuth=nullptr,*altitude=nullptr,*vertical=nullptr;
    QCheckBox *reverse=nullptr,*smooth=nullptr,*hideZero=nullptr;
    QSpinBox *classes=nullptr,*priority=nullptr,*digits=nullptr;
    QCheckBox *bold=nullptr,*italic=nullptr,*avoid=nullptr;
    QLineEdit *prefix=nullptr,*suffix=nullptr;
    QFontComboBox* family=nullptr;
    QComboBox *position=nullptr,*marker=nullptr,*dash=nullptr,*hatch=nullptr;
    QDoubleSpinBox *fontSize=nullptr,*haloWidth=nullptr,*dx=nullptr,*dy=nullptr,*angle=nullptr;
    QDoubleSpinBox *casing=nullptr,*offset=nullptr,*minScale=nullptr,*maxScale=nullptr;
    ColorChip *color=nullptr,*stroke=nullptr,*ink=nullptr,*halo=nullptr;
    QTableWidget* legend=nullptr;
    QWidget *legendPanel=nullptr,*typeControls=nullptr;
    QPushButton* ok=nullptr;
    Symbol classified;
    QTimer redraw;
    bool classifyPending=false,resetPreview=true,firstDraw=true;
    QString kind;
    void page(QString title){
        if(options)options->addStretch();
        auto* scroll=new QScrollArea;scroll->setFrameShape(QFrame::NoFrame);scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* inner=panel();options=column(inner,15,10);form=nullptr;scroll->setWidget(inner);
        tabs->addTab(scroll,title);
    }
    void section(QString name){
        if(form)options->addWidget(divider());
        options->addWidget(text(name,"label"));
        form=new QFormLayout;form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setHorizontalSpacing(12);form->setVerticalSpacing(9);options->addLayout(form);
    }
    QComboBox* choices(QList<QPair<QString,QString>> entries,QVariant initial,const char* name){
        auto* c=combo();c->setObjectName(name);
        for(const auto& [id,title]:entries)c->addItem(title,id);
        choose(c,initial);return c;
    }
    void vectorControls(){
        auto& s=original.symbol;
        bool line=kind=="line",point=kind=="point",mixed=kind=="mixed";
        page("符号");
        section(point?"点标记":line?"线路":"面填充");
        color=new ColorChip("主颜色",s.color);color->setObjectName("symbolColor");form->addRow("主颜色",color);
        if(point||mixed){
            marker=choices({{"circle","圆形"},{"square","方形"},{"diamond","菱形"},{"triangle","三角形"},
                            {"star","五角星"},{"pin","定位标记"},{"ring","空心圆"}},s.marker,"markerShape");
            for(int i=0;i<marker->count();++i){
                QPixmap pm(46,38);pm.fill(Qt::transparent);QPainter p(&pm);
                Symbol sample;sample.marker=marker->itemData(i).toString();sample.pointSize=5;
                paintKey(p,QRectF(2,1,42,36),1,sample,QColor("#137c70"));p.end();
                pm.setDevicePixelRatio(2);marker->setItemIcon(i,QIcon(pm));
            }
            form->addRow("形状",marker);
            radius=number(0,64,s.pointSize,.25);radius->setObjectName("symbolRadius");
            radius->setSpecialValueText("仅标注");form->addRow("点半径",radius);
        }
        if(!point&&!line){
            fill=number(0,100,s.fill*100,5,0);fill->setSuffix(" %");form->addRow("填充浓度",fill);
            hatch=combo();hatch->setObjectName("hatch");
            hatch->addItems({"纯色","左斜线","右斜线","交叉斜线","水平线","点阵"});hatch->setCurrentIndex(s.hatch);
            form->addRow("填充纹理",hatch);
        }
        if(!point){
            dash=combo();dash->addItems({"实线","虚线","点线","点划线","双点划线"});dash->setCurrentIndex(s.dash-1);
            for(int i=0;i<dash->count();++i){
                QPixmap pm(68,14);pm.fill(Qt::transparent);QPainter p(&pm);
                p.setPen(QPen(QColor("#346264"),2,static_cast<Qt::PenStyle>(i+1)));p.drawLine(1,7,67,7);p.end();
                dash->setItemIcon(i,QIcon(pm));
            }
            dash->setIconSize({68,14});form->addRow("线型",dash);
        }
        outline=number(0,32,s.outline,.25);form->addRow(line?"线条宽度":"边线宽度",outline);
        if(line||mixed){
            casing=number(0,16,s.casing,.25);casing->setObjectName("lineCasing");casing->setSpecialValueText("关闭");
            offset=number(-32,32,s.lineOffset,.5);offset->setObjectName("lineOffset");
            form->addRow("外描边宽度",casing);form->addRow("侧向偏移",offset);
        }
        stroke=new ColorChip("描边颜色",s.stroke,true);stroke->setObjectName("strokeColor");form->addRow(line?"外描边颜色":"边线颜色",stroke);
        options->addWidget(text(line?"加一圈浅色描边可以突出线路。多条路线重合时，分别设置正、负偏移。"
                                     :point?"半径设为 0 可只保留地名。可在「标注」选择字段和字号。":
                                      "想按面积、地类或其他字段上色，可切到「分类设色」。","muted",true));
        page("标注");
        auto& t=s.lettering;
        section("显示哪些文字");
        label=combo();label->setObjectName("labelField");label->addItem("不显示文字",-1);
        for(int i=0;i<original.data.fields.size();++i)label->addItem(original.data.fields[i].name,i);
        choose(label,s.labelField);form->addRow("标注字段",label);
        typeControls=panel();auto* saved=options;saved->addWidget(typeControls);
        options=column(typeControls,0,10);form=nullptr;
        section("字体与外观");
        family=new QFontComboBox;family->setObjectName("letterFamily");family->setCurrentFont(QFont(t.family));
        family->setMinimumContentsLength(7);family->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        family->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        form->addRow("字体",family);
        fontSize=number(5,96,t.size,.5,1);fontSize->setObjectName("labelSize");
        bold=new QCheckBox("加粗");bold->setChecked(t.bold);italic=new QCheckBox("斜体");italic->setChecked(t.italic);
        auto* look=row();look->addWidget(fontSize,1);look->addWidget(bold);look->addWidget(italic);form->addRow("字号",look);
        ink=new ColorChip("文字颜色",t.ink);form->addRow("文字颜色",ink);
        halo=new ColorChip("光晕颜色",t.halo);haloWidth=number(0,12,t.haloWidth,.2,1);haloWidth->setSpecialValueText("关闭");
        auto* edge=row();edge->addWidget(halo,2);edge->addWidget(haloWidth,1);form->addRow("光晕 / 宽度",edge);
        section("位置与避让");
        position=choices({{"auto","自动放置"},{"center","居中"},{"top","上方"},{"right","右侧"},
                           {"bottom","下方"},{"left","左侧"}},t.anchor,"labelPosition");
        if(line||mixed){position->addItem("沿线方向","along");choose(position,t.anchor);}
        form->addRow("放置方式",position);
        dx=number(-500,500,t.dx,1,1);dy=number(-500,500,t.dy,1,1);dx->setObjectName("labelDx");dy->setObjectName("labelDy");
        auto* offsetPair=row();offsetPair->addWidget(dx);offsetPair->addWidget(dy);form->addRow("右移 / 下移",offsetPair);
        angle=number(-180,180,t.angle,5,1);angle->setSuffix(" °");form->addRow("旋转角度",angle);
        priority=new QSpinBox;priority->setRange(0,10);priority->setValue(t.priority);priority->setObjectName("labelPriority");
        avoid=new QCheckBox("自动避让");avoid->setChecked(t.avoid);
        auto* place=row();place->addWidget(priority,1);place->addWidget(avoid);form->addRow("优先级",place);
        options->addWidget(text("数字越大越先放置。文字挤在一起时，可减少字号或放大地图。","muted",true));
        section("内容与显示比例尺");
        prefix=new QLineEdit(t.prefix);suffix=new QLineEdit(t.suffix);
        prefix->setMaxLength(60);suffix->setMaxLength(60);
        prefix->setObjectName("labelPrefix");suffix->setObjectName("labelSuffix");
        prefix->setPlaceholderText("例如 站点");suffix->setPlaceholderText("例如 米");
        auto* affix=row();affix->addWidget(prefix);affix->addWidget(suffix);form->addRow("前缀 / 后缀",affix);
        digits=new QSpinBox;digits->setRange(-1,10);digits->setSpecialValueText("保持原值");digits->setValue(t.decimals);
        form->addRow("保留小数位",digits);
        minScale=number(0,1.e10,t.minDenominator,1000,0);maxScale=number(0,1.e10,t.maxDenominator,1000,0);
        for(auto* box:{minScale,maxScale}){box->setSpecialValueText("不限");box->setPrefix("1 : ");}
        form->addRow("最小分母",minScale);form->addRow("最大分母",maxScale);
        options->addWidget(text("例如最大分母填 50000，只在 1∶50000 和更近的视野显示。","muted",true));
        options=saved;
        page("分类设色");
        section("按属性着色");
        method=combo();method->setObjectName("classMethod");method->addItem("统一颜色",QString{});method->addItem("唯一值 · 按类别","category");
        method->addItem("自然断点 · 聚类分级","natural");method->addItem("分位数 · 等数量","quantile");
        method->addItem("等间距 · 等值域","interval");choose(method,s.scheme);
        if(s.classifyField>=0 && !s.palette.isEmpty() && method->currentIndex()==0)method->setCurrentIndex(3);
        field=combo();field->setObjectName("classField");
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
        auto classifyChanged=[this]{classifyPending=true;schedule();};
        connect(method,&QComboBox::currentIndexChanged,this,[this,classifyChanged]{
            palette->setCurrentIndex(method->currentData().toString()=="category"?0:1);
            classifyChanged();
        });
        for(auto* box:{field,palette})connect(box,&QComboBox::currentIndexChanged,this,classifyChanged);
        connect(classes,&QSpinBox::valueChanged,this,classifyChanged);
        connect(reverse,&QCheckBox::toggled,this,classifyChanged);
        options->addWidget(text("右侧表格中单击色块可选色，双击文字可改图例。数值分级还可以直接改上限。","muted",true));
        classHint=text({},"notice",true);options->addWidget(classHint);
    }
    void rasterControls() {
        page("显示与配色");
        auto& s=original.rasterStyle;
        section("波段显示");
        mode=combo();mode->setObjectName("rasterMode");mode->addItem("自动 · 原始色表或合成","auto");mode->addItem("单波段灰度","gray");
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
        page("对比度与细节");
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
    Layer read(){
        Layer l=original;l.opacity=opacity->value()/100.;
        if(l.raster) {
            auto& s=l.rasterStyle;
            s.mode=mode->currentData().toString();s.stretch=stretch->currentData().toString();
            s.red=bands[0]->currentData().toInt();s.green=bands[1]->currentData().toInt();s.blue=bands[2]->currentData().toInt();
            s.ramp=palette->currentData().toString();s.reversed=reverse->isChecked();s.hideZero=hideZero->isChecked()&&hideZero->isEnabled();
            s.minimum=low->value();s.maximum=high->value();s.gamma=gamma->value();s.smooth=smooth->isChecked();
            s.exaggeration=vertical->value();s.sunAzimuth=azimuth->value();s.sunAltitude=altitude->value();
            s.heightUnit=units->currentData().toString();
            if(s.stretch=="manual"&&s.mode!="equalize"&&s.maximum<=s.minimum)problem("上限必须大于下限。");
            if(s.mode=="relief"){
                if(l.crs().isEmpty()||!l.image.georeferenced)problem("晕渲需要已经定位的高程影像。");
                heightToMetres(l.image.units.value(s.red-1),s.heightUnit);
            }
        }else{
            if(classifyPending){
                auto next=classified;
                classify(next,l.data,field->currentIndex(),method->currentData().toString(),classes->value(),
                         palette->currentIndex(),reverse->isChecked());
                classified=std::move(next);classifyPending=false;
            }
            l.symbol=classified;
            auto& s=l.symbol;
            s.color=color->color();s.outline=outline->value();s.stroke=stroke->color();
            if(radius){s.pointSize=radius->value();s.marker=marker->currentData().toString();}
            if(dash)s.dash=dash->currentIndex()+1;
            if(fill){s.fill=fill->value()/100.;s.hatch=hatch->currentIndex();}
            if(casing){s.casing=casing->value();s.lineOffset=offset->value();}
            s.labelField=label->currentData().toInt();
            auto& t=s.lettering;
            t.family=family->currentFont().family();t.size=fontSize->value();
            t.bold=bold->isChecked();t.italic=italic->isChecked();
            t.ink=ink->color();t.halo=halo->color();t.haloWidth=haloWidth->value();
            t.anchor=position->currentData().toString();
            t.dx=dx->value();t.dy=dy->value();t.angle=angle->value();
            t.priority=priority->value();t.avoid=avoid->isChecked();t.decimals=digits->value();
            t.prefix=prefix->text();t.suffix=suffix->text();
            t.minDenominator=minScale->value();t.maxDenominator=maxScale->value();
            if(s.labelField>=0&&t.maxDenominator>0&&t.minDenominator>t.maxDenominator)
                problem("最小分母不能超过最大分母。");
        }
        return l;
    }
    void schedule(){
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
        }else{
            bool enable=method->currentIndex()>0;
            field->setEnabled(enable);palette->setEnabled(enable);reverse->setEnabled(enable);
            classes->setEnabled(enable&&method->currentData()!="category");
            typeControls->setVisible(label->currentData().toInt()>=0);
            color->setToolTip(enable?"此处设置未分类要素的颜色，其他颜色请在分类表中调整":"更改主颜色");
        }
        redraw.start(95);ok->setEnabled(true);
    }
    void paintLegend(const Layer& layer){
        const auto& s=layer.symbol;
        legendPanel->setVisible(!layer.raster&&!s.palette.isEmpty()&&tabs->currentIndex()==2);
        if(legendPanel->isHidden()||legend->findChild<QLineEdit*>())return;
        QSignalBlocker lock(legend);
        auto old=legend->currentRow();
        legend->setRowCount(int(s.palette.size()));
        const auto numeric=s.scheme!="category";
        legend->setColumnHidden(2,!numeric);
        int total=0;
        QVector<int> count(s.palette.size());
        for(const auto& feat:layer.data.features){auto k=symbolClass(s,feat);if(k>=0){++count[k];++total;}}
        for(int i=0;i<s.palette.size();++i){
            auto* swatch=new QTableWidgetItem;
            QPixmap pm(64,35);pm.fill(Qt::transparent);QPainter p(&pm);
            p.setPen(Qt::NoPen);p.setBrush(s.palette.at(i));p.setRenderHint(QPainter::Antialiasing);
            p.drawRoundedRect(0,1,64,33,7,7);p.end();
            pm.setDevicePixelRatio(2.);swatch->setIcon(QIcon(pm));
            swatch->setToolTip("单击改色   "+s.palette.at(i).name());
            swatch->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable);
            legend->setItem(i,0,swatch);
            auto* title=new QTableWidgetItem(legendCaption(layer,i));
            title->setToolTip("双击编辑图例文字，清空恢复自动标题");legend->setItem(i,1,title);
            auto* upper=new QTableWidgetItem(i<s.breaks.size()?QString::number(s.breaks.at(i),'g',12):QString("—"));
            if(i>=s.breaks.size())upper->setFlags(swatch->flags());
            else upper->setToolTip("双击输入新的分级上限");
            legend->setItem(i,2,upper);
            auto* n=new QTableWidgetItem(QString::number(count.at(i)));n->setFlags(swatch->flags());
            n->setTextAlignment(Qt::AlignCenter);legend->setItem(i,3,n);
        }
        if(old>=0&&old<legend->rowCount())legend->setCurrentCell(old,1);
        classHint->setText(QString("%1 类   ·   %2 个要素参与分类   ·   %3 个其他或空值")
            .arg(s.palette.size()).arg(total).arg(layer.data.features.size()-total));
    }
    void changeLegend(int row,int column){
        auto& s=classified;
        if(row<0||row>=s.palette.size())return;
        auto value=legend->item(row,column)->text().simplified().left(180);
        if(column==1){
            s.captions.resize(s.palette.size());s.captions[row]=value;
        }else if(column==2&&row<s.breaks.size()){
            bool valid=false;auto x=value.toDouble(&valid);
            if(!valid||!std::isfinite(x)||(row>0&&x<=s.breaks[row-1])||(row+1<s.breaks.size()&&x>=s.breaks[row+1])){
                warn(this,"请填写一个比上一档大、比下一档小的数。");
            }else s.breaks[row]=x;
        }
        schedule();
    }
    void paintSample(){
        try{
            auto layer=read();layer.visible=true;layer.groupEnabled=true;layer.selected.clear();
            paintLegend(layer);
            Project scene;
            if(!context||isolate->isChecked()){
                scene.crs=layer.crs();scene.layers={layer};scene.active=layer.id;
                scene.view=layerExtent(layer,scene.crs);
                if(context)scene.background=context->background;
            }else{
                scene=*context;
                for(auto& item:scene.layers)if(item.id==layer.id)item=layer;
            }
            preview->updateScene(scene,firstDraw||resetPreview);
            resetPreview=false;firstDraw=false;ok->setEnabled(true);
        }catch(const std::exception& e){
            description->setText(QString::fromUtf8(e.what()));
            legendPanel->hide();ok->setEnabled(false);
        }
    }
    void legendWidget(QVBoxLayout* right){
        legendPanel=panel();auto* col=column(legendPanel,9,6);
        auto* head=row();head->addWidget(text("分类图例","label"));head->addStretch();
        head->addWidget(text("单击色块改色，双击文字重命名","muted"));col->addLayout(head);
        legend=new QTableWidget(0,4);legend->setObjectName("classLegend");
        legend->setHorizontalHeaderLabels({"颜色","图例文字","上限","数量"});
        legend->verticalHeader()->hide();legend->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);
        legend->setColumnWidth(0,61);legend->setColumnWidth(2,108);legend->setColumnWidth(3,66);
        legend->setIconSize({32,18});legend->setShowGrid(false);legend->setAlternatingRowColors(true);
        legend->setSelectionBehavior(QAbstractItemView::SelectRows);legend->setSelectionMode(QAbstractItemView::SingleSelection);
        legend->setMinimumHeight(104);legend->setMaximumHeight(214);col->addWidget(legend,1);
        right->addWidget(legendPanel);legendPanel->hide();
        connect(legend,&QTableWidget::cellChanged,this,&Style::changeLegend);
        connect(legend,&QTableWidget::cellClicked,this,[this](int i,int colIndex){
            if(colIndex!=0||i<0||i>=classified.palette.size())return;
            auto c=QColorDialog::getColor(classified.palette.at(i),this,"修改分类颜色");
            if(c.isValid()){classified.palette[i]=c;schedule();}
        });
    }
public:
    enum {Reload=27,Reset=28};
    Layer result;
    Style(QWidget* host,Layer l,const Project* scene):QDialog(host),original(std::move(l)),context(scene),
          classified(original.symbol),kind(geometryKind(original)){
        setObjectName("styleDialog");setWindowTitle("图层样式与标注  ·  "+original.name);
        setWindowFlags(windowFlags()|Qt::WindowMaximizeButtonHint);
        auto* outer=column(this,0,0);
        auto* header=panel();auto* top=row(header,13,10);outer->addWidget(header);
        top->addWidget(glyph("palette","#08796e",22));top->addWidget(text("样式与标注","heading"));
        auto* name=text(fontMetrics().elidedText(original.name,Qt::ElideMiddle,270),"badge");
        name->setToolTip(original.name);top->addWidget(name);
        top->addWidget(contextHelp(this,[this]()->QString{
            if(original.raster)return "影像转换和地形";
            return tabs->currentIndex()==1?"标注与地名微调":"整图配色与符号";
        }));top->addStretch();
        auto* load=button("读取样式","folder");auto* save=button("另存样式","save");
        top->addWidget(load);top->addWidget(save);outer->addWidget(divider());
        auto* body=row(nullptr,0,0);outer->addLayout(body,1);
        auto* left=panel();left->setFixedWidth(374);auto* side=column(left,0,0);
        auto* common=row(nullptr,14,8);side->addLayout(common);
        opacity=number(0,100,original.opacity*100,1,0);opacity->setSuffix(" %");
        opacity->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);opacity->setFixedWidth(92);
        auto* slider=new QSlider(Qt::Horizontal);slider->setRange(0,100);slider->setValue(qRound(opacity->value()));
        connect(slider,&QSlider::valueChanged,this,[this](int n){opacity->setValue(n);});
        connect(opacity,&QDoubleSpinBox::valueChanged,this,[slider](double n){slider->setValue(qRound(n));});
        common->addWidget(text("不透明度","label"));common->addWidget(slider,1);common->addWidget(opacity);
        tabs=new QTabWidget;tabs->setObjectName("styleTabs");tabs->setDocumentMode(true);
        tabs->tabBar()->setObjectName("studioSelector");tabs->tabBar()->setExpanding(true);
        if(original.raster)rasterControls();else vectorControls();
        options->addStretch();
        side->addWidget(tabs,1);body->addWidget(left);body->addWidget(divider(true));
        auto* right=column(nullptr,0,0);
        auto* toolbar=panel();auto* bar=row(toolbar,9,4);
        bar->addWidget(text("  实时预览","label"));bar->addStretch();
        isolate=new QCheckBox("只看当前层");isolate->setChecked(!context||!original.shown());
        isolate->setEnabled(context!=nullptr);bar->addWidget(isolate);bar->addSpacing(5);
        auto* zoomOut=tool("minus",{},"缩小");auto* zoomIn=tool("plus",{},"放大");
        auto* fit=tool("zoom","复位","回到初始视野");
        bar->addWidget(zoomOut);bar->addWidget(zoomIn);bar->addWidget(fit);right->addWidget(toolbar);
        preview=new MapPreview;right->addWidget(preview,1);
        description=text("滚轮缩放，拖动平移，双击复位。","muted",true);description->setMargin(9);
        description->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);right->addWidget(description);
        legendWidget(right);body->addLayout(right,1);
        outer->addWidget(divider());auto* footer=panel();auto* bottom=row(footer,12,7);
        auto* reset=button("恢复原样",{},"link");bottom->addWidget(reset);bottom->addStretch();
        auto* cancel=button("取消");ok=button("应用样式","check","primary");
        bottom->addWidget(cancel);bottom->addWidget(ok);outer->addWidget(footer);
        for(auto* b:findChildren<QPushButton*>())b->setAutoDefault(false);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(reset,&QPushButton::clicked,this,[this]{done(Reset);});
        connect(load,&QPushButton::clicked,this,[this]{guard(this,[&]{
            auto path=QFileDialog::getOpenFileName(this,"读取图层样式",{},"MYGIS 图层样式 (*.mystyle)");
            if(!path.isEmpty()){result=readStyleFile(original,path);done(Reload);}
        });});
        connect(save,&QPushButton::clicked,this,[this]{guard(this,[&]{
            auto layer=read();auto path=newFile(this,"另存图层样式",suggestFile(layer.name,"mystyle"),"MYGIS 图层样式 (*.mystyle)");
            if(!path.isEmpty()){writeStyleFile(layer,path);description->setText("已保存样式，未写入图层几何和源文件路径。");}
        });});
        connect(ok,&QPushButton::clicked,this,[this]{guard(this,[&]{result=read();accept();});});
        connect(zoomIn,&QToolButton::clicked,this,[this]{preview->zoom(1.5);});
        connect(zoomOut,&QToolButton::clicked,this,[this]{preview->zoom(1/1.5);});
        connect(fit,&QToolButton::clicked,preview,&MapPreview::reset);
        connect(isolate,&QCheckBox::toggled,this,[this]{resetPreview=true;schedule();});
        connect(preview,&MapPreview::finished,this,[this](int count,const QStringList& errors){
            if(!ok->isEnabled())return;
            auto tip=QString("滚轮缩放   /   拖动平移   /   双击复位");
            if(label&&label->currentIndex()>0)tip+=QString("      已放置 %1 条标注").arg(count);
            description->setText(errors.isEmpty()?tip:errors.join("   "));
        });
        redraw.setSingleShot(true);connect(&redraw,&QTimer::timeout,this,&Style::paintSample);
        connect(tabs,&QTabWidget::currentChanged,this,&Style::schedule);
        for(auto* box:findChildren<QComboBox*>())connect(box,&QComboBox::currentIndexChanged,this,&Style::schedule);
        for(auto* box:findChildren<QDoubleSpinBox*>())connect(box,&QDoubleSpinBox::valueChanged,this,&Style::schedule);
        for(auto* box:findChildren<QSpinBox*>())connect(box,&QSpinBox::valueChanged,this,&Style::schedule);
        for(auto* box:findChildren<QCheckBox*>())connect(box,&QCheckBox::toggled,this,&Style::schedule);
        for(auto* box:findChildren<ColorChip*>())connect(box,&ColorChip::changed,this,&Style::schedule);
        if(!original.raster)for(auto* box:{prefix,suffix})connect(box,&QLineEdit::textChanged,this,&Style::schedule);
        resize(QSize(1030,730).boundedTo(screen()->availableGeometry().size()-QSize(40,70)));
        schedule();
    }
};
}
bool editStyle(QWidget* host,Layer& layer,const Project* context){
    Layer working=layer;
    for(;;){
        Style dialog(host,working,context);
        auto action=dialog.exec();
        if(action==Style::Reset){working=layer;continue;}
        if(action==Style::Reload){working=dialog.result;continue;}
        if(action!=QDialog::Accepted)return false;
        layer=dialog.result;return true;
    }
}
}
