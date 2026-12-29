#include "core/maps.h"
#include "ui/window.h"
#include "ui/layers.h"
#include "ui/widgets.h"
#include "ui/jobs.h"
#include "core/geo.h"
#include "core/project.h"

#include <QDialog>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QInputDialog>
#include <QLineEdit>
#include <QScopedValueRollback>
#include <QScreen>
#include <QTableWidget>
#include <QtConcurrent/QtConcurrentRun>

namespace mygis {
void MainWindow::resetTrail(){
    viewTrail.reset(project.layers.isEmpty()?QRectF{}:canvas->view());
    trailClock.invalidate();
}
void MainWindow::travel(int delta){
    auto target=viewTrail.move(delta);
    if(!target){notify(delta<0?"没有更早的地图视图。":"已经是最近的地图视图。");return;}
    QScopedValueRollback<bool> restoring(walking,true);
    canvas->fit(*target,0);trailClock.invalidate();
}
void MainWindow::bookmark(int replace){
    const bool rename=replace>=0&&replace<project.bookmarks.size();
    if(!rename&&(project.layers.isEmpty()||!canvas->view().isValid()||project.crs.isEmpty()))
        problem("请先打开带坐标系的地图，再收藏位置。");
    QInputDialog prompt(this);prompt.setWindowTitle(rename?"重命名地图书签":"收藏当前位置");
    prompt.setLabelText(rename?"新的书签名称":"为当前地图范围起一个名字。以后按 Ctrl+F 就能找到。");
    prompt.setTextValue(rename?project.bookmarks[replace].name:"");
    prompt.setOkButtonText(rename?"重命名":"添加书签");prompt.setCancelButtonText("取消");
    if(auto* input=prompt.findChild<QLineEdit*>()){input->setMaxLength(128);input->setObjectName("bookmarkName");}
    while(prompt.exec()){
        auto label=prompt.textValue().trimmed();
        if(label.isEmpty()){prompt.setLabelText("请输入书签名称。");continue;}
        bool exists=false;
        for(int i=0;i<project.bookmarks.size();++i)
            if(i!=replace&&project.bookmarks.at(i).name.compare(label,Qt::CaseInsensitive)==0)exists=true;
        if(exists){prompt.setLabelText("已有同名书签，请换一个名称。");continue;}
        auto next=project;
        if(rename)next.bookmarks[replace].name=label;
        else next.bookmarks.append({label,project.crs,canvas->view()});
        commit(std::move(next),rename?"重命名书签":"添加地图书签");
        notify("已收藏「"+label+"」。按 Ctrl+F 访问，保存工程后保留。");
        return;
    }
}

void MainWindow::findOnMap(){
    if(project.layers.isEmpty()){notify("请先添加数据，再查找要素或收藏位置。");return;}
    QDialog dialog(this);dialog.setWindowTitle("查找要素与书签 · MYGIS");
    auto* root=column(&dialog,18,11);
    auto* heading=row();heading->addWidget(glyph("search","#148575",23));
    heading->addWidget(text("查找要素与书签","title"));heading->addStretch();
    auto* add=button("收藏当前位置","plus");add->setToolTip("添加地图书签   Ctrl+D");
    heading->addWidget(add);root->addLayout(heading);
    auto* filters=row();
    auto* query=new QLineEdit;query->setObjectName("searchMap");
    query->setClearButtonEnabled(true);query->setMaxLength(200);
    query->setPlaceholderText("搜索名称、属性值或编号，可以用空格分隔多个关键词");
    auto* scope=new QComboBox;scope->setObjectName("searchScope");
    scope->addItems({"可见矢量图层","全部矢量图层","仅当前图层"});
    filters->addWidget(query,1);filters->addWidget(scope);root->addLayout(filters);
    auto* resultsTable=new QTableWidget(0,3);resultsTable->setObjectName("searchResults");
    resultsTable->setHorizontalHeaderLabels({"名称","来源","匹配内容 / 书签中心"});
    resultsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    resultsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    resultsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    resultsTable->setAlternatingRowColors(true);resultsTable->setShowGrid(false);
    resultsTable->verticalHeader()->hide();resultsTable->verticalHeader()->setDefaultSectionSize(35);
    resultsTable->setColumnWidth(0,174);resultsTable->setColumnWidth(1,163);resultsTable->horizontalHeader()->setStretchLastSection(true);
    auto* empty=text("输入地名或属性开始查找。也可以先收藏当前位置。","muted",true);
    empty->setAlignment(Qt::AlignCenter);empty->setMinimumHeight(150);
    root->addWidget(empty,1);root->addWidget(resultsTable,1);
    auto* summary=text({},"muted",true);root->addWidget(summary);
    auto* footer=row();
    auto* rename=button("重命名书签","edit");auto* remove=button("删除书签","trash");
    auto* close=button("关闭");auto* zoom=button("定位","target","primary");
    footer->addWidget(rename);footer->addWidget(remove);footer->addStretch();footer->addWidget(close);footer->addWidget(zoom);
    root->addLayout(footer);

    enum {Locate,Add,Rename,Remove};
    int action=Locate;
    PlaceList found;
    auto refresh=[&]{
        auto i=resultsTable->currentRow();bool valid=i>=0&&i<found.results.size();
        zoom->setEnabled(valid);
        bool mark=valid&&found.results.at(i).bookmark>=0;
        rename->setVisible(mark);remove->setVisible(mark);
    };
    auto display=[&](PlaceList entries){
        found=std::move(entries);
        int n=int(found.results.size());bool blank=query->text().trimmed().isEmpty();
        {
            QSignalBlocker block(resultsTable);resultsTable->clearContents();resultsTable->setRowCount(n);
            for(int i=0;i<n;++i){
                auto& result=found.results[i];
                for(int col=0;col<3;++col){
                    QString s=col==0?result.title:col==1?result.source:result.details;
                    auto* value=new QTableWidgetItem(s);value->setToolTip(s.toHtmlEscaped());
                    if(col==0)value->setIcon(icon(result.bookmark>=0?"target":"point","#0c766c"));
                    resultsTable->setItem(i,col,value);
                }
            }
            if(n){resultsTable->setCurrentCell(0,0);resultsTable->scrollToTop();}
        }
        resultsTable->setVisible(n>0);empty->setVisible(!n);
        QString note=blank?"输入地名或属性开始查找。这里也会列出当前工程的地图书签。":
            "没有可定位的匹配项。试试缩短关键词，或改选「全部矢量图层」。";
        empty->setText(found.error.isEmpty()?note:found.error);
        summary->setText(found.more?QString("显示前 %1 项，请增加关键词缩小范围。").arg(n):
            blank?"书签保存位置和比例范围。Alt+← 回到上一视图，Alt+→ 前进。":
            QString("找到 %1 项     ·     双击或按回车定位，隐藏图层会同时显示。").arg(n));
        refresh();
    };
    TaskPtr pending;
    quint64 requested=0,started=0;
    QFutureWatcher<PlaceList> worker;
    QTimer debounce;debounce.setSingleShot(true);
    auto launch=[&]{
        if(worker.isRunning())return;
        auto key=query->text();started=requested;
        auto mode=SearchScope(scope->currentIndex());pending=std::make_shared<Task>();
        worker.setFuture(QtConcurrent::run([state=project,key,mode,task=pending]{
            TaskScope scope(task.get());
            try{return findPlaces(state,key,mode);}
            catch(const Cancelled&){return PlaceList{};}
            catch(const std::exception& e){return PlaceList{{},false,QString::fromUtf8(e.what())};}
        }));
    };
    auto search=[&]{
        if(pending)pending->stop=true;
        ++requested;debounce.start(150);
        found={};summary->setText("正在查找…");refresh();
    };
    connect(&debounce,&QTimer::timeout,&dialog,launch);
    connect(&worker,&QFutureWatcher<PlaceList>::finished,&dialog,[&]{
        if(requested==started)display(worker.result());
        else if(!debounce.isActive())debounce.start(0);
    });
    connect(resultsTable,&QTableWidget::currentCellChanged,&dialog,refresh);
    connect(query,&QLineEdit::textChanged,&dialog,search);
    connect(scope,&QComboBox::currentIndexChanged,&dialog,search);
    connect(query,&QLineEdit::returnPressed,&dialog,[&]{if(zoom->isEnabled())dialog.accept();});
    connect(resultsTable,&QTableWidget::cellDoubleClicked,&dialog,[&]{if(zoom->isEnabled())dialog.accept();});
    connect(add,&QPushButton::clicked,&dialog,[&]{action=Add;dialog.accept();});
    connect(rename,&QPushButton::clicked,&dialog,[&]{action=Rename;dialog.accept();});
    connect(remove,&QPushButton::clicked,&dialog,[&]{action=Remove;dialog.accept();});
    connect(close,&QPushButton::clicked,&dialog,&QDialog::reject);
    connect(zoom,&QPushButton::clicked,&dialog,&QDialog::accept);
    display(findPlaces(project,{},SearchScope::Visible));query->setFocus();
    dialog.resize(QSize(745,508).boundedTo(screen()->availableGeometry().size()-QSize(60,80)));
    bool accepted=dialog.exec();
    debounce.stop();worker.disconnect(&dialog);if(pending)pending->stop=true;
    if(!accepted)return;
    if(action==Add){bookmark();return;}
    int i=resultsTable->currentRow();
    if(i<0||i>=found.results.size())return;
    auto chosen=found.results.at(i);
    if(chosen.bookmark>=0){
        if(action==Rename){bookmark(chosen.bookmark);return;}
        if(action==Remove){
            auto next=project;next.bookmarks.removeAt(chosen.bookmark);
            commit(std::move(next),"删除地图书签");notify("书签已删除，Ctrl+Z 可撤销。");return;
        }
        auto mark=project.bookmarks.at(chosen.bookmark);
        canvas->fit(Transform(mark.crs,project.crs)(mark.view),0);notify("已定位到「"+mark.name+"」。");return;
    }
    setMode(Mode::Explore);setActive(chosen.layer);
    if(active()&&(!active()->shown()||active()->opacity<=0)) {
        auto next=project;revealLayer(next,chosen.layer);
        if(next.layers[activeRow()].opacity<=0)next.layers[activeRow()].opacity=1;
        commit(std::move(next),"显示搜索结果");
    }
    select(chosen.layer,{chosen.row},false,true);zoomSelection();
    layers->revealActive();
}
} // namespace mygis
