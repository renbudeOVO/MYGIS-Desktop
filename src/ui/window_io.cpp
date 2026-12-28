#include "ui/window.h"
#include "ui/widgets.h"
#include "ui/jobs.h"
#include "ui/tool_dialog.h"
#include "ui/dialogs.h"
#include "core/context.h"
#include "core/project.h"
#include "core/sources.h"
#include "core/table.h"
#include "core/portable.h"
#include <QCheckBox>
#include <QDesktopServices>
#include <QLineEdit>
#include <QRegularExpression>
#include "core/geo.h"
#include "core/demo.h"
#include "core/vector_io.h"
#include <QApplication>
#include <QCloseEvent>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QDropEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QInputDialog>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

namespace mygis {
namespace {
QString filters(QStringList extensions) {
    for(auto& ext:extensions)ext.prepend("*.");
    return extensions.join(' ');
}
QString lastFolder() {
    return QSettings().value("lastFolder",QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).toString();
}
QString dataFolder() {return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);}
QStringList dropped(const QMimeData* data) {
    QStringList paths;
    for(const auto& url:data->urls()) if(url.isLocalFile()) {
        QFileInfo info(url.toLocalFile());
        if(info.isFile() || (info.isDir()&&info.suffix().toLower()=="gdb"))paths.append(info.absoluteFilePath());
    }
    paths.removeDuplicates();return paths;
}
QString requestCrs(QWidget* parent,const Project& p,const QString& title,const QString& note,const QString& pref,bool skip=false) {
    QDialog dialog(parent);dialog.setWindowTitle(title);dialog.setMinimumWidth(440);
    auto* body=column(&dialog,20,14);
    body->addWidget(text(title,"heading"));
    auto* explanation=text(note,"muted",true);explanation->setMinimumWidth(380);body->addWidget(explanation);
    auto* combo=spatialReferences(p,pref);body->addWidget(withReferenceSearch(combo));
    body->addWidget(text("可直接输入 EPSG 编号，例如 4490。","muted"));
    auto* choices=row();
    auto* cancel=button("取消");choices->addWidget(cancel);choices->addStretch();
    QString picked;
    if(skip) {
        auto* later=button("先按原坐标查看");
        choices->addWidget(later);
        QObject::connect(later,&QPushButton::clicked,&dialog,[&]{picked.clear();dialog.accept();});
    }
    auto* ok=button("确定",{},"primary");choices->addWidget(ok);body->addLayout(choices);
    QObject::connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    QObject::connect(ok,&QPushButton::clicked,&dialog,[&] {
        if(guard(&dialog,[&]{picked=asWkt(parseCrs(targetReference(combo),true));}))dialog.accept();
    });
    if(dialog.exec()!=QDialog::Accepted)throw Cancelled();
    return picked;
}
QStringList chooseSublayers(QWidget* parent,const QString& path,bool raster) {
    QStringList names;
    QString ext=QFileInfo(path).suffix().toLower();
    if(raster && QStringList{"hdf","h4","he5","nc","h5","hdf5","grib","grb","tif","tiff"}.contains(ext)) {
        runTask(parent,"检查影像子数据集",[&]{names=subdatasets(path);});
    } else if(!raster && QStringList{"gpkg","gdb","kml","kmz","gpx","sqlite","dxf","gml"}.contains(ext)) {
        runTask(parent,"检查子图层",[&]{names=vectorLayers(path);});
    }
    if(names.isEmpty())return {QString{}};
    if(names.size()==1)return {raster?QString("0"):names.first()};
    QDialog dialog(parent);dialog.setWindowTitle("选择子图层");dialog.resize(530,410);
    auto* body=column(&dialog,16);
    body->addWidget(text("选择要添加的子图层","heading"));
    body->addWidget(text(QFileInfo(path).fileName(),"muted"));
    auto* list=new QListWidget;body->addWidget(list,1);
    int preferred=0;
    auto isLocation=[&](const QString& n){
        auto key=n.section(':',-1).toLower();
        return raster && QStringList{"lat","lon","latitude","longitude"}.contains(key);
    };
    if(raster)for(int i=0;i<names.size();++i)if(!isLocation(names[i])){preferred=i;break;}
    for(int i=0;i<names.size();++i) {
        auto name=names[i];
        if(raster && name.contains("\":"))name=name.section("\":",-1);
        if(isLocation(names[i]))name+="  ·  经纬度坐标变量";
        auto* item=new QListWidgetItem(name,list);
        item->setToolTip(names[i]);item->setCheckState(i==preferred?Qt::Checked:Qt::Unchecked);
    }
    auto* line=row();
    auto* all=button("全选");auto* none=button("全不选");
    auto* add=button("添加图层","plus","primary");auto* cancel=button("取消");
    line->addWidget(all);line->addWidget(none);line->addStretch();line->addWidget(cancel);line->addWidget(add);
    body->addLayout(line);
    auto check=[&](Qt::CheckState state){for(int i=0;i<names.size();++i)list->item(i)->setCheckState(state);};
    QObject::connect(all,&QPushButton::clicked,&dialog,[&]{check(Qt::Checked);});
    QObject::connect(none,&QPushButton::clicked,&dialog,[&]{check(Qt::Unchecked);});
    QObject::connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    QObject::connect(add,&QPushButton::clicked,&dialog,&QDialog::accept);
    if(dialog.exec()!=QDialog::Accepted)throw Cancelled();
    QStringList result;
    for(int i=0;i<names.size();++i)
        if(list->item(i)->checkState()==Qt::Checked)result<<(raster?QString::number(i):names[i]);
    return result;
}
}
void MainWindow::start(const QStringList& files,bool checkDraft) {
    if(checkDraft && files.isEmpty())recoverIfNeeded();
    if(!recoveredFrom.isEmpty())return;
    if(files.isEmpty())newProject(true);
    else if(files.first().endsWith(".mygis",Qt::CaseInsensitive))load(files.first());
    else addData(files);
}
void MainWindow::newProject(bool sample) {
    if(!approveReplace())return;
    Project next;
    auto dir=dataFolder()+"/练习数据/青屿湾-3";
    if(sample&&!tryTask(this,"准备练习地图",[&]{next=sampleProject(dir);}))return;
    clearDraft();undo.clear();filename.clear();savedRevision.clear();project=std::move(next);
    demo=sample;viewChanged=false;
    setMode(Mode::Explore);refresh(true);resetTrail();
    if(sample)hint("练习地图   ·   点击站点查看属性。首次添加自己的数据会自动新建工程。");
}
bool MainWindow::approveReplace() {
    if(undo.isClean())return true;
    QMessageBox prompt(this);
    prompt.setIcon(QMessageBox::Question);
    prompt.setWindowTitle("保存工程");
    prompt.setText("当前工程有未保存的更改。要先保存吗？");
    auto* yes=prompt.addButton("保存",QMessageBox::AcceptRole);
    auto* no=prompt.addButton("放弃更改",QMessageBox::DestructiveRole);
    auto* cancel=prompt.addButton("取消",QMessageBox::RejectRole);
    prompt.setDefaultButton(yes);prompt.setEscapeButton(cancel);prompt.exec();
    if(prompt.clickedButton()==yes)return save();
    return prompt.clickedButton()==no;
}
void MainWindow::closeEvent(QCloseEvent* event) {
    if(writingDraft || !approveReplace()){event->ignore();return;}
    clearDraft();event->accept();
}
void MainWindow::recordRecent(const QString& path) {
    QSettings settings;
    auto paths=settings.value("recent").toStringList();paths.removeAll(path);paths.prepend(path);
    settings.setValue("recent",paths.mid(0,9));
    settings.setValue("lastFolder",QFileInfo(path).absolutePath());
}
void MainWindow::updateRecent() {
    recent->clear();
    auto list=QSettings().value("recent").toStringList();
    if(list.isEmpty()){recent->addAction("暂无记录")->setEnabled(false);return;}
    for(const auto& path:list) {
        auto* item=recent->addAction(QFileInfo(path).fileName()+"    "+fontMetrics().elidedText(QFileInfo(path).absolutePath(),Qt::ElideMiddle,230));
        item->setToolTip(path);
        connect(item,&QAction::triggered,this,[this,path]{load(path);});
    }
    recent->addSeparator();
    connect(recent->addAction("清空记录"),&QAction::triggered,this,[]{QSettings().remove("recent");});
}
void MainWindow::chooseProject() {
    auto path=QFileDialog::getOpenFileName(this,"打开工程",lastFolder(),"MYGIS 工程 (*.mygis *.txt);;MYGIS 1.0 工程 (*.txt)");
    if(!path.isEmpty())load(path);
}
bool MainWindow::load(const QString& path,bool recovery) {
    if(!approveReplace())return false;
    Project next;
    PathMap replacements;
    QByteArray revision;
    while(true) {
        try {
            runTask(this,"打开工程",[&]{next=readProject(path,replacements,&revision);});
            break;
        }catch(const MissingSource& bad) {
            if(!confirm(this,"定位数据文件","工程引用的文件已移动或丢失。\n\n"+QDir::toNativeSeparators(bad.path)+"\n\n请选择原始文件的新位置。","定位文件"))return false;
            auto replacement=QFileDialog::getOpenFileName(this,"重新定位 "+QFileInfo(bad.path).fileName(),QFileInfo(path).absolutePath(),"所有文件 (*)");
            if(replacement.isEmpty())return false;
            replacements[bad.path]=replacement;
        }catch(const Cancelled&){return false;}
        catch(const std::exception& ex){warn(this,QString::fromUtf8(ex.what()),"无法打开工程");return false;}
    }
    if(!next.sourceWarnings.isEmpty()) {
        auto list=next.sourceWarnings.mid(0,8).join("\n");
        if(next.sourceWarnings.size()>8)list+=QString("\n还有 %1 个图层。").arg(next.sourceWarnings.size()-8);
        if(!confirm(this,"外部数据有变化",list+"\n\n确认后会读取当前文件。请核对标注、符号和影像波段，已有分析结果不会自动更新。","按当前数据打开"))return false;
    }
    clearDraft();undo.clear();project=std::move(next);demo=false;
    const bool legacy=path.endsWith(".txt",Qt::CaseInsensitive);
    filename=recovery||legacy?QString{}:QFileInfo(path).absoluteFilePath();
    savedRevision=filename.isEmpty()?QByteArray():revision;
    if(!recovery)recordRecent(path);
    else recoveredFrom=path;
    if(recovery||legacy||!replacements.isEmpty()||!project.sourceWarnings.isEmpty())undo.resetClean();
    setMode(Mode::Explore);refresh(true);resetTrail();viewChanged=false;
    if(recovery)notify("已恢复上次工作。请用 Ctrl+S 另存工程。",7000);
    else if(legacy)notify("已导入旧版工程。保存时会生成新的 .mygis 文件。");
    else if(!replacements.isEmpty())notify("数据位置已修复，保存工程后生效。");
    return true;
}
bool MainWindow::save(bool as) {
    QString target=filename;
    if(as||target.isEmpty()) {
        auto suggested=target.isEmpty()?QDir(lastFolder()).filePath((demo?"青屿湾":"我的地图")+QString(".mygis")):target;
        auto path=QFileDialog::getSaveFileName(this,"保存工程",suggested,"MYGIS 工程 (*.mygis)");
        if(path.isEmpty())return false;
        if(!path.endsWith(".mygis",Qt::CaseInsensitive)) {
            path+=".mygis";
            if(QFileInfo::exists(path)&&!confirm(this,"已有同名工程","确认替换 "+QDir::toNativeSeparators(path)+"？","替换"))return false;
        }
        target=path;
    }
    if(!recoveryFile.isEmpty()&&QFileInfo(target).absoluteDir()==QFileInfo(recoveryFile).absoluteDir()){
        warn(this,"这里是自动恢复专用目录。请选择工作文件夹保存工程。");
        return false;
    }
    bool current=!filename.isEmpty()&&QDir::cleanPath(QFileInfo(target).absoluteFilePath()).compare(
        QDir::cleanPath(QFileInfo(filename).absoluteFilePath()),Qt::CaseInsensitive)==0;
    QByteArray expected=savedRevision;
    if(!current&&!tryTask(this,"核对保存位置",[&]{expected=projectRevision(target);}))return false;
    const auto snapshot=project;
    const auto changed=changedFiles(snapshot);
    if(!changed.isEmpty()&&!confirm(this,"引用的数据有变化",changed.mid(0,8).join("\n")+
        "\n\n工程仍将引用外部文件。若要保留当前矢量内容，请取消并在工程菜单中选择「打包工程与数据」。","保留外部引用"))return false;
    try{
        QByteArray revision;
        runTask(this,"保存工程",[&]{revision=saveProject(snapshot,target,expected);});
        savedRevision=revision;
    }catch(const ProjectConflict&){
        if(as){
            warn(this,"该工程已在别处改动。请选择一个新的文件名，磁盘上的版本已保留。","工程有其他版本");
            return false;
        }
        if(confirm(this,"工程有其他版本","此工程自打开以来已被其他窗口修改、移动或删除。原文件和当前编辑均已保留。要把当前工作另存一份吗？","另存为"))return save(true);
        return false;
    }catch(const Cancelled&){return false;}
    catch(const std::exception& ex){warn(this,QString::fromUtf8(ex.what()));return false;}
    filename=target;recordRecent(filename);
    undo.setClean();demo=false;viewChanged=false;clearDraft();updateTitle();
    notify("工程已保存。外部图层仍引用原文件，请一并保留。");
    return true;
}
void MainWindow::pack() {
    if(project.layers.isEmpty()){notify("请先添加图层。");return;}
    QDialog dialog(this);dialog.setWindowTitle("打包工程与数据 · MYGIS");dialog.setMinimumWidth(485);
    auto* body=column(&dialog,20,12);
    auto* header=row();header->addWidget(glyph("folder","#118574",24));
    header->addWidget(text("打包工程与数据","title"));header->addStretch();body->addLayout(header);
    body->addWidget(text("生成可移动的新文件夹。矢量及其属性嵌入工程，栅格按原精度复制为 GeoTIFF，保留样式与地图视野。","muted",true));
    auto* form=new QFormLayout;form->setVerticalSpacing(10);
    auto* folder=new QLineEdit(filename.isEmpty()?lastFolder():QFileInfo(filename).absolutePath());
    folder->setObjectName("packageParent");
    auto* choose=button("浏览");auto* path=row();path->addWidget(folder,1);path->addWidget(choose);
    form->addRow("保存到",path);
    auto* name=new QLineEdit(filename.isEmpty()?(demo?"青屿湾":"我的地图"):QFileInfo(filename).completeBaseName()+"_工程包");
    name->setObjectName("packageName");form->addRow("新文件夹",name);body->addLayout(form);
    int hidden=int(std::count_if(project.layers.cbegin(),project.layers.cend(),[](const Layer& l){return !l.visible;}));
    auto* all=new QCheckBox(QString("包含 %1 个隐藏图层").arg(hidden));all->setChecked(true);all->setVisible(hidden>0);
    auto* history=new QCheckBox("附带操作历史（可能包含数据名称和坐标）");
    history->setEnabled(!project.history.isEmpty());body->addWidget(all);body->addWidget(history);
    auto* marks=new QCheckBox("包含地图书签和收藏位置");marks->setChecked(true);marks->setVisible(!project.bookmarks.isEmpty());body->addWidget(marks);
    auto* open=new QCheckBox("保存后打开文件夹");open->setChecked(true);open->setObjectName("openPackage");body->addWidget(open);
    body->addWidget(text("会复制所含图层的全部要素。分享前请检查属性中的私人信息和数据授权。","muted",true));
    auto* foot=row();foot->addStretch();auto* cancel=button("取消");auto* go=button("开始打包","save","primary");
    foot->addWidget(cancel);foot->addWidget(go);body->addLayout(foot);
    connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    connect(choose,&QPushButton::clicked,&dialog,[&] {
        auto dir=QFileDialog::getExistingDirectory(&dialog,"选择存放工程包的文件夹",folder->text());
        if(!dir.isEmpty())folder->setText(dir);
    });
    connect(go,&QPushButton::clicked,&dialog,[&] {
        guard(&dialog,[&] {
            auto leaf=name->text().trimmed();
            if(leaf.isEmpty()||leaf.endsWith('.')||leaf.contains(QRegularExpression(R"re([<>:"/\\|?*])re")))
                problem("请输入合法的新文件夹名称。");
            QDir dir(folder->text().trimmed());
            if(!dir.isAbsolute()||!dir.exists())problem("请选择有效的存放目录。");
            auto dest=dir.absoluteFilePath(leaf);
            if(QFileInfo::exists(dest))problem("这里已有同名文件或文件夹。请换一个名称。");
            PackOptions opts{all->isChecked(),history->isChecked()};
            auto snapshot=project;snapshot.view=canvas->view();
            if(!marks->isChecked())snapshot.bookmarks.clear();
            QString saved;
            if(!tryTask(&dialog,"打包并验证工程",[&]{saved=packProject(snapshot,dest,opts);}))return;
            dialog.accept();
            notify("工程包已保存。复制整个文件夹即可在另一台电脑打开。",6500);
            if(open->isChecked())QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(saved).absolutePath()));
        });
    });
    dialog.exec();
}

void MainWindow::clearDraft() {
    autosave.stop();
    if(!recoveryFile.isEmpty())QFile::remove(recoveryFile);
    if(!recoveredFrom.isEmpty()){QFile::remove(recoveredFrom);recoveredFrom.clear();}
}
void MainWindow::autosaveDraft() {
    if(undo.isClean()||writingDraft||recoveryFile.isEmpty())return;
    if(QApplication::activeModalWidget()){autosave.start();return;}
    QScopedValueRollback<bool> saving(writingDraft,true);
    const auto snapshot=project;
    try {
        runTask(this,"保存恢复副本",[&]{saveProject(snapshot,recoveryFile);});
        if(!recoveredFrom.isEmpty()){QFile::remove(recoveredFrom);recoveredFrom.clear();}
    }catch(const std::exception& ex) {
        hint("恢复副本未保存，请手动保存工程。"+QString::fromUtf8(ex.what()));
    }
}
void MainWindow::recoverIfNeeded() {
    if(recoveryFile.isEmpty())return;
    auto dir=QFileInfo(recoveryFile).absoluteDir();
    for(const auto& f:dir.entryInfoList({"*.mygis"},QDir::Files|QDir::NoSymLinks,QDir::Time)) {
        if(QUuid(f.completeBaseName()).isNull())continue;
        auto path=f.absoluteFilePath();
        QLockFile check(path+".lock");check.setStaleLockTime(0);
        if(path==recoveryFile || !check.tryLock())continue;
        QMessageBox prompt(this);prompt.setWindowTitle("恢复工作");
        prompt.setText("发现未正常关闭的工程，最后备份于 "+f.lastModified().toString("yyyy-MM-dd hh:mm:ss")+"。");
        auto* restore=prompt.addButton("恢复工程",QMessageBox::AcceptRole);
        auto* discard=prompt.addButton("丢弃备份",QMessageBox::DestructiveRole);
        prompt.addButton("下次提醒",QMessageBox::RejectRole);
        prompt.setDefaultButton(restore);prompt.exec();
        if(prompt.clickedButton()==restore){load(path,true);return;}
        if(prompt.clickedButton()==discard)QFile::remove(path);else return;
    }
}
void MainWindow::dragEnterEvent(QDragEnterEvent* e) {
    if(e->mimeData()->hasUrls()&&!dropped(e->mimeData()).isEmpty())e->acceptProposedAction();
}
void MainWindow::dropEvent(QDropEvent* e) {
    const auto files=dropped(e->mimeData());if(files.isEmpty())return;
    e->acceptProposedAction();
    QTimer::singleShot(0,this,[this,files]{addData(files);});
}
void MainWindow::chooseData() {
    auto v=filters(vectorExtensions()),r=filters(rasterExtensions());
    auto paths=QFileDialog::getOpenFileNames(this,"添加矢量或栅格数据",lastFolder(),
        "空间数据 ("+v+" "+r+");;表格 (*.csv *.tsv *.xlsx *.ods);;矢量 ("+v+");;栅格 ("+r+");;所有文件 (*)");
    if(!paths.isEmpty())addData(paths);
}


void MainWindow::addData(const QStringList& files) {
    if(files.isEmpty())return;
    for(const auto& path:files) if(path.endsWith(".mygis",Qt::CaseInsensitive)) {
        if(files.size()>1){warn(this,"请先单独打开工程，再添加其他数据。");return;}
        load(path);return;
    }
    QSettings().setValue("lastFolder",QFileInfo(files.first()).absolutePath());
    const bool fresh=demo && undo.isClean() && filename.isEmpty();
    Project next=fresh?Project{}:project;
    QStringList errors,notices;
    QSet<QString> added;
    int count=0;
    QRectF extent;
    bool aborted=false;
    for(const auto& path:files) {
        if(aborted)break;
        try {
            const bool raster=!isVectorFile(path);
            auto actual=raster?resolveRasterPath(path):path;
            auto key=QFileInfo(actual).absoluteFilePath().toCaseFolded();
            if(added.contains(key))continue;
            auto names=chooseSublayers(this,actual,raster);
            for(const auto& sub:names) {
                Layer layer;
                if(isTable(actual))layer=importTable(this,next,actual);
                else runTask(this,"加载 "+QFileInfo(actual).fileName(),[&]{layer=openLayer(actual,raster,sub);});
                if(layer.crs().isEmpty() && (!raster||layer.image.georeferenced)) {
                    QString pref=next.crs.isEmpty()?"4326":crsId(next.crs);
                    QString ref=requestCrs(this,next,"数据缺少坐标系",
                        "「"+layer.name+"」没有坐标系信息。请依据数据说明选择它原本使用的坐标系，不能凭数值猜测。此操作只指定含义，不移动坐标。",pref,next.crs.isEmpty());
                    if(raster)layer.image.crs=ref;else layer.data.crs=ref;
                }
                if(raster)for(const auto& warning:layer.image.warnings)notices<<layer.name+" · "+warning;
                if(raster && layer.image.locationArray)notices<<"按定位数组生成 WGS 84 最近邻视图，统计与导出使用校正后的网格。";
                if(raster&&!layer.image.georeferenced){
                    if(next.crs.isEmpty())notices<<"「"+layer.name+"」按像素坐标显示。如需叠加，请从「工程」进入影像配准。";
                    else if(files.size()==1&&names.size()==1){
                        if(!confirm(this,"影像缺少定位","可以在影像和当前地图上选取对应位置，生成带坐标的 GeoTIFF。原图保持不变。","开始配准"))return;
                        QString record;
                        layer=registrationDialog(this,next,layer,record);
                        next.history<<record;
                    }else problem("影像缺少地理定位。请从「工程 → 影像配准」单独处理。");
                }
                checkCompatible(next,layer);
                if(next.layers.isEmpty() && next.crs.isEmpty())next.crs=layer.crs();
                auto bounds=layerExtent(layer,next.crs);
                if(bounds.isValid())extent=extent.united(bounds);
                if(!raster) {
                    static const QVector<QColor> colors{"#128578","#d7853e","#457bb4","#9870b6","#c04b66","#589447","#88724e"};
                    layer.symbol.color=colors.at(next.layers.size()%colors.size());
                    for(auto& warning:layer.data.warnings)notices<<layer.name+" · "+warning;
                }
                if(!count)next.active=layer.id;
                if(raster)next.layers.append(std::move(layer));
                else next.layers.prepend(std::move(layer));
                ++count;
            }
            added.insert(key);
        }catch(const Cancelled&){aborted=true;}
        catch(const std::exception& error) {
            errors.append(QFileInfo(path).fileName()+"\n"+QString::fromUtf8(error.what()));
        }
    }
    if(count>0) {
        if(fresh) {
            clearDraft();undo.clear();demo=false;project={};setMode(Mode::Explore);
        }
        bool zoom=project.layers.isEmpty() || !project.view.isValid() || !project.view.intersects(extent);
        if(zoom && extent.isValid())next.view=fitBounds(extent,canvas->size(),.08);
        commit(std::move(next),QString("添加 %1 个图层").arg(count),-1,zoom);
        hint(QString("已添加 %1 个图层   ·   双击图层名称定位，右键查看更多操作").arg(count));
        if(!notices.isEmpty())notify(notices.first()+(notices.size()>1?"   ·   详见图层详情":""),9500);
    }
    if(!errors.isEmpty())warn(this,errors.mid(0,12).join("\n\n")+(errors.size()>12?"\n…":""),
        QString("已加载 %1 个图层，%2 个文件未完成").arg(count).arg(errors.size()));
}
void MainWindow::mapCrs() {
    if(!project.layers.isEmpty()&&project.crs.isEmpty()) {
        warn(this,"地图中的数据没有定义坐标系。请先右击图层，指定真实的源坐标系。");return;
    }
    auto target=requestCrs(this,project,"地图显示坐标系","地图会即时转换各图层的显示位置。原始文件保持不变。要生成新数据，请从工具箱选择坐标转换。",
                           project.crs.isEmpty()?"4326":crsId(project.crs));
    if(sameCrs(project.crs,target))return;
    Project next=project;
    next.crs=target;
    if(!next.layers.isEmpty()) {
        for(const auto& layer:next.layers)checkCompatible(next,layer);
        next.view=project.view.isValid()?Transform(project.crs,target)(project.view):allBounds(next);
    }
    commit(std::move(next),"切换地图坐标系",-1,true);
}
void MainWindow::assignCrs() {
    const auto* l=active();if(!l)return;
    if(!l->crs().isEmpty()) {
        if(confirm(this,"已有坐标系","该图层已定义为 "+crsName(l->crs())+"。如需换到其他坐标系，请转换坐标并生成新图层。","坐标转换"))
            process(l->raster?"rproject":"reproject");
        return;
    }
    if(l->raster&&!l->image.georeferenced) {
        if(confirm(this,"影像缺少定位","指定坐标系无法决定像元所在的位置。请先配准影像，或补齐正确的世界文件。","开始配准"))georeference();
        return;
    }
    if(project.layers.size()>1 && project.crs.isEmpty()) {
        warn(this,"请把未定义坐标系的图层逐个导入空白工程，在导入时分别指定原始坐标系。");return;
    }
    auto target=requestCrs(this,project,"指定源坐标系","仅在已知原始数据的坐标含义时指定。此操作只记录在工程内，不转换坐标值。","4326");
    auto next=project;
    auto& x=next.layers[activeRow()];
    if(x.raster)x.image.crs=target;else x.data.crs=target;
    if(next.crs.isEmpty())next.crs=target;
    next.view=layerExtent(x,next.crs);
    commit(std::move(next),"指定源坐标系",-1,true);
}
void MainWindow::encoding() {
    const auto* l=active();
    if(!l || l->raster || l->embedded || !QStringList{"shp","csv","tsv"}.contains(QFileInfo(l->source).suffix().toLower())) {
        warn(this,"重新选择编码适用于未编辑的 Shapefile、CSV 和 TSV 文件。");return;
    }
    QStringList options{"UTF-8","GB18030","GBK","BIG5","CP1252","CP932"};
    bool ok;
    auto value=QInputDialog::getItem(this,"选择编码","将按所选编码重新读取属性",options,qMax(0,int(options.indexOf(l->encoding))),false,&ok);
    if(!ok || value==l->encoding)return;
    Layer updated=*l;updated.encoding=value;
    if(!tryTask(this,"重新读取属性",[&]{updated.data=readVector(updated.source,{updated.sublayer,value,l->crs(),{}, {}});}))return;
    updated.selected.clear();updated.symbol.classifyField=-1;updated.symbol.palette.clear();updated.symbol.categories.clear();
    updated.symbol.scheme.clear();updated.symbol.breaks.clear();
    changeLayer("重读编码",[&](Layer& x){x=updated;});
}
void MainWindow::exportData() {
    const auto* l=active();if(!l)return;
    if(l->raster){process("convert");return;}
    bool subsetOnly=false;
    if(!l->selected.isEmpty()) {
        QMessageBox msg(this);msg.setWindowTitle("要导出哪些要素？");
        msg.setTextFormat(Qt::PlainText);msg.setText(l->name);
        auto* some=msg.addButton(QString("仅选中 %1 条").arg(l->selected.size()),QMessageBox::AcceptRole);
        auto* all=msg.addButton(QString("全部 %1 条").arg(l->data.features.size()),QMessageBox::ActionRole);
        msg.addButton("取消",QMessageBox::RejectRole);msg.setDefaultButton(some);msg.exec();
        subsetOnly=msg.clickedButton()==some;
        if(!subsetOnly&&msg.clickedButton()!=all)return;
    }
    auto dir=outputFolder();QDir().mkpath(dir);
    auto suggestion=suggestFile(l->name+(subsetOnly?"_选中":""),"gpkg",dir);
    auto path=newFile(this,"导出矢量图层",suggestion,
        "GeoPackage 推荐 (*.gpkg);;Shapefile (*.shp);;GeoJSON (*.geojson);;表格与 WKT (*.csv);;KML (*.kml);;FlatGeobuf (*.fgb)");
    if(path.isEmpty())return;
    auto outputData=subsetOnly?subset(l->data,l->selected):l->data;
    auto notes=exportWarnings(outputData,QFileInfo(path).suffix().toLower());
    if(!notes.isEmpty()&&!confirm(this,"导出前确认",notes.join("\n"),"继续导出"))return;
    if(tryTask(this,"导出 "+l->name,[&]{exportVector(outputData,path);})) {
        QSettings().setValue("results",QFileInfo(path).absolutePath());
        notify(QString("已导出 %1 条要素\n").arg(outputData.features.size())+QDir::toNativeSeparators(path),6500);
    }
}
void MainWindow::exportMap() {
    Project scene=project;scene.view=canvas->view();
    exportLayout(this,scene,filename.isEmpty()?(demo?"青屿湾 · 公共交通":active()->name):QFileInfo(filename).completeBaseName());
}
}
