#include "ui/tool_dialog.h"
#include "ui/widgets.h"
#include "ui/jobs.h"
#include "analysis/batch.h"
#include "core/project.h"
#include "core/context.h"
#include "core/output.h"
#include <QCheckBox>
#include <QFileDialog>
#include <QFile>
#include <QListWidget>
#include <QLineEdit>
#include <QFormLayout>
#include <QPlainTextEdit>
#include <QSettings>
#include <QScreen>

namespace mygis {
void batchConvert(QWidget* parent) {
    QDialog dialog(parent);dialog.setWindowTitle("批量格式转换 · MYGIS");
    dialog.resize(660,qMin(728,dialog.screen()->availableGeometry().height()-72));
    auto* body=column(&dialog,18,12);
    auto* top=row();top->addWidget(text("批量格式转换","title"));top->addStretch();
    auto* add=button("添加文件","plus");auto* remove=button("移除所选","minus");auto* clear=button("清空");
    top->addWidget(add);top->addWidget(remove);top->addWidget(clear);body->addLayout(top);
    body->addWidget(text("可以同时选择矢量和栅格。已存在同名文件时自动编号，原文件不变。","muted",true));
    auto* list=new QListWidget;list->setAlternatingRowColors(true);
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);list->setMinimumHeight(103);body->addWidget(list,1);
    auto* form=new QFormLayout;form->setVerticalSpacing(9);
    auto* vectors=new QComboBox;
    for(auto& name:QStringList{"gpkg","shp","geojson","csv","kml","fgb"})
        vectors->addItem(name=="gpkg"?"GeoPackage · 推荐":name.toUpper(),name);
    auto* rasters=new QComboBox;
    for(auto& name:QStringList{"GTiff","COG","ENVI","HFA","AAIGrid","PNG","JPEG","JP2OpenJPEG"})
        rasters->addItem((name=="GTiff"?QString("GeoTIFF"):name)+"  ·  ."+rasterExtension(name),name);
    form->addRow("矢量输出",vectors);form->addRow("栅格输出",rasters);
    auto* extra=row();
    auto* order=new QComboBox;order->addItems({"BSQ","BIL","BIP"});
    auto* ov=new QCheckBox("构建影像金字塔");
    extra->addWidget(order);extra->addWidget(ov);extra->addStretch();
    form->addRow("影像选项",extra);
    auto* path=new QLineEdit(outputFolder());auto* locate=button("浏览","folder");
    auto* dir=row();dir->addWidget(path,1);dir->addWidget(locate);form->addRow("输出文件夹",dir);body->addLayout(form);
    auto* warning=text({},"error",true);body->addWidget(warning);
    auto* report=new QPlainTextEdit;report->setReadOnly(true);report->hide();body->addWidget(report,1);
    auto* footer=row();auto* summary=text("还未添加文件","muted");footer->addWidget(summary,1);
    auto* save=button("保存记录");save->hide();
    auto* go=button("开始转换","play","primary");auto* close=button("关闭");
    footer->addWidget(save);footer->addWidget(close);footer->addWidget(go);body->addLayout(footer);
    auto update=[&] {
        auto fmt=rasters->currentData().toString();auto vec=vectors->currentData().toString();
        order->setVisible(fmt=="ENVI");ov->setVisible(fmt=="GTiff");
        form->setRowVisible(2,fmt=="ENVI"||fmt=="GTiff");
        QStringList messages;
        int nv=0,nr=0;
        for(int i=0;i<list->count();++i) {
            if(isVectorFile(list->item(i)->data(Qt::UserRole).toString()))++nv;
            else ++nr;
        }
        if(nr && (fmt=="JPEG"||fmt=="PNG"))messages<<"将各波段拉伸至 8 位，仅输出前 3 个波段或首波段。适合展示，请勿用于数值分析。";
        if(nr && fmt=="AAIGrid")messages<<"ASCII 网格仅保存第一波段。";
        if(nv && vec=="shp")messages<<"SHP 会缩短长字段名，可能改变数值精度和空值。";
        if(nv && (vec=="geojson"||vec=="kml"))messages<<"输出会转换到 WGS 84 经纬度。";
        if(nv && vec=="csv")messages<<"CSV 使用 WKT 几何，需要单独记录源坐标系。";
        warning->setText(messages.join("\n"));warning->setVisible(!messages.isEmpty());
        summary->setText(QString("%1 个矢量   ·   %2 个栅格").arg(nv).arg(nr));
        go->setEnabled(nv+nr>0);
    };
    QObject::connect(add,&QPushButton::clicked,&dialog,[&] {
        auto suffixes=vectorExtensions()+rasterExtensions();
        auto files=QFileDialog::getOpenFileNames(&dialog,"选择要转换的文件",QSettings().value("lastFolder").toString(),
                     "空间数据 (*."+suffixes.join(" *.")+");;所有文件 (*)");
        for(auto file:files) {
            if(file.endsWith(".hdr",Qt::CaseInsensitive)) {
                try {file=resolveRasterPath(file);}catch(const std::exception&){}
            }
            auto caption=QDir::toNativeSeparators(file);
            if(!list->findItems(caption,Qt::MatchFixedString).isEmpty())continue;
            auto* item=new QListWidgetItem(icon(isVectorFile(file)?"polygon":"image"),caption,list);
            item->setData(Qt::UserRole,file);item->setToolTip(caption);
        }
        update();
    });
    QObject::connect(remove,&QPushButton::clicked,&dialog,[&]{qDeleteAll(list->selectedItems());update();});
    QObject::connect(clear,&QPushButton::clicked,&dialog,[&]{list->clear();update();});
    QObject::connect(locate,&QPushButton::clicked,&dialog,[&] {
        auto choice=QFileDialog::getExistingDirectory(&dialog,"选择输出目录",path->text());
        if(!choice.isEmpty())path->setText(choice);
    });
    QObject::connect(rasters,&QComboBox::currentIndexChanged,&dialog,update);
    QObject::connect(vectors,&QComboBox::currentIndexChanged,&dialog,update);
    QObject::connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);
    QObject::connect(go,&QPushButton::clicked,&dialog,[&] {
        BatchOptions opt;
        for(int i=0;i<list->count();++i)opt.files<<list->item(i)->data(Qt::UserRole).toString();
        opt.rasterFormat=rasters->currentData().toString();opt.vectorExtension=vectors->currentData().toString();
        opt.interleave=order->currentText();opt.overviews=ov->isChecked();
        opt.folder=QDir::fromNativeSeparators(path->text().trimmed());
        BatchReport done;
        if(!tryTask(&dialog,"正在批量转换",[&]{done=convertBatch(opt);}))return;
        int ok=0;
        QStringList lines;
        for(const auto& item:done.items) {
            lines<<(item.success?QString("完成  "):QString("失败  "))+QFileInfo(item.source).fileName();
            if(item.success){++ok;lines<<"  →  "+QDir::toNativeSeparators(item.destination);}
            lines<<item.notes;
        }
        QString result=QString("%1 成功  ·  %2 失败  ·  %3 未处理").arg(ok).arg(done.items.size()-ok).arg(opt.files.size()-done.items.size());
        summary->setText(result);
        report->setPlainText(result+"\n"+lines.join("\n"));report->show();save->show();
        QSettings().setValue("results",opt.folder);
    });
    QObject::connect(save,&QPushButton::clicked,&dialog,[&] {
        guard(&dialog,[&] {
            auto filename=newFile(&dialog,"保存转换记录",suggestFile("批量转换记录","txt",path->text()),"文本 (*.txt)");
            if(filename.isEmpty())return;
            NewDataset output(filename);QFile file(output.path());auto bytes=report->toPlainText().toUtf8();
            if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.flush())problem("转换记录保存失败。");
            file.close();output.commit();
        });
    });
    update();dialog.exec();
}
}
