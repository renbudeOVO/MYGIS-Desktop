#include "ui/window.h"
#include "ui/attributes.h"
#include "ui/catalog.h"
#include "ui/widgets.h"
#include "ui/dialogs.h"
#include "ui/jobs.h"
#include "analysis/attributes.h"
#include "core/table.h"
#include "core/context.h"
#include "core/geo.h"
#include <QDateTime>
#include <QFileDialog>
#include <QCheckBox>
#include <QTableWidget>
#include <QHeaderView>
#include <QLineEdit>
#include <QFormLayout>
#include <QSignalBlocker>
#include <QLocale>
#include <QScreen>
#include <QScrollArea>

namespace mygis {
namespace {
QString displayValue(const QVariant& v) {
    if(v.isNull())return "〈空值〉";
    if(v.typeId()==QMetaType::Double)return QString::number(v.toDouble(),'g',8);
    if(v.toString().isEmpty())return "〈空字符串〉";
    return v.toString();
}
QComboBox* selector(QString name) {
    auto* box=new QComboBox;
    box->setObjectName(name);
    box->setMinimumContentsLength(5);
    box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    box->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    return box;
}
QTableWidget* grid() {
    auto* table=new QTableWidget;
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(29);
    table->horizontalHeader()->setStretchLastSection(true);
    table->horizontalHeader()->setDefaultSectionSize(110);
    table->setShowGrid(false);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    return table;
}
void rowValues(QTableWidget* table,int row,const QList<QVariant>& values) {
    for(int c=0;c<values.size();++c) {
        QString t=displayValue(values[c]);
        auto* item=new QTableWidgetItem(t.left(128));
        if(values[c].isNull())item->setForeground(QColor("#728991"));
        item->setToolTip(values[c].typeId()==QMetaType::Double?
             QString::number(values[c].toDouble(),'g',QLocale::FloatingPointShortest):t.left(512));
        if(c)item->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
        table->setItem(row,c,item);
    }
}
void showGroups(QWidget* host,const Summary& result) {
    QDialog dialog(host);
    dialog.setWindowTitle("分组统计结果 · MYGIS");
    auto* root=column(&dialog,18,10);
    auto* top=row();
    top->addWidget(text("统计结果","title"));
    top->addWidget(text("   "+result.field,"notice"));top->addStretch();
    top->addWidget(text(QString("共 %1 组").arg(result.groups.size()),"muted"));root->addLayout(top);
    auto* table=grid();table->setObjectName("summaryTable");
    auto labels=summaryColumns(result);
    table->setColumnCount(int(labels.size()));table->setHorizontalHeaderLabels(labels);
    int n=std::min(5000,int(result.groups.size()));
    table->setRowCount(n);table->setColumnWidth(0,135);
    for(int i=1;i<4;++i)table->setColumnWidth(i,67);
    for(int i=0;i<n;++i)rowValues(table,i,result.groups.at(i).values());
    root->addWidget(table,1);
    QString note="跳过空值，平均值未加权。小数最多显示 8 位有效数字，悬停或导出查看完整数值。";
    if(result.extraSpaces)note+=QString("  %1 条分组值带有首尾空格。").arg(result.extraSpaces);
    if(result.groups.size()>n)note+="  预览前 5000 组，导出包含所有结果。";
    root->addWidget(text(note,"muted",true));
    auto* foot=row();auto* save=button("导出 CSV","export","primary");auto* no=button("关闭");
    foot->addStretch();foot->addWidget(no);foot->addWidget(save);root->addLayout(foot);
    QObject::connect(save,&QPushButton::clicked,&dialog,[&]{
        auto path=newFile(&dialog,"保存分组统计",suggestFile(result.field+"_统计","csv"),"CSV 表格 (*.csv)");
        if(path.isEmpty())return;
        if(!path.endsWith(".csv",Qt::CaseInsensitive)){warn(&dialog,"请使用 .csv 扩展名。");return;}
        if(tryTask(&dialog,"导出分组统计",[&]{exportSummary(result,path);}))dialog.accept();
    });
    QObject::connect(no,&QPushButton::clicked,&dialog,&QDialog::accept);
    auto bounds=dialog.screen()->availableGeometry();
    dialog.resize(std::min(1080,bounds.width()-60),std::min(440,bounds.height()-85));
    dialog.exec();
}
QString fieldToken(QString name) {
    return "["+name.replace("]","]]")+"]";
}
}
void MainWindow::attributeTool(const QString& id) {
    const bool calc=id=="calc",join=id=="match";
    const auto& tool=spec(id);
    auto usable=[](const Layer& l){return !l.raster&&!l.data.features.isEmpty();};
    if(std::none_of(project.layers.cbegin(),project.layers.cend(),usable)) {
        if(confirm(this,"添加矢量数据","请先添加一个包含记录的矢量图层。","添加数据"))chooseData();
        if(std::none_of(project.layers.cbegin(),project.layers.cend(),usable))return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tool.name+" · MYGIS");
    auto* root=column(&dialog,0,0);
    auto* header=row(nullptr,16);
    header->addWidget(glyph(tool.icon,"#087a6d",23));header->addWidget(text(tool.name,"title"));
    header->addStretch();header->addWidget(text("属性表","notice"));root->addLayout(header);
    root->addWidget(divider());
    auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);
    auto* content=panel();auto* body=column(content,18,10);
    auto* form=new QFormLayout;form->setVerticalSpacing(9);form->setHorizontalSpacing(13);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);body->addLayout(form);
    auto* layerBox=selector("fieldInput");form->addRow("输入图层",layerBox);
    for(int i=0;i<project.layers.size();++i) {
        const auto& candidate=project.layers.at(i);
        if(!usable(candidate))continue;
        layerBox->addItem(QString("%1   ·   %2 条记录").arg(candidate.name).arg(candidate.data.features.size()),i);
        if(candidate.id==project.active)layerBox->setCurrentIndex(layerBox->count()-1);
    }
    auto layer=[&]()->const Layer&{return project.layers.at(layerBox->currentData().toInt());};
    auto* only=new QCheckBox;only->setObjectName("fieldSelection");form->addRow({},only);
    auto* field=selector("sourceField");
    auto* group=selector("groupField");
    auto* trim=new QCheckBox("忽略首尾空格");auto* fold=new QCheckBox("忽略字母大小写");
    auto* hub=panel();auto* controls=row(hub,0,6);
    auto* name=new QLineEdit;name->setObjectName("targetField");
    auto* expr=new QLineEdit;expr->setObjectName("fieldExpression");expr->setMaxLength(256);
    auto* source=selector("lookupTable");
    auto* browse=button("打开表格…","folder");
    auto* insert=button("插入");auto* preview=grid();
    auto* alert=text({},"muted",true);
    auto* foot=row(nullptr,14,8);auto* no=button("取消");
    auto* ok=button(calc?"计算并添加":join?"核对匹配":"查看统计","check","primary");
    foot->addStretch();foot->addWidget(no);foot->addWidget(ok);
    if(calc) {
        form->addRow("新字段名",name);
        controls->addWidget(field,1);controls->addWidget(insert);
        form->addRow("插入变量",hub);
        expr->setPlaceholderText("例如  [居民数] / ($area / 1000000)");
        form->addRow("计算公式",expr);
        auto* buttons=row();buttons->addSpacing(2);
        for(const auto& snippets:QVector<QStringList>{{"面积","$area"},{"长度","$length"},{"条件","if(,,)"},{"空值替换","coalesce(,0)"},{"取整","round()"}}) {
            auto* b=button(snippets[0]);buttons->addWidget(b);
            connect(b,&QPushButton::clicked,&dialog,[expr,s=snippets[1]] {
                expr->insert(s);if(int p=int(s.indexOf('('));p>=0)expr->setCursorPosition(expr->cursorPosition()-int(s.size())+p+1);
                expr->setFocus();
            });
        }
        buttons->addStretch();body->addLayout(buttons);
        preview->setColumnCount(3);preview->setHorizontalHeaderLabels({"原始行","首列属性","计算结果"});
        preview->setMinimumHeight(143);preview->setColumnWidth(0,75);preview->setColumnWidth(1,192);
        body->addWidget(preview,1);
        for(auto* w:QList<QWidget*>{group,trim,fold,source,browse})w->setParent(&dialog),w->hide();
    } else {
        form->addRow(join?"匹配字段":"数值字段",field);
        if(join) {
            source->addItem("请选择表格或其他图层",-2);
            for(int i=0;i<project.layers.size();++i)if(usable(project.layers.at(i)))source->addItem(project.layers.at(i).name,i);
            controls->addWidget(source,1);controls->addWidget(browse);
            form->addRow("连接表",hub);
            form->addRow("对应字段",group);
            name->setText("表_");name->setMaxLength(40);form->addRow("新列前缀",name);
            auto* options=panel();auto* line=row(options);line->addWidget(trim);line->addWidget(fold);line->addStretch();form->addRow("匹配选项",options);
        } else {
            form->addRow("分组字段",group);
            form->addRow({},trim);
            for(auto* w:QList<QWidget*>{fold,hub,source,browse,name})w->setParent(&dialog),w->hide();
        }
        for(auto* w:QList<QWidget*>{expr,insert,preview})w->setParent(&dialog),w->hide();
    }
    body->addWidget(alert);body->addWidget(text(tool.note,"muted",true));
    if(!calc)body->addStretch();
    scroll->setWidget(content);root->addWidget(scroll,1);root->addWidget(divider());root->addLayout(foot);


    Layer external;
    bool infer=false;
    auto tableData=[&]()->const VectorData&{
        int i=source->currentData().toInt();
        return i>=0?project.layers.at(i).data:external.data;
    };
    auto lookup=[&] {
        if(!join)return;
        group->clear();
        if(source->currentData().toInt()<-1){ok->setEnabled(false);alert->setText("支持 CSV、TSV、XLSX、ODS 和已打开的矢量图层。");return;}
        auto& tableDataRef=tableData();
        for(int i=0;i<tableDataRef.fields.size();++i) {
            group->addItem(tableDataRef.fields.at(i).name,i);
            if(group->itemText(i)==field->currentText())group->setCurrentIndex(i);
        }
        ok->setEnabled(field->currentIndex()>=0&&group->currentIndex()>=0);
        alert->setText(QString("连接表有 %1 条记录，%2 列。匹配前请确认编号格式，例如 001 和 1 默认不同。")
            .arg(tableDataRef.features.size()).arg(tableDataRef.fields.size()));
    };
    auto computePreview=[&] {
        if(!calc)return;
        const auto& input=layer();
        VectorData temp;temp.crs=input.data.crs;temp.fields=input.data.fields;temp.geometryType=input.data.geometryType;
        QVector<int> chosen;
        for(int i=0;i<input.data.features.size()&&chosen.size()<5;++i) {
            if(only->isChecked()&&!input.selected.contains(i))continue;
            temp.features.append(input.data.features.at(i));chosen<<i;
        }
        preview->setRowCount(0);ok->setEnabled(false);
        try {
            auto r=calculateField(temp,name->text(),expr->text());
            preview->setRowCount(int(chosen.size()));
            for(int i=0;i<chosen.size();++i) {
                auto& attrs=r.data.features.at(i).values;
                rowValues(preview,i,{chosen[i]+1,temp.fields.isEmpty()?QVariant():attrs.first(),attrs.last()});
            }
            alert->setText(QString("预览前 %1 条    有效 %2    缺失输入 %3    未定义 %4").arg(chosen.size())
                .arg(r.computed).arg(r.missing).arg(r.undefined));
            ok->setEnabled(true);
        }catch(const std::exception& ex){alert->setText(QString::fromUtf8(ex.what()).left(160));}
    };
    auto reset=[&] {
        const auto& input=layer();
        QSignalBlocker b(field),b2(only);
        field->clear();
        form->setRowVisible(only,!join&&!input.selected.isEmpty());
        only->setText(QString("仅计算已选的 %1 条记录").arg(input.selected.size()));
        only->setChecked(!join&&!input.selected.isEmpty());
        if(!calc&&!join){group->clear();group->addItem("全部记录合为一组",-1);}
        for(int i=0;i<input.data.fields.size();++i) {
            const auto& f=input.data.fields.at(i);
            if(join||numberField(f.type))field->addItem(f.name,calc?QVariant(fieldToken(f.name)):QVariant(i));
            if(!calc&&!join)group->addItem(f.name,i);
        }
        if(calc) {
            QSignalBlocker blockName(name),blockExpression(expr);
            field->addItem("椭球面积（平方米）","$area");field->addItem("长度或周长（米）","$length");
            if(wkbFlatten(input.data.geometryType)==wkbPoint) {
                field->addItem("图层坐标 X","$x");field->addItem("图层坐标 Y","$y");
            }
            if(field->findText("居民数")>=0 && wkbFlatten(input.data.geometryType)==wkbPolygon) {
                name->setText(uniqueField(input.data.fields,"人口密度_人每平方千米"));expr->setText("[居民数] / ($area / 1000000)");
            }else if(field->findText("日客流")>=0) {
                name->setText(uniqueField(input.data.fields,"周客流估计"));expr->setText("[日客流] * 7");
            }else {
                name->setText(uniqueField(input.data.fields,"新数值"));
                expr->setText(field->currentData().toString());
            }
            computePreview();
        } else if(join)lookup();
        else {
            ok->setEnabled(field->count()>0);
            alert->setText(field->count()?"可导出记录数、有效数、合计、平均值、中位数、极值和总体标准差。":"这个图层没有数值列。请换一个图层，或先用字段计算器添加数值。");
        }
    };
    connect(layerBox,&QComboBox::currentIndexChanged,&dialog,reset);
    connect(source,&QComboBox::currentIndexChanged,&dialog,lookup);
    connect(field,&QComboBox::currentIndexChanged,&dialog,lookup);
    connect(insert,&QPushButton::clicked,&dialog,[&]{expr->insert(field->currentData().toString());expr->setFocus();});
    connect(browse,&QPushButton::clicked,&dialog,[&]{
        guard(&dialog,[&]{
            auto file=QFileDialog::getOpenFileName(&dialog,"打开连接表",{},"数据表 (*.csv *.tsv *.xlsx *.ods)");
            if(file.isEmpty())return;
            bool autoNumbers=false;
            auto input=importTable(&dialog,project,file,&autoNumbers);
            external=std::move(input);infer=autoNumbers;
            int idx=source->findData(-1);
            if(idx<0){idx=source->count();source->addItem(external.name,-1);}
            else source->setItemText(idx,external.name);
            source->setCurrentIndex(idx);lookup();
        });
    });
    QTimer debounce;debounce.setInterval(160);debounce.setSingleShot(true);
    connect(&debounce,&QTimer::timeout,&dialog,computePreview);
    for(auto* e:{name,expr})connect(e,&QLineEdit::textChanged,&dialog,[&] {if(calc){ok->setEnabled(false);debounce.start();}});
    connect(only,&QCheckBox::toggled,&dialog,computePreview);
    connect(no,&QPushButton::clicked,&dialog,&QDialog::reject);
    int changed=-1;
    QString description,log;
    VectorData output;
    connect(ok,&QPushButton::clicked,&dialog,[&]{
        guard(&dialog,[&]{
            const auto& input=layer();
            auto selection=only->isChecked()?input.selected:QSet<int>{};
            if(calc) {
                CalculatedField result;
                auto col=name->text().trimmed(),formula=expr->text();
                if(!tryTask(&dialog,tool.name,[&]{result=calculateField(input.data,col,formula,selection);}))return;
                description=QString("「%1」已计算 %2 条，缺失输入 %3 条，未定义 %4 条。").arg(col).arg(result.computed).arg(result.missing).arg(result.undefined);
                if(result.missing+result.undefined && !confirm(&dialog,"部分结果为空",description+
                    "\n空值、除以零或超出定义域的项将留空。是否添加这一列？","添加新列"))return;
                log=col+" = "+formula;
                output=std::move(result.data);
            } else if(join) {
                auto right=tableData();
                MatchOptions opt{field->currentData().toInt(),group->currentData().toInt(),trim->isChecked(),fold->isChecked(),name->text()};
                bool inferNow=infer&&source->currentData().toInt()==-1;
                MatchResult r;
                if(!tryTask(&dialog,tool.name,[&]{
                    if(inferNow)inferTableNumbers(right,opt.right);
                    r=matchFields(input.data,right,opt);
                }))return;
                description=QString("匹配 %1 / %2 条（%3%），%4 条未匹配。").arg(r.matched).arg(input.data.features.size())
                    .arg(100.*r.matched/input.data.features.size(),0,'f',1).arg(r.missing);
                QString report=description+QString("\n新增 %1 列，连接表有 %2 条记录未用到。").arg(right.fields.size()-1).arg(r.unused);
                if(r.extraSpaces)report+=QString("\n%1 个匹配值带有首尾空格。").arg(r.extraSpaces);
                if(!r.examples.isEmpty())report+="\n未匹配的值包括  "+r.examples.join("、");
                if(!r.matched){warn(&dialog,report+"\n请检查对应字段、首尾空格和编号格式。","没有匹配项");return;}
                if(!confirm(&dialog,"核对连接结果",report+"\n将保留全部输入要素，未匹配的新字段留空。","添加连接字段"))return;
                log=field->currentText()+" → "+source->currentText()+" / "+group->currentText();
                output=std::move(r.data);
            } else {
                Summary r;int col=field->currentData().toInt(),category=group->currentData().toInt();bool clean=trim->isChecked();
                if(tryTask(&dialog,tool.name,[&]{r=summarize(input.data,col,category,selection,clean);}))showGroups(&dialog,r);
                return;
            }
            changed=layerBox->currentData().toInt();
            dialog.accept();
        });
    });
    reset();
    const auto size=dialog.screen()->availableGeometry().size();
    dialog.resize(std::min(614,size.width()-64),std::min(calc?653:join?483:403,size.height()-80));
    if(dialog.exec()!=QDialog::Accepted||changed<0)return;
    auto next=project;
    auto& l=next.layers[changed];next.active=l.id;
    l.data=std::move(output);l.embedded=true;
    next.history<<QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss")+"   "+tool.name+"\n"+l.name+"   "+log+"\n"+description;
    if(next.history.size()>200)next.history.removeFirst();
    commit(std::move(next),tool.name);tableToggle(true);table->showLastColumn();
    notify(description+"\n新列随工程保存，可按 Ctrl+Z 撤销。",6000);
}
} // namespace mygis

