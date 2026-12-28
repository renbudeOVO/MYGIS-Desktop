#include "ui/dialogs.h"
#include "ui/jobs.h"
#include "ui/widgets.h"
#include "ui/tool_dialog.h"
#include "analysis/raster.h"
#include "core/geo.h"
#include "core/context.h"
#include "core/output.h"
#include "core/project.h"
#include <ogr_feature.h>
#include <QDialog>
#include <QApplication>
#include <QClipboard>
#include <QPlainTextEdit>
#include <QHeaderView>
#include <QTableWidget>
#include <QScreen>
#include <QFormLayout>
#include <QScrollArea>
#include <QPainter>
#include <QMouseEvent>
#include <QToolTip>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>

namespace mygis {
namespace {
QString decimal(double x) {return QString::number(x,'g',14);}
QString count(quint64 n) {return QLocale(QLocale::Chinese).toString(n);}
QString span(double lo,double hi) {return decimal(lo)+"  至  "+decimal(hi);}
QLabel* copyable(const QString& s) {
    auto* l=text(s,"",true);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse|Qt::TextSelectableByKeyboard);
    return l;
}
QString fieldName(OGRFieldType t) {
    switch(t) {
    case OFTInteger:return "整数";
    case OFTInteger64:return "长整数";
    case OFTString:return "文本";
    case OFTReal:return "小数";
    case OFTDate:return "日期";
    case OFTDateTime:return "日期时间";
    case OFTBinary:return "二进制";
    default:return QString::fromUtf8(OGRFieldDefn::GetFieldTypeName(t));
    }
}
class Histogram final:public QWidget {
    RasterStats stats;
    int hover=-1;
    QRect area() const {return rect().adjusted(15,19,-16,-32);}
public:
    Histogram(){setMinimumHeight(147);setMouseTracking(true);}
    void set(RasterStats s){stats=std::move(s);hover=-1;update();}
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.fillRect(rect(),Qt::white);
        auto r=area();
        if(stats.histogram.isEmpty())return;
        auto max=*std::max_element(stats.histogram.begin(),stats.histogram.end());
        if(max==0)return;
        p.setPen(QPen(QColor("#d6e3e5"),1,Qt::DashLine));
        for(int i=0;i<=4;++i)p.drawLine(r.left(),r.bottom()-i*r.height()/4,r.right(),r.bottom()-i*r.height()/4);
        double step=r.width()/double(stats.histogram.size());
        for(int i=0;i<stats.histogram.size();++i) {
            auto v=stats.histogram[i];if(!v)continue;
            double h=std::max(1.,r.height()*double(v)/double(max));
            p.fillRect(QRectF(r.left()+step*i,r.bottom()-h,step+.28,h),
                       QColor(hover==i?"#df6d32":"#239889"));
        }
        p.setPen(QColor("#45646b"));
        auto labels=QRect(r.left(),r.bottom()+4,r.width(),22);
        p.drawText(labels,Qt::AlignLeft|Qt::AlignVCenter,decimal(stats.minimum));
        p.drawText(labels,Qt::AlignRight|Qt::AlignVCenter,decimal(stats.maximum));
        p.drawText(labels,Qt::AlignCenter,"原始像元值");
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if(stats.histogram.isEmpty())return;
        auto r=area();
        hover=qBound(0,int((e->position().x()-r.left())*stats.histogram.size()/r.width()),int(stats.histogram.size()-1));
        double step=(stats.maximum-stats.minimum)/stats.histogram.size();
        QToolTip::showText(e->globalPosition().toPoint(),
           span(stats.minimum+hover*step,stats.minimum+(hover+1)*step)+"\n"+count(stats.histogram[hover])+" 个像元",this);
        update();
    }
    void leaveEvent(QEvent*) override {hover=-1;update();}
};
QWidget* spectralReport(const QJsonObject& report) {
    const bool pca=report.value("method")=="pca";
    auto bands=report.value("bands").toArray();
    auto values=report.value(pca?"eigenvalues":"counts").toArray();
    const auto vectors=report.value(pca?"components":"centers").toArray();
    auto total=report.value(pca?"trace":"count").toDouble();
    if(bands.isEmpty()||bands.size()>16||values.isEmpty()||values.size()>24||
        vectors.size()!=values.size()||total<=0)return nullptr;
    auto* surface=panel();auto* body=column(surface,14,9);
    auto* top=row();
    top->addWidget(text(pca?"主成分分析":"K-means 光谱聚类","heading"));
    top->addStretch();
    top->addWidget(text(report.value("standardized").toBool()?"已标准化":"原始数值","notice"));
    body->addLayout(top);
    QString info=QString("原图 %1 × %2   ·   共同有效像元 %3").arg(report.value("width").toInt())
        .arg(report.value("height").toInt()).arg(count(report.value("count").toInteger()));
    body->addWidget(text(info,"muted",true));
    if(!pca) {
        QString line=QString("训练样本 %1   ·   迭代 %2 轮   ·   %3")
            .arg(count(report.value("samples").toInteger())).arg(report.value("iterations").toInt())
            .arg(report.value("converged").toBool()?"类别已稳定":"达到迭代上限，类别尚未稳定");
        body->addWidget(text(line,report.value("converged").toBool()?"muted":"error",true));
    }
    QStringList columns=pca?QStringList{"分量","解释比例","累计比例","特征值"}:QStringList{"类别","像元数","占比"};
    int first=int(columns.size());
    for(const auto& b:bands)columns<<QString("波段 %1").arg(b.toInt());
    auto* grid=new QTableWidget(int(values.size()),int(columns.size()));
    grid->setObjectName("spectralReport");grid->setHorizontalHeaderLabels(columns);
    grid->verticalHeader()->hide();grid->setShowGrid(false);grid->setAlternatingRowColors(true);
    grid->setEditTriggers(QAbstractItemView::NoEditTriggers);grid->setSelectionBehavior(QAbstractItemView::SelectRows);
    grid->horizontalHeader()->setDefaultSectionSize(99);
    grid->setColumnWidth(0,68);
    if(pca)grid->setColumnWidth(3,119);
    grid->horizontalHeader()->setStretchLastSection(true);
    double cum=0;
    for(int i=0;i<grid->rowCount();++i) {
        double fraction=values.at(i).toDouble()/total;
        cum+=fraction;
        QString percent=fraction>0&&fraction<.0001?"<0.01%":QString::number(fraction*100,'f',2)+"%";
        auto* label=new QTableWidgetItem(pca?QString("PC%1").arg(i+1):QString::number(i+1));
        if(pca&&i>=report.value("outputs").toInt())label->setForeground(QColor("#819298"));
        if(!pca) {
            auto color=QColor(report.value("colors").toArray().at(i).toString());
            if(color.isValid())label->setData(Qt::DecorationRole,color);
        }
        grid->setItem(i,0,label);
        auto add=[&](int col,const QString& s){auto* item=new QTableWidgetItem(s);
            item->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);grid->setItem(i,col,item);return item;};
        if(pca) {
            add(1,percent);add(2,cum>.99995&&cum<1.-1e-12?">99.99%":QString::number(cum*100,'f',2)+"%");
            add(3,QString::number(values[i].toDouble(),'g',6))->setToolTip(decimal(values[i].toDouble()));
        }else {add(1,count(values.at(i).toInteger()));add(2,percent);}
        for(int k=0;k<bands.size();++k){
            auto v=vectors.at(i).toArray().at(k);
            if(v.isDouble())add(k+first,QString::number(v.toDouble(),'g',6))->setToolTip(decimal(v.toDouble()));
        }
    }
    body->addWidget(grid,1);
    QString note=pca?QString("已输出前 %1 个分量。向右滚动可查看每个输入波段的系数。").arg(report.value("outputs").toInt()):
        QString("波段列显示训练中心，已还原为原始像元单位。颜色不代表地物名称。");
    body->addWidget(text(note+"表中统计对应生成结果时的影像，后续裁剪或重采样不会重算。","muted",true));
    auto* copy=button("复制完整报告 JSON","copy");
    QObject::connect(copy,&QPushButton::clicked,surface,[copy,report]{
        QApplication::clipboard()->setText(QString::fromUtf8(QJsonDocument(report).toJson()));
        copy->setText("已复制");
    });
    body->addWidget(copy,0,Qt::AlignLeft);
    return surface;
}

}

void layerInfo(QWidget* parent,const Layer& l) {
    QDialog dialog(parent);dialog.setWindowTitle("图层详情 · MYGIS");
    dialog.resize(634,qMin(645,dialog.screen()->availableGeometry().height()-75));
    auto* body=column(&dialog,18,12);
    body->addWidget(text(dialog.fontMetrics().elidedText(l.name,Qt::ElideMiddle,560),"title"));
    body->addWidget(text(layerSummary(l),"muted"));
    auto* tabs=new QTabWidget;body->addWidget(tabs,1);
    auto* surface=panel();auto* box=column(surface,16,10);
    auto* form=new QFormLayout;form->setVerticalSpacing(12);form->setHorizontalSpacing(19);
    auto add=[&](QString caption,QString value) {form->addRow(text(caption,"muted"),copyable(value));};
    box->addLayout(form);
    add("保存方式",l.embedded?"工程内副本，保存工程时写入修改":"外部引用，移动数据后需要重新定位");
    if(!l.source.isEmpty())add(l.embedded?"原始来源":"文件",QDir::toNativeSeparators(l.source));
    if(!l.sublayer.isEmpty())add("子图层",l.raster?l.image.path:l.sublayer);
    if(l.raster)add("格式",l.image.driver);
    if(!l.encoding.isEmpty())add("文字编码",l.encoding);
    add("源坐标系",l.crs().isEmpty()?"未定义":crsName(l.crs())+"  ·  "+crsId(l.crs()));
    auto area=layerExtent(l,l.crs());
    if(area.isValid()) {
        add("X 范围",span(area.left(),area.right()));
        add("Y 范围",span(area.top(),area.bottom()));
    }
    if(l.raster) {
        add("像元大小",decimal(l.image.pixelWidth)+" × "+decimal(l.image.pixelHeight));
        add("地理定位",l.image.locationArray?"由定位数组按最近邻校正至 WGS 84，统计和导出使用校正后网格":l.image.georeferenced?"已定位":"缺少变换信息，按图像像素显示");
        add("数据类型",l.image.type);
        const auto& r=l.image.analysis;
        const auto method=r.value("method").toString();
        if(method=="density"||method=="idw"){
            const bool density=method=="density";
            add(density?"核密度":"反距离插值",r["field"].toString()+
                QString("   ·   搜索半径 %1 米").arg(r["radius"].toDouble()));
            add("有效样本",QString("%1 个点   ·   %2 个位置   ·   跳过 %3 条空记录")
                .arg(count(r["points"].toInteger()),count(r["sites"].toInteger()),count(r["skipped"].toInteger())));
            if(density) {
                add("统计口径",r["weight"].toBool()?"权重 / 平方公里":"点数 / 平方公里");
                add("点权重总和",decimal(r["sum"].toDouble()));
                add("结果面积积分",decimal(r["integral"].toDouble())+"  （受网格范围与分辨率影响）");
            }else{
                add("邻近位置",QString("%1 到 %2 个   ·   距离幂指数 %3").arg(r["minimum"].toInt())
                    .arg(r["maximum"].toInt()).arg(r["power"].toDouble()));
                add("有效像元",count(r["count"].toInteger()));
            }
        }
        if(r.value("terrain").toBool()) {
            add("地形分析",r.value("label").toString()+(r.value("regridded").toBool()?"  ·  双线性转到局部网格":"  ·  原图网格"));
            add("高程换算",QString("（原始值 × %1 + %2）× %3 米").arg(decimal(r["scale"].toDouble()),
                decimal(r["offset"].toDouble()),decimal(r["heightFactor"].toDouble())));
            if(method=="hillshade")add("光照设置",QString("方位 %1°   ·   高度 %2°   ·   垂直夸张 %3 倍")
                .arg(r["azimuth"].toDouble()).arg(r["altitude"].toDouble()).arg(r["exaggeration"].toDouble()));
        }
        if(method=="quality") {
            auto mode=r.value("mode").toString();
            QString rule=mode=="scl"?"Sentinel-2 SCL，保留 4 / 5 / 6":mode=="landsat89"?"Landsat 8/9 QA_PIXEL，排除低六位标志":
                (mode=="keep"?QString("保留代码 "):QString("排除代码 "))+QString::fromUtf8(QJsonDocument(r.value("codes").toArray()).toJson(QJsonDocument::Compact));
            add("原始质量筛选",rule);
            add("处理选项",QString(r.value("aligned").toBool()?"最近邻对齐":"相同网格")+
                (r.value("calibrated").toBool()?"   ·   已应用原图定标参数":"   ·   原始数值"));
            add("通过质量筛选",QString("%1 / %2  像元").arg(count(r.value("kept").toInteger()),count(r.value("total").toInteger())));
            add("共同有效像元",count(r.value("count").toInteger()));
        }
        if(method=="ndvi"||method=="ndwi"||method=="ndbi") {
            add("原始指数",QString("%1    A 波段 %2   /   B 波段 %3").arg(method.toUpper())
                .arg(r.value("bandA").toInt()).arg(r.value("bandB").toInt()));
            for(QString key:{"A","B"})add(key+" 定标",QString("原始像元 × %1   +   %2")
                .arg(decimal(r.value("scale"+key).toDouble()),decimal(r.value("offset"+key).toDouble())));
            add("有效结果",count(r.value("count").toInteger()));
            add("分母趋近零",count(r.value("zeroSum").toInteger()));
            add("含负值输入的结果",count(r.value("negativeInput").toInteger()));
        }
        for(const auto& warning:l.image.warnings)box->addWidget(text(warning,"error",true));
    } else {
        add("几何类型",QString::fromUtf8(OGRGeometryTypeToName(l.data.geometryType)));
        add("属性字段",QString::number(l.data.fields.size()));
        int missing=0;
        for(const auto& f:l.data.features)if(!present(f.geom))++missing;
        if(missing)add("无几何记录",QString::number(missing)+" 条，仅在属性表中显示");
        for(const auto& s:l.data.warnings)box->addWidget(text(s,"error",true));
    }
    box->addStretch();
    auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setWidget(surface);
    tabs->addTab(scroll,"概况");
    auto method=l.image.analysis.value("method").toString();
    if(l.raster&&(method=="pca"||method=="kmeans"))
        if(auto* report=spectralReport(l.image.analysis)) {
            tabs->addTab(report,"分析报告");tabs->setCurrentWidget(report);
            dialog.resize(std::min(850,dialog.screen()->availableGeometry().width()-80),dialog.height());
        }
    auto* list=new QTableWidget;
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);list->setAlternatingRowColors(true);
    list->setColumnCount(l.raster?5:4);
    list->setHorizontalHeaderLabels(l.raster?QStringList{"波段","无数据值","乘数","偏移","单位"}:QStringList{"字段名","类型","宽度","精度"});
    list->setRowCount(l.raster?l.image.bands:int(l.data.fields.size()));
    list->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    list->setSelectionBehavior(QAbstractItemView::SelectRows);
    for(int i=0;i<list->rowCount();++i) {
        QStringList values;
        if(l.raster) {
            auto nd=l.image.noData.value(i);
            values={l.image.bandNames.value(i),std::isfinite(nd)?decimal(nd):"未指定 / NaN",
                    decimal(l.image.scales.value(i,1)),decimal(l.image.offsets.value(i)),l.image.units.value(i)};
        }else {
            auto& f=l.data.fields[i];
            values={f.name,fieldName(f.type),QString::number(f.width),QString::number(f.precision)};
        }
        for(int j=0;j<list->columnCount();++j)list->setItem(i,j,new QTableWidgetItem(values[j]));
    }
    tabs->addTab(list,l.raster?"波段信息":"字段结构");
    if(!l.crs().isEmpty()) {
        auto* wkt=new QPlainTextEdit;wkt->setReadOnly(true);wkt->setPlainText(l.crs());
        tabs->addTab(wkt,"坐标系 WKT");
    }
    auto* footer=row();body->addLayout(footer);
    if(!l.source.isEmpty()) {
        auto* copy=button("复制路径");
        QObject::connect(copy,&QPushButton::clicked,&dialog,[&,copy] {
            QApplication::clipboard()->setText(QDir::toNativeSeparators(l.source));copy->setText("已复制");
        });
        footer->addWidget(copy);
    }
    if(l.raster) {
        auto* stats=button("像元统计","stats");footer->addWidget(stats);
        QObject::connect(stats,&QPushButton::clicked,&dialog,[&]{statistics(&dialog,l);});
    }
    footer->addStretch();
    auto* close=button("完成",{},"primary");footer->addWidget(close);
    QObject::connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);
    dialog.exec();
}
void statistics(QWidget* host,const Layer& l) {
    if(!l.raster)return;
    QDialog dialog(host);dialog.setWindowTitle("像元统计与直方图 · MYGIS");
    dialog.resize(622,qMin(598,dialog.screen()->availableGeometry().height()-85));
    auto* root=column(&dialog,17,12);
    auto* top=row();root->addLayout(top);top->addWidget(text("像元统计","title"));
    auto* band=new QComboBox;
    band->setObjectName("statsBand");band->setMaximumWidth(300);band->addItems(l.image.bandNames);
    band->setCurrentIndex(qMax(0,l.rasterStyle.red-1));
    top->addStretch();top->addWidget(band);
    root->addWidget(text(dialog.fontMetrics().elidedText(l.name,Qt::ElideMiddle,410)+"  ·  "+l.image.type,"muted"));
    auto* surface=panel("surface");auto* grid=new QGridLayout(surface);
    grid->setContentsMargins(15,12,15,13);grid->setSpacing(9);
    QStringList names{"有效像元","无效像元","最小值","最大值","平均值","总体标准差"};
    QVector<QLabel*> cells;
    for(int i=0;i<6;++i) {
        grid->addWidget(text(names[i],"muted"),(i/3)*2,i%3);grid->setColumnStretch(i%3,1);
        auto* cell=copyable("—");cell->setObjectName("label");grid->addWidget(cell,(i/3)*2+1,i%3);
        cells<<cell;
    }
    root->addWidget(surface);
    auto* chart=new Histogram;root->addWidget(chart,1);
    root->addWidget(text("统计整幅影像的原始值，排除掩膜、无数据值和非有限值。将指针移到柱上可查看该区间像元数。","muted",true));
    auto* line=row();root->addLayout(line);
    auto* save=button("导出 CSV","export");auto* picture=button("保存直方图","image");
    auto* close=button("完成",{},"primary");
    line->addWidget(save);line->addWidget(picture);line->addStretch();line->addWidget(close);
    RasterStats stats;
    int previous=-1;
    auto calculate=[&] {
        int index=band->currentIndex();
        RasterStats next;
        if(!tryTask(&dialog,"读取整幅影像",[&]{next=rasterStats(l.image,index+1);})) {
            QSignalBlocker silent(band);band->setCurrentIndex(previous);return false;
        }
        previous=index;stats=next;chart->set(stats);
        quint64 total=quint64(l.image.width)*l.image.height;
        QStringList values{count(stats.count),count(total-stats.count),decimal(stats.minimum),
            decimal(stats.maximum),decimal(stats.mean),decimal(stats.stddev)};
        for(int i=0;i<6;++i)cells[i]->setText(values[i]);
        return true;
    };
    QObject::connect(band,&QComboBox::currentIndexChanged,&dialog,calculate);
    QObject::connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);
    auto output=[&](bool image) {
        guard(&dialog,[&] {
            auto dir=outputFolder();QDir().mkpath(dir);
            auto filename=newFile(&dialog,"保存直方图",suggestFile(l.name+"_波段"+QString::number(previous+1)+"_统计",image?"png":"csv",dir),
                                  image?"PNG (*.png)":"CSV (*.csv)");
            if(filename.isEmpty())return;
            NewDataset target(filename);
            if(image) {
                if(!chart->grab().save(target.path(),"PNG"))problem("保存图像失败。");
            }else {
                QString report="波段,有效像元,无效像元,最小值,最大值,平均值,总体标准差\n"+QString::number(previous+1);
                for(auto* cell:cells)report+=","+QString(cell->text()).remove(',');
                report+="\n\n区间下限,区间上限,像元数\n";
                double step=(stats.maximum-stats.minimum)/stats.histogram.size();
                for(int i=0;i<stats.histogram.size();++i)report+=decimal(stats.minimum+i*step)+","+
                    decimal(stats.minimum+(i+1)*step)+","+QString::number(stats.histogram[i])+"\n";
                auto bytes=QByteArray::fromHex("efbbbf")+report.toUtf8();
                QFile file(target.path());
                if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.flush())problem("保存统计表失败。");
                file.close();
            }
            target.commit();
        });
    };
    QObject::connect(save,&QPushButton::clicked,&dialog,[&]{output(false);});
    QObject::connect(picture,&QPushButton::clicked,&dialog,[&]{output(true);});
    if(calculate())dialog.exec();
}
}
