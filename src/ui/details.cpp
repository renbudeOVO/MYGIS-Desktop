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
    auto* list=new QTableWidget;
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);list->setAlternatingRowColors(true);
    list->setColumnCount(4);
    list->setHorizontalHeaderLabels(l.raster?QStringList{"波段","无数据值","乘数","偏移"}:QStringList{"字段名","类型","宽度","精度"});
    list->setRowCount(l.raster?l.image.bands:int(l.data.fields.size()));
    list->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    list->setSelectionBehavior(QAbstractItemView::SelectRows);
    for(int i=0;i<list->rowCount();++i) {
        QStringList values;
        if(l.raster) {
            auto nd=l.image.noData.value(i);
            values={l.image.bandNames.value(i),std::isfinite(nd)?decimal(nd):"未指定 / NaN",
                    decimal(l.image.scales.value(i,1)),decimal(l.image.offsets.value(i))};
        }else {
            auto& f=l.data.fields[i];
            values={f.name,fieldName(f.type),QString::number(f.width),QString::number(f.precision)};
        }
        for(int j=0;j<4;++j)list->setItem(i,j,new QTableWidgetItem(values[j]));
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
