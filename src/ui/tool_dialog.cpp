#include "ui/task_data.h"
#include "ui/tool_dialog.h"
#include "ui/widgets.h"
#include "ui/dialogs.h"
#include "ui/jobs.h"
#include "ui/catalog.h"
#include "analysis/formula.h"
#include "core/context.h"
#include "core/geo.h"
#include "core/project.h"

#include <QCheckBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QStandardPaths>

namespace mygis {
namespace {
QDoubleSpinBox* number(double lo,double hi,double initial,int digits=3) {
    auto* spin=new QDoubleSpinBox;
    spin->setDecimals(digits);spin->setRange(lo,hi);spin->setValue(initial);
    spin->setLocale(QLocale::c());spin->setKeyboardTracking(false);
    spin->setMinimumWidth(110);
    return spin;
}
QComboBox* combo() {
    auto* c=new QComboBox;
    c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    c->setMinimumContentsLength(8);
    c->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    return c;
}
QString roleA(const QString& id) {
    if (id=="ndvi"||id=="savi") return "A  近红外";
    if (id=="ndwi") return "A  绿光";
    if (id=="ndbi") return "A  短波红外";
    return "A  输入波段";
}
QString roleB(const QString& id) {
    if(id=="ndvi"||id=="savi")return "B  红光";
    if(id=="ndwi"||id=="ndbi")return "B  近红外";
    return "B  参考波段";
}
bool terrainOp(const QString& id) {
    return QStringList{"slope","aspect","hillshade","TRI","TPI","roughness","contours"}.contains(id);
}
QVector<int> parseBandList(const QString& text,int count) {
    QVector<int> ids;
    for(auto v:text.split(QRegularExpression("[，,;；\\s]+"),Qt::SkipEmptyParts)) {
        int i=v.toInt();
        if(i<1 || i>count) problem("波段编号超出范围。请从 1 开始，用逗号分隔。");
        ids.append(i);
    }
    return ids;
}
}

QString outputFolder() {
    QString path=QSettings().value("results").toString();
    if (!path.isEmpty() && QDir(path).exists()) return path;
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)+"/MYGIS";
}
QComboBox* spatialReferences(const Project& project,QString preferred) {
    auto* box=combo();
    box->setEditable(true);box->setInsertPolicy(QComboBox::NoInsert);
    auto add=[&](QString caption,QString code) {
        if(box->findData(code)<0) box->addItem(caption,code);
    };
    add("WGS 84 经纬度 · EPSG:4326","4326");
    add("CGCS2000 经纬度 · EPSG:4490","4490");
    add("Web 墨卡托 · EPSG:3857","3857");
    for(const auto& layer:project.layers) if(!layer.crs().isEmpty()) {
        QString id=crsId(layer.crs());
        if(id.startsWith("EPSG:")) add(layer.name+" · "+id,id.mid(5));
    }
    for(int zone=43;zone<=53;++zone)
        add(QString("WGS 84 / UTM %1N · EPSG:%2").arg(zone).arg(32600+zone),QString::number(32600+zone));
    if (preferred.startsWith("EPSG:"))preferred=preferred.mid(5);
    if(!preferred.isEmpty() && box->findData(preferred)<0 && preferred.toInt()>0)
        box->addItem("EPSG:"+preferred,preferred);
    choose(box,preferred);
    return box;
}
QString targetReference(const QComboBox* b) {
    auto code=b->currentText().trimmed();
    int idx=b->findText(code);
    if(idx>=0)code=b->itemData(idx).toString();
    parseCrs(code,true);return code;
}

ToolDialog::ToolDialog(QWidget* parent,const Project& p,QString key,QRectF extent)
    :QDialog(parent),project(p),id(std::move(key)),clip(extent) {
    auto& def=spec(id);
    setWindowTitle(def.name+" · MYGIS");setMinimumWidth(462);
    auto* root=column(this,0,0);
    auto* header=panel();
    auto* title=column(header,19,7);auto* heading=row();
    heading->addWidget(glyph(def.icon,"#087a6d",24));heading->addWidget(text(def.name,"title"));
    heading->addStretch();heading->addWidget(contextHelp(this,def.name));title->addLayout(heading);
    auto note=def.note;
    if (terrainOp(id) && id!="contours") note="自动应用高程波段的比例和偏移。经纬度、网络墨卡托或非米制图幅将转到局部米制网格，结果在详情中注明。";
    title->addWidget(text(note.isEmpty()?def.description:note,"muted",true));
    root->addWidget(header);root->addWidget(divider());
    auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);
    auto* inner=panel();content=column(inner,18,11);
    createInputs();createOptions();createOutput();
    warning=text({},"error",true);warning->hide();content->addWidget(warning);
    content->addStretch();
    scroll->setWidget(inner);scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    root->addWidget(scroll,1);
    root->addWidget(divider());
    auto* footer=row(nullptr,14,9);
    footer->addStretch();
    auto* cancel=button("取消");auto* go=button("运行并添加","play","primary");
    go->setAccessibleName("运行并添加");
    footer->addWidget(cancel);footer->addWidget(go);
    root->addLayout(footer);
    connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
    connect(go,&QPushButton::clicked,this,&ToolDialog::apply);
    if(a)connect(a,&QComboBox::currentIndexChanged,this,&ToolDialog::updateInputs);
    if(terrainOp(id)&&bandA)connect(bandA,&QComboBox::currentIndexChanged,this,&ToolDialog::updateInputs);
    if(b)connect(b,&QComboBox::currentIndexChanged,this,&ToolDialog::updateInputs);
    if(format)connect(format,&QComboBox::currentIndexChanged,this,&ToolDialog::updateOutput);
    updateInputs();
    int available=screen()->availableGeometry().height();
    resize(550,std::clamp(inner->sizeHint().height()+header->sizeHint().height()+85,400,std::max(430,available-100)));
}
void ToolDialog::group(const QString& title) {
    if(form) content->addWidget(divider());
    content->addWidget(text(title,"label"));
    form=new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setLabelAlignment(Qt::AlignLeft|Qt::AlignVCenter);
    form->setHorizontalSpacing(16);form->setVerticalSpacing(9);
    content->addLayout(form);
}

QComboBox* ToolDialog::layerBox(bool raster,bool second) {
    auto* box=combo();
    box->setObjectName(second?"secondaryLayer":"primaryLayer");
    int best=-999;
    int idx=-1;
    for(const auto& l:project.layers) {
        if (raster!=l.raster) continue;
        QString suffix=l.raster?QString(" · %1 波段").arg(l.image.bands):" · "+layerSummary(l);
        box->addItem(l.name+suffix,l.id);
        auto kind=wkbFlatten(l.data.geometryType);
        bool point=kind==wkbPoint||kind==wkbMultiPoint;
        bool poly=kind==wkbPolygon||kind==wkbMultiPolygon;
        int score=(l.id==project.active?6:0)+(l.shown()?1:0);
        if(pointSurface(id)) {
            if(!point){box->removeItem(box->count()-1);continue;}
            if(id=="idw")for(const auto& f:l.data.fields)
                if(f.type==OFTInteger||f.type==OFTInteger64||f.type==OFTReal){score+=12;break;}
        }
        if (second && a && l.id==a->currentData().toUuid() && !bandPair(id)) score-=20;
        if (second && (id=="farther"||id=="nearby"||id=="nearest"||id=="sample"||id=="count") && point) score+=10;
        if ((second && (id=="mask"||id=="zonal"||id=="clip"||id=="within"||id=="difference")) ||
            (!second && (id=="farther"||id=="geometry"||id=="count"||id=="boundary"))) {
            if(poly)score+=12;
            if (l.name.contains("地块"))score+=8;
        }
        if (terrainOp(id)) {
            if(elevationHint(l))score+=12;
            else if(id!="contours"&&!heightCaution(l,1).isEmpty())score-=10;
        }
        if ((id=="ndvi"||id=="ndwi"||id=="savi")&&infraredHint(l))score+=9;
        if (raster && bandPair(id) && a && second && l.id==a->currentData().toUuid())
            score+=l.image.bands>=2?10:-30;
        if (raster && bandPair(id) && l.image.bands>=4) score+=4;
        if ((id=="pca"||id=="kmeans")&&l.image.bands>=2)score+=10;
        if(id=="quality") {
            bool quality=l.name.contains("scl",Qt::CaseInsensitive)||l.name.contains("qa_pixel",Qt::CaseInsensitive)||l.name.contains("质量");
            if(quality)score+=second?12:-10;
            else if(!second&&l.image.bands>=2)score+=2;
        }
        if (score>best){best=score;idx=box->count()-1;}
    }
    if(idx>=0) box->setCurrentIndex(idx);
    else box->setPlaceholderText(pointSurface(id)?"请先添加点图层":raster?"请先添加栅格":"请先添加矢量");
    return box;
}

void ToolDialog::createInputs() {
    group("输入数据");
    if(id=="merge"){
        sources=new QListWidget;sources->setObjectName("mergeLayers");
        sources->setDragDropMode(QListWidget::InternalMove);sources->setMinimumHeight(184);
        for(const auto& l:project.layers)if(!l.raster){
            auto* item=new QListWidgetItem(l.name+" · "+layerSummary(l),sources);
            item->setData(Qt::UserRole,l.id);item->setToolTip(crsName(l.crs()));
            item->setFlags(item->flags()&~Qt::ItemIsDropEnabled);
            item->setCheckState(l.id==project.active?Qt::Checked:Qt::Unchecked);
        }
        form->addRow(text("勾选至少两个同类图层，拖动行调整顺序。第一个勾选的图层决定输出坐标系。","muted",true));
        form->addRow(sources);
        onlyA=new QCheckBox("仅使用各图层中已选中的要素");form->addRow(onlyA);
        return;
    }
    if(multipleFiles(id)) {
        sources=new QListWidget;sources->setDragDropMode(QListWidget::InternalMove);
        sources->setMinimumHeight(135);sources->setMaximumHeight(180);
        for (const auto& l:project.layers) if(l.raster) {
            auto* item=new QListWidgetItem(l.name+" · "+l.image.type,sources);
            item->setData(Qt::UserRole,l.id);
            item->setFlags(item->flags()&~Qt::ItemIsDropEnabled);
            item->setCheckState(l.image.bands==1 || id=="mosaic" ? Qt::Checked:Qt::Unchecked);
        }
        form->addRow(text("勾选参与处理的文件，拖动改变顺序。首个勾选项作为基准。","muted",true));
        form->addRow(sources);
        if(id=="stack") {
            auto* preview=button("预览前三个波段的 RGB 组合","image");
            form->addRow(preview);connect(preview,&QPushButton::clicked,this,&ToolDialog::previewStack);
        }
        return;
    }
    const bool ras=primaryRaster(id);
    a=layerBox(ras,false);form->addRow(bandPair(id)?"影像 A":id=="rasterize"?"参考栅格":"输入图层",a);
    if (!ras) {
        onlyA=new QCheckBox("仅处理选中的要素");form->addRow({},onlyA);
    }
    if (ras && (bandPair(id)||terrainOp(id)||id=="extract"||id=="zonal"||id=="sample"||
                id=="polygonize"||id=="reclass"||id=="scale"||id=="equalize")) {
        bandA=combo();bandA->setObjectName("bandA");form->addRow(bandPair(id)?roleA(id):"波段",bandA);
    }
    if (pairOperation(id)||usesMask(id)||bandPair(id)||id=="align"||id=="quality") {
        const bool otherRaster=bandPair(id)||id=="align"||id=="quality";
        b=layerBox(otherRaster,true);
        form->addRow(bandPair(id)?"影像 B":id=="quality"?"质量影像":id=="align"?"参考网格":id=="sample"?"采样点":
                     id=="mask"||id=="zonal"||id=="clip"?"边界图层":"参照图层",b);
        if(!otherRaster) {
            onlyB=new QCheckBox("仅使用参照图层中的选中要素");form->addRow({},onlyB);
        }
        if(bandPair(id)||id=="quality") {bandB=combo();bandB->setObjectName("bandB");form->addRow(id=="quality"?"标记波段":roleB(id),bandB);}
    }
    info=text({},"muted",true);form->addRow(info);
    if(!pointSurface(id)&&(!ras || usesMask(id)) && !QStringList{"repair","reproject","explode"}.contains(id)) {
        repair=new QCheckBox("遇到无效几何时，先修复副本");
        repair->setChecked(true);form->addRow(repair);
    }
}


SurfaceOptions ToolDialog::surfaceOptions()const {
    SurfaceOptions options;
    options.density=id=="density";
    if(!surfaceField->currentData().isValid())problem("请选择有数值字段的点图层。");
    options.field=surfaceField->currentData().toInt();
    options.cell=surfaceCell->value();
    options.radius=surfaceRadius->value();
    const auto key=surfaceRef->currentData().toUuid();
    if(!key.isNull())options.reference=requireLayer(project,key).image;
    if(surfacePower){
        options.power=surfacePower->value();
        options.minimum=int(leastPoints->value());
        options.maximum=int(mostPoints->value());
    }
    return options;
}

void ToolDialog::surfaceControls(){
    const bool density=id=="density";
    group(density?"密度设置":"插值设置");
    surfaceField=combo();surfaceField->setObjectName("surfaceField");
    surfaceField->setPlaceholderText("请先添加数值字段");
    form->addRow(density?"点权重":"观测值",surfaceField);
    surfaceRadius=number(.001,1e8,density?750:1400,3);surfaceRadius->setSuffix(" 米");
    form->addRow("搜索半径",surfaceRadius);
    if(!density){
        surfacePower=number(.1,12,2,2);form->addRow("距离幂指数",surfacePower);
        auto* pair=row();
        leastPoints=number(1,512,3,0);mostPoints=number(1,512,12,0);
        leastPoints->setPrefix("至少 ");mostPoints->setPrefix("最多 ");
        pair->addWidget(leastPoints);pair->addWidget(mostPoints);
        form->addRow("邻近位置",pair);
    }
    surfaceRef=combo();surfaceRef->setObjectName("surfaceRef");
    surfaceRef->addItem("自动建网格 · 边缘外扩一个半径",QUuid{});
    for(const auto& layer:project.layers)if(layer.raster)surfaceRef->addItem("对齐至 "+layer.name,layer.id);
    form->addRow("范围与投影",surfaceRef);
    surfaceCell=number(.001,1e7,30,3);surfaceCell->setSuffix(" 米");
    form->addRow("像元边长",surfaceCell);
    auto* check=button("估算输出大小","grid");check->setObjectName("estimateSurface");
    auto* summary=text({},"muted",true);summary->setObjectName("surfaceEstimate");
    form->addRow("",check);form->addRow(summary);
    auto reset=[this,summary]{
        surfaceCell->setEnabled(surfaceRef->currentIndex()==0);
        summary->clear();summary->hide();
    };
    for(auto* box:{surfaceField,surfaceRef,a})connect(box,&QComboBox::currentIndexChanged,this,reset);
    for(auto* box:{surfaceCell,surfaceRadius,leastPoints,mostPoints})if(box)
        connect(box,&QDoubleSpinBox::valueChanged,this,reset);
    if(onlyA)connect(onlyA,&QCheckBox::toggled,this,reset);
    reset();
    connect(check,&QPushButton::clicked,this,[this,summary]{
        guard(this,[&]{
            const auto& layer=requireLayer(project,a->currentData().toUuid());
            auto options=surfaceOptions();
            bool selected=onlyA&&onlyA->isChecked();
            SurfaceGrid grid;
            if(!tryTask(this,"估算网格大小",[&]{
                grid=planSurface(selected?subset(layer.data,layer.selected):layer.data,options);
            }))return;
            summary->setText(QString("%1 × %2   ·   %3   ·   未压缩约 %4 MB")
                .arg(grid.width).arg(grid.height).arg(crsId(grid.crs))
                .arg(grid.pixels()*4e-6,0,'g',3));
            summary->show();
        });
    });
}

void ToolDialog::createOptions() {
    if(pointSurface(id))surfaceControls();
    if(terrainOp(id)&&id!="contours") {
        group("地形参数");
        heightChoice=combo();
        heightChoice->addItem("读取影像单位，缺失时按米","auto");
        heightChoice->addItem("米","m");heightChoice->addItem("厘米","cm");
        heightChoice->addItem("英尺","ft");heightChoice->addItem("美国测量英尺","us-ft");
        form->addRow("高度单位",heightChoice);
        if(id=="slope") {
            slopeChoice=combo();slopeChoice->addItems({"角度（°）","百分比（升高 / 水平距离）"});
            form->addRow("坡度表示",slopeChoice);
        }
        if(id=="hillshade") {
            azimuth=number(0,360,315,1);altitude=number(.1,89.9,45,1);exaggeration=number(.01,1000,1,2);
            azimuth->setSuffix("°");altitude->setSuffix("°");exaggeration->setSuffix(" 倍");
            form->addRow("光源方位角",azimuth);form->addRow("光源高度角",altitude);
            form->addRow("垂直夸张",exaggeration);
            form->addRow(text("方位角从网格北顺时针计算。315° 为西北光，调低高度角能突出浅缓起伏。","muted",true));
        }
    }
    if(id=="polygonize"){
        group("图斑规则");
        value=number(1,1e9,1,0);value->setSuffix(" 个像元");
        form->addRow("最小图斑",value);
        diagonal=new QCheckBox("对角相接也合并（八邻域）");form->addRow(diagonal);
        form->addRow(text("小于阈值的图斑会从结果中移除，原图保留。","muted",true));
    }
    if (id=="buffer" || id=="farther" || id=="nearby" || id=="simplify" || id=="contours") {
        group("分析参数");
        value=number(id=="buffer"?-1e7:0,1e8,id=="contours"?10:id=="simplify"?5:500,3);
        value->setSuffix(id=="contours"?" 高程单位":" m");
        form->addRow(id=="contours"?"等高距":id=="simplify"?"简化容差":"距离",value);
    }
    if (id=="dissolve" || id=="rasterize") {
        field=combo();form->addRow(id=="dissolve"?"分组字段":"像元值字段",field);
    }
    if (id=="rproject" || id=="reproject") {
        group("目标坐标系");
        crs=spatialReferences(project);
        form->addRow(withReferenceSearch(crs));form->addRow(text("可直接输入 EPSG 编号，或搜索名称、中央经线与分带。","muted",true));
    }
    if(QStringList{"rproject","align","resample","mosaic"}.contains(id)) {
        if (id!="rproject") group("网格设置");
        if (id=="resample") {value=number(0,1e9,10,9);form->addRow("像元大小",value);}
        resampling=combo();
        for(auto pair:QVector<QStringList>{{"最近邻 · 分类与原值","near"},{"双线性 · 连续影像","bilinear"},
             {"三次卷积 · 连续影像","cubic"},{"众数 · 分类图","mode"},{"平均值 · 降采样","average"},
             {"最小值","min"},{"最大值","max"},{"中位数","med"}})resampling->addItem(pair[0],pair[1]);
        form->addRow("重采样",resampling);
    }
    if(id=="quality") {
        group("筛选方式");
        qaPolicy=combo();qaPolicy->setObjectName("qualityMode");
        qaPolicy->addItem("Sentinel-2 L2A   ·   SCL","scl");
        qaPolicy->addItem("Landsat 8 / 9 Collection 2   ·   QA_PIXEL","landsat89");
        qaPolicy->addItem("仅保留指定代码","keep");qaPolicy->addItem("排除指定代码","reject");
        if(b->currentText().contains("qa_pixel",Qt::CaseInsensitive))qaPolicy->setCurrentIndex(1);
        form->addRow("质量规则",qaPolicy);
        expression=new QLineEdit;expression->setObjectName("qualityCodes");expression->setPlaceholderText("例如 4,5,6");
        form->addRow("整数代码",expression);
        auto* hint=text({},"muted",true);form->addRow(hint);
        auto update=[this,hint,options=form] {
            int rule=qaPolicy->currentIndex();
            options->setRowVisible(expression,rule>=2);
            hint->setText(rule==0?"保留 4 植被、5 非植被地表和 6 水体。其余类别及空值排除。":
                rule==1?"排除第 0 至 5 位任一为 1 的像元，包括填充、扩张云、卷云、云、云影和雪。":
                "输入 0 至 65535 的整数代码，用逗号分隔。质量波段的无效值始终排除。");
        };
        connect(qaPolicy,&QComboBox::currentIndexChanged,this,update);
        update();
        qaAlign=new QCheckBox("网格不同时，将质量影像按最近邻对齐至原图");
        qaAlign->setChecked(true);form->addRow({},qaAlign);
        qaCalibrate=new QCheckBox("按原图各波段记录的乘数和偏移直接定标");
        qaCalibrate->setObjectName("qualityCalibrate");form->addRow({},qaCalibrate);
        form->addRow(text("未勾选定标时，保留原始数值和定标参数。","muted",true));
    }
    if(id=="pca"||id=="kmeans") {
        group("光谱设置");
        bool pca=id=="pca";
        expression=new QLineEdit;expression->setObjectName("spectralBands");
        expression->setPlaceholderText("留空选全部，或输入 1, 2, 3, 4");
        form->addRow("输入波段",expression);
        value=number(pca?0:2,pca?16:24,pca?0:5,0);
        value->setObjectName("componentsOrClasses");
        if(pca)value->setSpecialValueText("保留全部主成分");
        form->addRow(pca?"输出数量":"类别数量",value);
        standardize=new QCheckBox("逐波段标准化，使每个波段的方差为 1");
        standardize->setChecked(!pca);
        form->addRow({},standardize);
        form->addRow(text("选 2 至 16 个波段，使用原始像元值。透明度通道自动排除，请手动排除质量标记和云掩膜波段。","muted",true));
    }
    if(id=="formula" || id=="reclass" || id=="reorder") {
        group(id=="formula"?"运算公式":id=="reclass"?"分界值（逗号隔开）":"波段顺序");
        expression=new QLineEdit(id=="formula"?"(A - B) / (A + B)":id=="reclass"?"0, 0.2, 0.5":"3, 2, 1");
        form->addRow(expression);
    }
    if (id=="rclip") {
        group("裁剪范围");
        auto* layout=row();
        layout->addWidget(text(clip.isValid()?"已选地图矩形":"当前地图视野","notice"),1);
        auto* draw=button("地图框选","select");layout->addWidget(draw);form->addRow(layout);
        connect(draw,&QPushButton::clicked,this,[this]{request.first=a->currentData().toUuid();request.raster.output=output->text();drawClip=true;reject();});
    }
    if (bandPair(id) || id=="scale") {
        group("运算前定标   ·   原始值 × 乘数 + 偏移");
        preset=combo();preset->setObjectName("calibration");
        preset->addItems({"使用原始值或自填参数","读取各波段的比例与偏移","Landsat Collection 2 L2 · 地表反射率","反射率 × 0.0001，无附加偏移"});
        form->addRow("参数来源",preset);
        auto coefficients=[&](QString caption,QDoubleSpinBox*& f,QDoubleSpinBox*& o) {
            auto* pair=row();
            f=number(-1e10,1e10,1,12);o=number(-1e10,1e10,0,10);
            f->setObjectName("factor"+caption);o->setObjectName("offset"+caption);
            pair->addWidget(text(caption+" 乘数","muted"));pair->addWidget(f,1);
            pair->addWidget(text("偏移","muted"));pair->addWidget(o,1);
            auto* fields=panel();fields->setLayout(pair);form->addRow(fields);
            return fields;
        };
        coefficients("A",factor,offset);
        if(bandPair(id)) {
            independent=new QCheckBox("为 B 单独设置乘数与偏移");form->addRow(independent);
            auto* rowB=coefficients("B",factorB,offsetB);
            rowB->hide();
            connect(independent,&QCheckBox::toggled,rowB,&QWidget::setVisible);
        }
        connect(preset,&QComboBox::currentIndexChanged,this,&ToolDialog::calibrationPreset);
        for(auto* band:{bandA,bandB}) if(band)
            connect(band,&QComboBox::currentIndexChanged,this,[this]{if(preset->currentIndex()==1)calibrationPreset();});
        form->addRow(text("仅在与产品说明一致时使用预设。源文件未提供参数时按 1 和 0 读取。","muted",true));
    }
    if(id=="convert") {
        group("格式与精度");
        format=combo();
        for (auto pair:QVector<QStringList>{{"GeoTIFF  ·  .tif","GTiff"},{"云优化 GeoTIFF  ·  .tif","COG"},
            {"ENVI  ·  .dat + .hdr","ENVI"},{"ERDAS IMAGINE  ·  .img","HFA"},{"ASCII Grid  ·  .asc","AAIGrid"},
            {"PNG  ·  展示图","PNG"},{"JPEG  ·  有损展示图","JPEG"},{"JPEG 2000  ·  .jp2","JP2OpenJPEG"}})
            format->addItem(pair[0],pair[1]);
        format->setObjectName("outputFormat");
        form->addRow("输出格式",format);
        storage=combo();storage->addItems({"BSQ","BIL","BIP"});form->addRow("波段排列",storage);
        type=combo();type->addItem("保持原精度","");
        for (auto* t:{"Byte","UInt16","Int16","UInt32","Int32","Float32","Float64"}) type->addItem(t,t);
        form->addRow("像元类型",type);
        expression=new QLineEdit;expression->setPlaceholderText("留空保留全部，例如 3,2,1");
        expression->setObjectName("bandOrder");
        form->addRow("输出波段",expression);
        nullMode=combo();nullMode->setObjectName("nodataMode");
        nullMode->addItems({"沿用原图 NoData","替换无效值与掩膜","仅修正标记，保留原像元"});
        noData=number(-1e20,1e20,-9999.,8);noData->setEnabled(false);
        auto* nullRow=row();nullRow->addWidget(nullMode,3);nullRow->addWidget(noData,2);
        form->addRow("无效值",nullRow);
        connect(nullMode,&QComboBox::currentIndexChanged,this,[this](int index){
            noData->setEnabled(index>0 && !byte->isChecked());
        });
        byte=new QCheckBox("按各波段估计的 2%–98% 拉伸至 8 位，仅用于展示");
        form->addRow(byte);
        connect(byte,&QCheckBox::toggled,this,[this](bool on) {
            type->setDisabled(on);nullMode->setDisabled(on);
            noData->setEnabled(!on&&nullMode->currentIndex()>0);
        });
        pyramids=new QCheckBox("生成内置金字塔，加快大图缩放");pyramids->setChecked(true);form->addRow(pyramids);
    }
}

void ToolDialog::createOutput() {
    if (vectorOutput(id)) {
        group("结果图层");
        name=new QLineEdit;form->addRow(name);
        form->addRow(text("结果将添加到地图，保存工程时一并保留。需要独立文件时可再导出。","muted",true));
    } else {
        group("输出到新文件");
        auto* path=row();
        output=new QLineEdit;output->setObjectName("outputFile");output->setClearButtonEnabled(true);
        auto* pick=button("浏览");
        path->addWidget(output,1);path->addWidget(pick);form->addRow(path);
        connect(pick,&QPushButton::clicked,this,[this] {
            QString dest=newFile(this,"选择输出文件",output->text(),"输出数据 (*."+extension+")");
            if (!dest.isEmpty()) output->setText(dest);
        });
    }
}

void ToolDialog::calibrationPreset() {
    int choice=preset->currentIndex();
    auto fill=[&](QComboBox* ref,QComboBox* band,QDoubleSpinBox* m,QDoubleSpinBox* c) {
        double k=choice==2?.0000275:choice==3?.0001:1.,d=choice==2?-.2:0.;
        if(choice==1 && ref->currentIndex()>=0 && band->currentIndex()>=0) {
            const auto& info=requireLayer(project,ref->currentData().toUuid()).image;
            int i=band->currentData().toInt()-1;
            k=info.scales.value(i,1.);d=info.offsets.value(i);
        }
        m->setValue(k);c->setValue(d);
        m->setReadOnly(choice!=0);c->setReadOnly(choice!=0);
    };
    fill(a,bandA,factor,offset);
    if(independent) {
        independent->setChecked(choice==1);
        independent->setEnabled(choice==0);
        fill(b,bandB,factorB,offsetB);
    }
}

void ToolDialog::updateInputs() {
    auto refresh=[&](QComboBox* source,QComboBox* band,QCheckBox* check,bool second) {
        if (!source || source->currentIndex()<0 || (sender()==bandA&&bandA) || (sender()==a && second) || (b && sender()==b && !second))return;
        auto& layer=requireLayer(project,source->currentData().toUuid());
        if (band) {
            auto was=band->currentData().toInt();
            band->clear();
            for (int i=1;i<=layer.image.bands;++i) {
                const auto& n=layer.image.bandNames.at(i-1);
                band->addItem(n==QString("波段 %1").arg(i)?n:QString("%1 · %2").arg(i).arg(n),i);
            }
            int prefer=was?was:(second&&id!="quality"?2:1);
            for (int i=0;i<layer.image.bands;++i) {
                const auto desc=layer.image.bandNames[i].toLower();
                QString role=second?roleB(id):roleA(id);
                if ((role.contains("近红外") && desc.contains("nir")) ||
                    (role.contains("红光") && desc=="red") ||
                    (role.contains("绿光") && desc=="green") ||
                    (role.contains("短波") && desc.contains("swir"))) prefer=i+1;
            }
            if(!second&&terrainOp(id))prefer=std::max(1,elevationBand(layer));
            choose(band,prefer);
        }
        if(check) {
            check->setVisible(!layer.selected.isEmpty());
            check->setText(QString("仅使用已选的 %1 个要素").arg(layer.selected.size()));
            check->setChecked(!layer.selected.isEmpty());
        }
        if(surfaceField&&!second){
            surfaceField->clear();
            if(id=="density")surfaceField->addItem("每个点计 1 次",-1);
            for(int i=0;i<layer.data.fields.size();++i){
                const auto& f=layer.data.fields.at(i);
                if(f.type==OFTInteger||f.type==OFTInteger64||f.type==OFTReal)
                    surfaceField->addItem(f.name,i);
            }
            if(surfaceField->count())surfaceField->setCurrentIndex(0);
        }
        if (field && ((second&&id=="rasterize")||(!second&&id=="dissolve"))) {
            field->clear();field->addItem(id=="dissolve"?"全部融合":"固定值 1",-1);
            for(int i=0;i<layer.data.fields.size();++i)field->addItem(layer.data.fields[i].name,i);
        }
    };
    refresh(a,bandA,onlyA,false);refresh(b,bandB,onlyB,true);
    if (a && a->currentIndex()>=0) {
        const auto& l=requireLayer(project,a->currentData().toUuid());
        QString message=layerSummary(l)+"   ·   "+crsId(l.crs());
        if(l.raster) {
            message+="   ·   像元 "+QString::number(l.image.pixelWidth,'g',7);
            if(l.image.categorical) message+="   ·   分类图";
            if(terrainOp(id)) {
                const auto unit=l.image.units.value(bandA?bandA->currentData().toInt()-1:0);
                message+=unit.isEmpty()?"   ·   原图未注明高度单位":"   ·   高度单位 "+unit;
                if(id=="contours")message+="\n按定标后的数值提取等值线，使用原图单位。";
                else if(auto caution=heightCaution(l,bandA?bandA->currentData().toInt():1);!caution.isEmpty())
                    message+="\n"+caution+" 请核对真实高程波段。";
            } else if (l.image.scales.value(0,1)!=1 || l.image.offsets.value(0)!=0)
                message+=QString("\n源首波段乘数 %1，偏移 %2。分析使用原始值，请核对定标参数。")
                    .arg(l.image.scales[0],0,'g',10).arg(l.image.offsets[0],0,'g',9);
            if(id=="resample" && value && (!b||sender()!=b))value->setValue(l.image.pixelWidth*2);
        }
        info->setText(message);
        baseName=l.name+"_"+spec(id).name;
    } else baseName=spec(id).name;
    if(name && name->text()==lastTitle) {name->setText(baseName);lastTitle=baseName;}
    if(output && (!b||sender()!=b))updateOutput();
}

void ToolDialog::updateOutput() {
    if(!output)return;
    static const QMap<QString,QString> extensions{{"ENVI","dat"},{"HFA","img"},{"PNG","png"},
        {"JPEG","jpg"},{"JP2OpenJPEG","jp2"},{"AAIGrid","asc"}};
    QString fmt=format?format->currentData().toString():"GTiff";
    auto previous=extension;
    extension=extensions.value(fmt,"tif");
    if (format) {
        storage->setEnabled(fmt=="ENVI");
        pyramids->setEnabled(fmt=="GTiff");
        if(sender()==format||previous.isEmpty())byte->setChecked(fmt=="JPEG" || fmt=="PNG");
        if(expression->text()==lastBandOrder) {
            lastBandOrder.clear();
            if(fmt=="AAIGrid")lastBandOrder="1";
            if ((fmt=="PNG" || fmt=="JPEG") && a->currentIndex()>=0)
                lastBandOrder=requireLayer(project,a->currentData().toUuid()).image.bands>=3?"1,2,3":"1";
            expression->setText(lastBandOrder);
        }
    }
    if(output->text()==lastPath) {
        lastPath=suggestFile(baseName,extension,outputFolder());
        output->setText(lastPath);
    } else if(extension!=previous && !previous.isEmpty() && output->text().endsWith("."+previous,Qt::CaseInsensitive)) {
        output->setText(output->text().chopped(previous.size())+extension);
    }
    output->setCursorPosition(output->text().size());
}

void ToolDialog::previewStack() {
    guard(this,[&] {
        QVector<RasterInfo> inputs;
        for (int i=0;i<sources->count()&&inputs.size()<3;++i) if (sources->item(i)->checkState()==Qt::Checked)
            inputs.append(requireLayer(project,sources->item(i)->data(Qt::UserRole).toUuid()).image);
        if(inputs.size()!=3) problem("请至少勾选三个单波段文件。");
        QImage composed;
        runTask(this,"预览波段组合",[&] {
            const auto& base=inputs.first();
            QSize size=QSize(base.width,base.height).scaled(560,420,Qt::KeepAspectRatio);
            RasterStyle gray;gray.mode="gray";gray.stretch="percent";
            QVector<QImage> channels;
            for (const auto& src:inputs) {
                if(!sameGrid(base,src)) problem("三个波段的网格不同，请先对齐。");
                channels<<renderRaster(src,gray,base.crs,base.bounds,size);
            }
            composed=QImage(size,QImage::Format_ARGB32);
            for(int y=0;y<size.height();++y) for(int x=0;x<size.width();++x) {
                QRgb r=channels[0].pixel(x,y),g=channels[1].pixel(x,y),b=channels[2].pixel(x,y);
                composed.setPixel(x,y,qRgba(qRed(r),qRed(g),qRed(b),std::min({qAlpha(r),qAlpha(g),qAlpha(b)})));
            }
        });
        QDialog dialog(this);dialog.setWindowTitle("RGB 合成预览 · 不写入文件");
        auto* layout=column(&dialog,16);
        auto* pix=new QLabel;pix->setPixmap(QPixmap::fromImage(composed));layout->addWidget(pix);
        layout->addWidget(text("前 3 项依次对应红、绿、蓝显示通道。预览拉伸不会改变原始像元。","muted"));
        dialog.exec();
    });
}


void ToolDialog::apply() {
    try {
        Operation r;
        r.id=id;
        auto& j=r.raster;
        if (sources) {
            for (int i=0;i<sources->count();++i) {
                auto* item=sources->item(i);
                if(item->checkState()!=Qt::Checked) continue;
                QUuid key=item->data(Qt::UserRole).toUuid();
                if(r.first.isNull()) r.first=key;
                const auto& layer=requireLayer(project,key);
                if(id=="merge"){r.sources<<key;continue;}
                j.paths<<layer.image.path;j.inputCrs<<layer.crs();
            }
            if(id=="merge"){if(r.sources.size()<2)problem("请至少勾选两个矢量图层。");}
            else if(j.paths.size()<2) problem("请至少勾选两个栅格文件。");
        } else {
            r.first=a->currentData().toUuid();
            if(r.first.isNull()) problem("缺少输入图层。请先添加数据。");
            if(b) {
                r.second=b->currentData().toUuid();
                if(r.second.isNull()) problem("缺少参照图层。请先添加数据。");
                if(r.second==r.first && (pairOperation(id)||id=="align"||id=="quality"))
                    problem("请选择两个不同的图层。");
                if (bandPair(id)||id=="align"||id=="quality")j.otherPath=requireLayer(project,r.second).image.path;
            }
        }
        auto& src=requireLayer(project,r.first);
        r.selectionA=onlyA && onlyA->isChecked();r.selectionB=onlyB&&onlyB->isChecked();
        r.eightConnected=diagonal&&diagonal->isChecked();
        r.repair=repair && repair->isChecked();
        if(bandA)j.band=bandA->currentData().toInt();
        if(bandB)j.otherBand=bandB->currentData().toInt();
        if (value) r.parameter=value->value();
        if (field) {
            if(id=="dissolve") r.field=field->currentIndex()>0?field->currentText():QString();
            else r.parameter=field->currentData().toInt();
        }
        if(crs)r.field=j.targetCrs=targetReference(crs);
        if(pointSurface(id)){
            r.surface=surfaceOptions();
            r.second=surfaceRef->currentData().toUuid();
            if(r.surface.minimum>r.surface.maximum)problem("最少邻点数不能超过最多邻点数。");
        }
        if(heightChoice)j.heightUnit=heightChoice->currentData().toString();
        if(slopeChoice)j.percentSlope=slopeChoice->currentIndex()==1;
        if(azimuth){j.azimuth=azimuth->value();j.altitude=altitude->value();j.exaggeration=exaggeration->value();}
        if(resampling) j.resampling=resampling->currentData().toString();
        if(id=="resample") j.resolution=r.parameter;
        if(id=="rclip"){j.extent=clip.isValid()?clip:project.view;j.extentCrs=project.crs;}
        if(factor){j.scale=factor->value();j.offset=offset->value();}
        if(independent && independent->isChecked()) {j.independentB=true;j.scaleB=factorB->value();j.offsetB=offsetB->value();}
        if(id=="formula") {j.formula=expression->text();Formula validated(j.formula);}
        if(bandPair(id) && id!="formula" && r.first==r.second && j.band==j.otherBand)
            problem("A 与 B 是同一个波段。请为指数选择不同的波段或文件。");
        if(id=="reclass") {
            for(const auto& item:expression->text().split(QRegularExpression("[，,;；\\s]+"),Qt::SkipEmptyParts)) {
                bool ok=false;double x=item.toDouble(&ok);
                if(!ok) problem("分界值应为数字，请用逗号分隔。");
                j.breaks.append(x);
            }
        }
        if(qaPolicy) {
            j.qualityMode=qaPolicy->currentData().toString();j.calibrate=qaCalibrate->isChecked();j.alignQuality=qaAlign->isChecked();
            if(qaPolicy->currentIndex()>=2) {
                for(auto token:expression->text().split(QRegularExpression("[,，;；\\s]+"),Qt::SkipEmptyParts)){
                    bool ok=false;auto code=token.toInt(&ok);
                    if(!ok||code<0||code>65535)problem("请输入范围内的整数代码。");
                    j.qualityValues<<code;
                }
                if(j.qualityValues.isEmpty())problem("请输入需要保留或排除的质量代码。");
            }
        }
        if(standardize) {
            j.standardize=standardize->isChecked();
            j.bandOrder=parseBandList(expression->text(),src.image.bands);
            if(id=="pca")j.components=int(r.parameter);else j.classes=int(r.parameter);
        }
        if (id=="convert" || id=="reorder") {
            j.bandOrder=parseBandList(expression->text(),src.image.bands);
            if (id=="reorder"&&j.bandOrder.isEmpty()) problem("请输入要导出的波段顺序。");
        }
        if (format) {
            j.format=format->currentData().toString();j.interleave=storage->currentText();
            if(j.format=="AAIGrid") j.band=j.bandOrder.value(0,1);
            j.dataType=type->currentData().toString();
            j.assignNoData=!byte->isChecked()&&nullMode->currentIndex()>0;j.noData=noData->value();
            j.tagNoDataOnly=j.assignNoData&&nullMode->currentIndex()==2;
            if(j.tagNoDataOnly && !confirm(this,"仅修正无效标记","原 NoData 可能重新参与统计，新值对应的所有像元会被视为无效。仅在修正漏标或误标时使用。","仅修正标记"))return;
            j.scaleToByte=byte->isChecked();j.addOverviews=pyramids->isEnabled()&&pyramids->isChecked();
            if(!j.scaleToByte && !j.dataType.isEmpty() && j.dataType!=src.image.type &&
               !confirm(this,"核对输出精度","改变像元类型可能造成取整或数值截断。原像元类型为 "+src.image.type+"。","确认转换")) return;
        }
        if (name) {
            r.resultName=name->text().trimmed();
            if (r.resultName.isEmpty()) problem("请输入结果图层名称。");
        }
        if (output) {
            j.output=QDir::fromNativeSeparators(output->text().trimmed());
            if (j.output.isEmpty()) problem("请选择输出文件。");
            if(QFileInfo(j.output).suffix().isEmpty())j.output+="."+extension;
            if(!QFileInfo(j.output).isAbsolute())problem("请指定完整输出路径。");
            if(QFileInfo::exists(j.output))problem("目标已存在。请换一个名字，不会覆盖现有数据。");
            auto dir=QFileInfo(j.output).absolutePath();
            if(!QDir().mkpath(dir)) problem("无法创建输出文件夹。");
            QSettings().setValue("results",dir);
        }
        request=std::move(r);accept();
    } catch(const std::exception& err) {
        warn(this,QString::fromUtf8(err.what()),"请检查参数");
    }
}
} // namespace mygis
