#include "ui/dialogs.h"
#include "ui/widgets.h"
#include "ui/jobs.h"
#include "ui/tool_dialog.h"
#include "map/layout.h"
#include "core/context.h"
#include "core/geo.h"
#include <QDialog>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QScreen>
#include <QFormLayout>
#include <QScrollArea>
#include <QDir>
#include <QSettings>
#include <QFutureWatcher>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>

namespace mygis {
namespace {
class Preview:public QLabel {
    QImage image;
    void scale() {
        if(!image.isNull() && !size().isEmpty()) {
            auto pm=QPixmap::fromImage(image.scaled((size()-QSize(8,8))*devicePixelRatioF(),Qt::KeepAspectRatio,Qt::SmoothTransformation));
            pm.setDevicePixelRatio(devicePixelRatioF());setPixmap(pm);
        }
    }
public:
    Preview() {setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);setAlignment(Qt::AlignCenter);setMinimumSize(328,244);}
    void set(QImage img) {image=std::move(img);scale();}
    void resizeEvent(QResizeEvent* e) override {QLabel::resizeEvent(e);scale();}
};
struct Sample { QImage image;QString error; };
}
void exportLayout(QWidget* host,const Project& project,const QString& name) {
    QDialog dialog(host);dialog.setWindowTitle("地图排版与输出 · MYGIS");
    auto available=dialog.screen()->availableGeometry().size();
    dialog.resize(qMin(1140,available.width()-82),qMin(755,available.height()-78));
    auto* layout=column(&dialog,0,0);auto* split=row(nullptr,0,0);
    layout->addLayout(split,1);
    auto* panelLeft=panel();auto* options=column(panelLeft,18,12);
    options->addWidget(text("地图排版","title"));
    auto* format=new QComboBox;format->setObjectName("layoutFormat");
    format->addItem("印刷与报告 · PDF","pdf");format->addItem("排版图片 · PNG","png");
    format->addItem("纯地图 · GeoTIFF","tif");format->addItem("纯地图 · PNG + 坐标文件","pgw");
    options->addWidget(format);
    auto* settings=new QFormLayout;settings->setVerticalSpacing(9);
    auto* orientation=new QComboBox;orientation->addItems({"A4 横向","A4 纵向"});
    auto* dpi=new QComboBox;
    for(int v:{96,150,240,300,450,600})dpi->addItem(QString::number(v)+" dpi",v);
    choose(dpi,300);
    settings->addRow("纸张方向",orientation);settings->addRow("分辨率",dpi);
    options->addLayout(settings);options->addWidget(divider());
    auto* group=panel();auto* mapOptions=column(group,0,10);
    auto* heading=new QLineEdit(name);heading->setPlaceholderText("输入地图标题");heading->setMaxLength(120);
    auto* byline=new QLineEdit;byline->setPlaceholderText("可选，填写来源、日期或制图人");
    auto* annotation=new QLineEdit;annotation->setMaxLength(72);
    annotation->setPlaceholderText("可选，图例下方说明，最多 72 字");
    auto* style=new QComboBox;style->addItems({"松绿","靛蓝","朱砂"});
    mapOptions->addWidget(text("标题与署名","label"));mapOptions->addWidget(heading);mapOptions->addWidget(byline);
    mapOptions->addWidget(annotation);
    mapOptions->addWidget(style);mapOptions->addWidget(divider());
    mapOptions->addWidget(text("地图要素","label"));
    auto* legend=new QCheckBox("图例");auto* scale=new QCheckBox("比例尺");
    auto* north=new QCheckBox("指北针");auto* ticks=new QCheckBox("坐标刻度");
    legend->setChecked(true);scale->setChecked(true);north->setChecked(!project.crs.isEmpty());
    auto* controls=new QGridLayout;
    controls->addWidget(legend,0,0);controls->addWidget(scale,0,1);
    controls->addWidget(north,1,0);controls->addWidget(ticks,1,1);
    mapOptions->addLayout(controls);options->addWidget(group);
    auto* labels=new QCheckBox("显示图层标注");labels->setChecked(true);
    auto* selection=new QCheckBox("保留选中高亮");options->addWidget(labels);options->addWidget(selection);
    auto* whole=new QCheckBox("使用可见图层的完整范围");options->addWidget(whole);
    auto* note=text({},"muted",true);options->addWidget(note);options->addStretch();
    auto* scroll=new QScrollArea;scroll->setFixedWidth(307);
    scroll->setWidgetResizable(true);scroll->setWidget(panelLeft);scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    split->addWidget(scroll);
    auto* area=panel("inspector");auto* box=column(area,15,10);
    auto* preview=new Preview;box->addWidget(preview,1);
    auto* status=text("正在生成预览…","muted",true);box->addWidget(status);
    split->addWidget(area,1);
    layout->addWidget(divider());
    auto* footer=panel();auto* line=row(footer,13,9);
    auto* size=text({},"muted");line->addWidget(size,1);auto* done=button("关闭");auto* save=button("导出地图","export","primary");
    line->addWidget(done);line->addWidget(save);layout->addWidget(footer);
    auto read=[&] {
        Layout opt;
        opt.annotation=annotation->text().trimmed();
        opt.title=heading->text().trimmed();opt.byline=byline->text().trimmed();
        opt.plain=format->currentIndex()>=2;opt.portrait=orientation->currentIndex()==1;
        opt.theme=style->currentIndex();opt.legend=legend->isChecked();opt.north=north->isChecked();
        opt.scale=scale->isChecked();opt.coordinates=ticks->isChecked();opt.labels=labels->isChecked();
        opt.selected=selection->isChecked();opt.dpi=dpi->currentData().toInt();return opt;
    };
    QFutureWatcher<Sample> watcher;QTimer timer;timer.setSingleShot(true);
    TaskPtr cancel;
    int revision=0,started=0;
    auto schedule=[&] {
        bool plain=format->currentIndex()>=2;
        settings->setRowVisible(0,!plain);annotation->setEnabled(legend->isChecked());group->setVisible(!plain);
        note->setText(plain?"以当前样式渲染为带坐标的 RGB 地图。要保存原始像元和所有波段，请用「栅格格式转换」。":
                       "地图居中适配图框，边缘可能多出一些范围。比例尺以图心估算，指北针指示图心真北。");
        size->setText(QString("输出长边约 %1 像素").arg(qRound(dpi->currentData().toDouble()*297./25.4)));
        status->setText("正在更新预览…");
        ++revision;
        if(cancel)cancel->stop=true;
        timer.start(165);
    };
    QObject::connect(&timer,&QTimer::timeout,&dialog,[&] {
        if(watcher.isRunning())return;
        cancel=std::make_shared<Task>();started=revision;
        watcher.setFuture(QtConcurrent::run([job=cancel,scene=project,full=whole->isChecked(),opt=read()]() mutable {
            TaskScope scope(job.get());Sample sample;
            try {
                if(full)scene.view=allBounds(scene);
                sample.image=layoutPreview(scene,opt,1220);
            }catch(const std::exception& e){sample.error=QString::fromUtf8(e.what());}
            return sample;
        }));
    });
    QObject::connect(&watcher,&QFutureWatcher<Sample>::finished,&dialog,[&] {
        if(revision!=started){if(!timer.isActive())timer.start(0);return;}
        auto result=watcher.result();
        if(!result.error.isEmpty()){status->setText(result.error);return;}
        preview->set(result.image);
        status->setText("预览   ·   "+(project.crs.isEmpty()?"坐标系未定义":crsId(project.crs)));
    });
    for(auto* cb:dialog.findChildren<QCheckBox*>())QObject::connect(cb,&QCheckBox::toggled,&dialog,schedule);
    for(auto* cb:dialog.findChildren<QComboBox*>())QObject::connect(cb,&QComboBox::currentIndexChanged,&dialog,schedule);
    for(auto* input:{heading,byline,annotation})QObject::connect(input,&QLineEdit::textChanged,&dialog,schedule);
    QObject::connect(done,&QPushButton::clicked,&dialog,&QDialog::accept);
    QObject::connect(save,&QPushButton::clicked,&dialog,[&] {
        auto opt=read();
        auto ext=format->currentData().toString();if(ext=="pgw")ext="png";
        auto dir=outputFolder();QDir().mkpath(dir);
        auto path=newFile(&dialog,"导出地图",suggestFile(opt.title.isEmpty()?name:opt.title,ext,dir),ext.toUpper()+" (*."+ext+")");
        if(path.isEmpty())return;
        Project scene=project;bool full=whole->isChecked();
        if(tryTask(&dialog,"导出地图",[&] {
            if(full)scene.view=allBounds(scene);
            writeLayout(scene,opt,path);
        })) {
            QSettings().setValue("results",QFileInfo(path).absolutePath());
            status->setText("已保存到  "+QDir::toNativeSeparators(path));
        }
    });
    schedule();dialog.exec();timer.stop();
    if(cancel)cancel->stop=true;
    watcher.waitForFinished();
}
}
