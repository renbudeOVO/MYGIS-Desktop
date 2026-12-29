#include "ui/book_dialog.h"
#include "ui/widgets.h"
#include "ui/dialogs.h"
#include "ui/jobs.h"
#include "core/maps.h"
#include "core/context.h"
#include <QCheckBox>
#include <QBuffer>
#include <QDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QListWidget>
#include <QPainter>
#include <QScreen>
#include <QSettings>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>

namespace mygis {
namespace {
struct Sheet {
    Layout opt;
    int mapIndex=0;
    QString name;
    QImage image;
    QByteArray compressed;
    double denominator=0;
    QString notes,error;
    bool checked=false;
};
class Paper final:public QWidget {
public:
    QImage image;
    QString note;
    Paper(){setMinimumSize(295,240);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);}
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.fillRect(rect(),QColor("#e6edef"));
        if(image.isNull()){
            p.setPen(QColor("#59717b"));p.drawText(rect().adjusted(30,30,-30,-30),
                Qt::AlignCenter|Qt::TextWordWrap,note);return;
        }
        auto size=image.size().scaled(this->size()-QSize(48,48),Qt::KeepAspectRatio);
        auto target=QRect(QPoint{},size);target.moveCenter(rect().center());
        for(int n=6;n>=1;--n)p.fillRect(target.adjusted(-n,1-n,n,n+2),QColor(5,40,36,7));
        p.setRenderHint(QPainter::SmoothPixmapTransform);p.drawImage(target,image);
    }
};
class Book final:public QDialog {
    const Project scene;
    const bool areaBook;
    int decoded=-1;
    QImage activeProof;
    QVector<Sheet> sheets;
    QListWidget* list;
    QCheckBox* gray;
    QComboBox* dpi;
    QPushButton* publish;
    Paper* proof;
    QLabel *message,*status,*paperInfo;
    int next=0;
    TaskPtr task=std::make_shared<Task>();
    QFutureWatcher<Sheet> render;
    bool updating=false;
    QVector<int> checkedRows() const {
        QVector<int> result;
        for(int i=0;i<list->count();++i){
            auto* item=list->item(i);
            if(item->checkState()!=Qt::Checked)continue;
            result<<item->data(Qt::UserRole).toInt();
        }
        return result;
    }
    QVector<BookPage> pages() const {
        QVector<BookPage> result;
        for(int n:checkedRows()){
            const auto& sheet=sheets.at(n);
            auto layout=sheet.opt;layout.dpi=dpi->currentData().toInt();layout.grayscale=gray->isChecked();
            result<<BookPage{sheet.mapIndex,std::move(layout),sheet.name};
        }
        return result;
    }
    void refresh(){
        if(updating||!list->currentItem())return;
        const int n=list->currentItem()->data(Qt::UserRole).toInt();
        const auto& current=sheets.at(n);
        if(decoded!=n||activeProof.isNull()){
            activeProof=current.compressed.isEmpty()?current.image:QImage::fromData(current.compressed,"PNG");
            decoded=n;
        }
        proof->image=gray->isChecked()?activeProof.convertToFormat(QImage::Format_Grayscale8):activeProof;
        proof->note=current.checked?current.error:"正在生成预览…";proof->update();
        auto mm=sheetMM(current.opt);
        auto description=QString("%1  ·  %2 × %3 mm").arg(current.name)
                           .arg(mm.width(),0,'g',5).arg(mm.height(),0,'g',5);
        if(current.denominator>=1.)description+="    ·    约 1 ∶ "+QLocale(QLocale::Chinese).toString(qRound64(current.denominator));
        paperInfo->setText(description);paperInfo->setToolTip(description);
        auto selected=checkedRows();int issues=0,missing=0,waiting=0;
        for(int k:selected){
            const auto& page=sheets.at(k);
            if(!page.checked)++waiting;
            else if(!page.error.isEmpty())++missing;
            else if(!page.notes.isEmpty())++issues;
        }
        QString footer=QString("已选 %1 / %2 页").arg(selected.size()).arg(list->count());
        if(missing)footer+=QString("   ·   %1 页有误，请取消勾选或返回调整").arg(missing);
        else if(waiting)footer+=QString("   ·   正在检查 %1 页…").arg(waiting);
        else if(issues)footer+=QString("   ·   %1 页有排版提示").arg(issues);
        status->setText(footer);publish->setEnabled(!missing&&!waiting&&!selected.isEmpty());
        auto help=areaBook?"按区域决定每页范围，分类与图例沿用整张地图。返回可修改分区和比例。":
            "每张地图沿用自己的纸张与版式。当前地图使用本次编辑，其他页使用已保存的布局。";
        message->setText(current.notes.isEmpty()?help:current.notes);
        message->setToolTip(message->text());
    }
    void start(){
        while(next<sheets.size()&&sheets.at(next).checked)++next;
        if(next==sheets.size()){refresh();return;}
        render.setFuture(QtConcurrent::run([project=scene,large=sheets.size()>24,stop=task,page=sheets.at(next)]() mutable {
            TaskScope scope(stop.get());
            try{
                switchMap(project,page.mapIndex);
                auto result=layoutSample(project,page.opt,large?880:1020);
                page.denominator=result.denominator;
                page.image=std::move(result.image);
                page.notes=result.warnings.join("  ");
                if(large){
                    QBuffer output(&page.compressed);
                    if(!output.open(QIODevice::WriteOnly)||!page.image.save(&output,"PNG"))
                        page.compressed.clear();
                }
            }catch(const std::exception& e){page.error=QString::fromUtf8(e.what());}
            page.checked=true;return page;
        }));
    }
    void finish(){
        auto result=render.result();
        sheets[next]=result;
        if(!result.compressed.isEmpty())sheets[next].image={};
        updating=true;
        for(int i=0;i<list->count();++i){
            auto* it=list->item(i);if(it->data(Qt::UserRole).toInt()!=next)continue;
            if(!result.error.isEmpty()){
                it->setIcon(icon("info","#a44e2a"));it->setToolTip(result.error);
                it->setForeground(QColor("#9e4d2d"));
            }else{
                auto thumb=QPixmap::fromImage(result.image.scaled(51,46,Qt::KeepAspectRatio,Qt::SmoothTransformation));
                it->setIcon(QIcon(thumb));
                if(!result.notes.isEmpty())it->setToolTip(result.notes);
            }
        }
        updating=false;++next;refresh();start();
    }
    void moveItem(int offset){
        int row=list->currentRow();
        int to=row+offset;if(row<0||to<0||to>=list->count())return;
        updating=true;
        auto* item=list->takeItem(row);list->insertItem(to,item);list->setCurrentRow(to);
        updating=false;refresh();
    }
    void saveBook(){
        if(!publish->isEnabled())return;
        const auto plan=pages();if(plan.isEmpty())return;
        QStringList warnings;
        for(int index:checkedRows()){
            const auto& entry=sheets.at(index);
            if(!entry.notes.isEmpty())warnings<<entry.name+" · "+entry.notes;
        }
        if(!warnings.isEmpty()&&!confirm(this,"检查地图集",warnings.mid(0,5).join("\n")+
            QString("\n共 %1 页提示，仍按当前版式合订吗？").arg(warnings.size()),"导出"))return;
        const auto target=newFile(this,"合订地图集",suggestFile(areaBook?"分区地图集":"地图集","pdf",QSettings().value("results").toString()),
                                   "PDF (*.pdf)");
        if(target.isEmpty())return;
        if(!tryTask(this,"合订 PDF 地图集",[&]{writeMapBook(scene,plan,target);}))return;
        QSettings().setValue("results",QFileInfo(target).absolutePath());
        exported=target;accept();
    }
public:
    QString exported;
    Book(QWidget* host,const Project& p,const Layout& current,const QVector<BookPage>& plans={}):
        QDialog(host),scene(p),areaBook(!plans.isEmpty()){
        setWindowTitle(areaBook?"按区出图 · 逐页预览":"合订 PDF 地图集");setObjectName("mapBook");
        setWindowFlags(windowFlags()|Qt::WindowMaximizeButtonHint);
        auto* root=column(this,0,0);
        auto* top=panel();auto* head=row(top,13,9);
        head->addWidget(glyph("book","#107871",22));head->addWidget(text(areaBook?"分区地图集":"合订地图集","heading"));
        head->addWidget(contextHelp(this,areaBook?"按区出图":"合订 PDF 与输出格式"));
        head->addStretch();head->addWidget(text("全册","muted"));gray=new QCheckBox("灰度");gray->setChecked(current.grayscale);
        head->addWidget(gray);dpi=new QComboBox;dpi->setObjectName("bookDpi");
        for(int v:{96,150,240,300,450,600})dpi->addItem(QString("%1 dpi").arg(v),v);
        if(dpi->findData(current.dpi)<0)dpi->addItem(QString("%1 dpi").arg(current.dpi),current.dpi);
        choose(dpi,current.dpi);head->addWidget(dpi);root->addWidget(top);root->addWidget(divider());
        auto* middle=row(nullptr,0,0);root->addLayout(middle,1);
        auto* side=panel();side->setFixedWidth(295);auto* col=column(side,13,10);
        col->addWidget(text(areaBook?"勾选区域，拖动调整页序":"勾选地图，拖动调整页序","label"));
        list=new QListWidget;list->setObjectName("bookPages");list->setIconSize({51,46});
        list->setDragDropMode(QAbstractItemView::InternalMove);
        list->setDefaultDropAction(Qt::MoveAction);list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setTextElideMode(Qt::ElideMiddle);list->setSpacing(2);
        const int count=areaBook?int(plans.size()):p.mapCount();
        for(int i=0;i<count;++i){
            Sheet page;page.mapIndex=areaBook?plans.at(i).mapIndex:i;
            const auto& sheet=mapAt(scene,page.mapIndex);const bool live=page.mapIndex==p.mapIndex;
            page.name=areaBook?plans.at(i).caption:sheet.mapName;
            page.opt=areaBook?plans.at(i).layout:live?current:readLayout(sheet.printLayout,sheet.mapName);
            page.opt.plain=false;page.opt.format="pdf";page.opt.grayscale=false;
            auto* it=new QListWidgetItem(icon("maps"),page.name,list);
            it->setData(Qt::UserRole,i);it->setFlags((it->flags()|Qt::ItemIsUserCheckable)&~Qt::ItemIsDropEnabled);
            it->setSizeHint({220,56});
            it->setToolTip(areaBook?page.opt.title:sheet.mapName+(live?" · 本次编辑":sheet.printLayout.isEmpty()?" · 自动排版":" · 已保存的布局"));
            bool any=std::any_of(sheet.layers.cbegin(),sheet.layers.cend(),[](const auto& l){return l.shown()&&l.opacity>0;});
            if(!any){
                page.error="本页没有可见的图层。请先开启需要显示的图层。";page.checked=true;
                it->setToolTip(page.error);it->setText(sheet.mapName+"  ·  无内容");
                it->setFlags(it->flags()&~Qt::ItemIsUserCheckable);it->setForeground(QColor("#819095"));
            }
            it->setCheckState(any?Qt::Checked:Qt::Unchecked);
            sheets<<page;
        }
        list->setCurrentRow(areaBook?0:p.mapIndex);col->addWidget(list,1);
        auto* order=row();auto* up=button("上移","up");auto* down=button("下移","down");
        auto* reverse=button("反选");order->addWidget(up);order->addWidget(down);order->addWidget(reverse);col->addLayout(order);
        connect(up,&QPushButton::clicked,this,[this]{moveItem(-1);});
        connect(down,&QPushButton::clicked,this,[this]{moveItem(1);});
        connect(reverse,&QPushButton::clicked,this,[this]{
            updating=true;
            for(int i=0;i<list->count();++i){
                auto* item=list->item(i);if(item->flags()&Qt::ItemIsUserCheckable)
                    item->setCheckState(item->checkState()==Qt::Checked?Qt::Unchecked:Qt::Checked);
            }
            updating=false;refresh();
        });
        middle->addWidget(side);middle->addWidget(divider(true));
        auto* display=column(nullptr,0,0);middle->addLayout(display,1);proof=new Paper;display->addWidget(proof,1);
        auto* about=panel();auto* info=column(about,11,5);
        paperInfo=text("","label");message=text("","muted",true);message->setMaximumHeight(48);
        for(auto* part:{paperInfo,message}){part->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);info->addWidget(part);}
        display->addWidget(about);root->addWidget(divider());
        auto* bottom=panel();auto* buttons=row(bottom,12,8);status=text("","muted",true);
        status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        buttons->addWidget(status,1);auto* cancel=button(areaBook?"返回选区":"返回排版");buttons->addWidget(cancel);
        publish=button("导出合订 PDF","export","primary");publish->setObjectName("bookExport");
        buttons->addWidget(publish);root->addWidget(bottom);
        connect(publish,&QPushButton::clicked,this,[this]{guard(this,[this]{saveBook();});});
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(gray,&QCheckBox::toggled,this,[this]{refresh();});
        connect(list,&QListWidget::currentRowChanged,this,[this]{refresh();});
        connect(list,&QListWidget::itemChanged,this,[this]{refresh();});
        connect(list->model(),&QAbstractItemModel::rowsMoved,this,[this]{refresh();});
        connect(&render,&QFutureWatcher<Sheet>::finished,this,&Book::finish);
        resize(QSize(1036,715).boundedTo(screen()->availableGeometry().size()-QSize(52,60)));
        refresh();QTimer::singleShot(0,this,[this]{start();});
    }
    ~Book()override{task->stop=true;render.waitForFinished();}
};
}
QString exportBook(QWidget* parent,const Project& p,const Layout& page) {
    Book dlg(parent,p,page);return dlg.exec()==QDialog::Accepted?dlg.exported:QString{};
}
QString reviewAreaBook(QWidget* parent,const Project& p,const Layout& page,const QVector<BookPage>& plans){
    if(plans.isEmpty())return {};
    Book dlg(parent,p,page,plans);return dlg.exec()==QDialog::Accepted?dlg.exported:QString{};
}
} // namespace mygis
