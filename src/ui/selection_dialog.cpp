#include "ui/window.h"
#include "ui/attributes.h"
#include "ui/widgets.h"
#include "ui/jobs.h"
#include "analysis/selection.h"
#include "analysis/operation.h"
#include "core/project.h"
#include <algorithm>
#include "core/context.h"
#include "core/geo.h"
#include <QCheckBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QTableWidget>
#include <QHeaderView>

namespace mygis {
namespace {
QComboBox* picker(const QString& name,int width=8){
    auto* c=new QComboBox;c->setObjectName(name);
    c->setMinimumContentsLength(width);c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    c->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    return c;
}

struct Term {
    QWidget* panel;
    QComboBox *field,*op,*value;
    Criterion read()const{
        return {field->currentIndex(),Comparison(op->currentIndex()),value->currentText()};
    }
};

class SelectionDialog final:public QDialog {
    const Project& project;
    const Layer& layer;
    RowScope visible;
    QCheckBox *scope=nullptr,*onlyOther=nullptr;
    QTabWidget* tabs=new QTabWidget;
    QComboBox *logic=picker("matchLogic"),*mode=picker("selectionMode",9);
    QComboBox *other=picker("referenceLayer"),*relation=picker("spatialRelation");
    QDoubleSpinBox* radius=new QDoubleSpinBox;
    QVector<Term> terms;
    QVBoxLayout* form=nullptr;
    QScrollArea* scroll=nullptr;
    QPushButton* apply=button("应用选择","check","primary");
    QLabel* summary=text({},"label",true);
    QTableWidget* preview=new QTableWidget;
    std::optional<QSet<int>> hits;
    QSet<int> result;

    void invalidate(){
        hits.reset();result.clear();
        apply->setEnabled(false);
        preview->setRowCount(0);
        summary->setText("点击「预览匹配」核对结果，再应用到地图。");
    }
    void fieldChanged(Term t){
        QSignalBlocker block(t.value);
        auto col=t.field->currentIndex();
        t.value->clear();
        if(col<0||col>=layer.data.fields.size())return;
        const auto type=layer.data.fields.at(col).type;
        const auto n=qMin<qsizetype>(layer.data.features.size(),5000);
        QSet<QString> examples;
        for(int i=0;i<n&&examples.size()<100;++i){
            auto v=layer.data.features.at(i).values.value(col);
            if(v.isNull())continue;
            auto x=attributeText(v);
            if(x.isEmpty()||x.size()>256||x.contains('\n')||x.contains('\r'))continue;
            if(!examples.contains(x)){t.value->addItem(x);examples.insert(x);}
        }
        t.value->setCurrentIndex(-1);t.value->clearEditText();
        auto* box=t.value->lineEdit();
        box->setPlaceholderText(type==OFTDate?"例如 2026-01-31":type==OFTInteger64||type==OFTInteger?"填写整数":
                                type==OFTReal?"填写数字":"输入或下拉选值");
        t.value->setToolTip("下拉显示前 5,000 行中最多 100 个不同样例，也可以自行输入。");
        t.op->setCurrentIndex(type==OFTString?int(Comparison::Contains):int(Comparison::Equal));
        invalidate();
    }
    void appendTerm(){
        Term t{panel(),picker("conditionField"),picker("conditionOp"),picker("conditionValue")};
        auto* line=row(t.panel,0,8);
        for(const auto& f:layer.data.fields)t.field->addItem(f.name);
        for(int i=0;i<=int(Comparison::NotBlank);++i)t.op->addItem(comparisonName(Comparison(i)));
        t.value->setEditable(true);t.value->setInsertPolicy(QComboBox::NoInsert);
        t.value->setCompleter(nullptr);
        line->addWidget(t.field,4);line->addWidget(t.op,3);line->addWidget(t.value,5);
        auto* remove=tool("remove",{},"移除此条件");line->addWidget(remove);
        form->insertWidget(form->count()-1,t.panel);
        terms<<t;
        connect(t.field,&QComboBox::currentIndexChanged,this,[this,t]{fieldChanged(t);});
        connect(t.op,&QComboBox::currentIndexChanged,this,[this,t]{
            t.value->setEnabled(needsValue(t.read().op));invalidate();
        });
        connect(t.value,&QComboBox::currentTextChanged,this,[this]{invalidate();});
        connect(remove,&QToolButton::clicked,this,[this,t]{
            if(terms.size()==1){
                t.field->setCurrentIndex(0);fieldChanged(t);return;
            }
            terms.removeIf([t](const Term& x){return x.panel==t.panel;});
            t.panel->hide();t.panel->deleteLater();invalidate();
        });
        fieldChanged(t);
        QTimer::singleShot(0,t.panel,[this,t]{scroll->ensureWidgetVisible(t.panel);});
    }
    void buildAttributes(){
        auto* tab=panel();auto* box=column(tab,12,8);
        auto* line=row();line->addWidget(text("组合方式","muted"));
        logic->addItems({"全部满足（且）","满足任意一条（或）"});
        line->addWidget(logic);line->addStretch();
        auto* add=button("添加条件","plus");line->addWidget(add);
        box->addLayout(line);
        scroll=new QScrollArea;scroll->setWidgetResizable(true);
        auto* rows=panel();form=column(rows,2,5);form->addStretch();
        scroll->setWidget(rows);scroll->setMinimumHeight(84);box->addWidget(scroll,1);
        box->addWidget(text("文字按原样匹配，区分空格，忽略大小写。「为空」指缺失值，空字符串选「空文本」。小数建议用两个条件设置范围。","muted",true));
        connect(add,&QPushButton::clicked,this,[this]{appendTerm();});
        connect(logic,&QComboBox::currentIndexChanged,this,[this]{invalidate();});
        tabs->addTab(tab,"按属性选择");
        if(layer.data.fields.isEmpty())tabs->setTabEnabled(0,false);else appendTerm();
    }
    const Layer& reference()const{return requireLayer(project,other->currentData().toUuid());}
    void buildLocation(){
        auto* tab=panel();auto* body=column(tab,14,9);
        auto* grid=new QFormLayout;
        grid->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        grid->setVerticalSpacing(10);body->addLayout(grid);
        for(const auto& l:project.layers)
            if(l.id!=layer.id&&!l.raster&&!l.data.crs.isEmpty()&&!l.data.features.isEmpty())
                other->addItem(l.name+"  ·  "+layerSummary(l),l.id);
        grid->addRow("参照图层",other);
        onlyOther=new QCheckBox;onlyOther->setObjectName("selectedReference");
        grid->addRow({},onlyOther);
        for(const auto& pair:QVector<QPair<QString,QString>>{
            {"相交，包含边界接触","select"},{"位于某个参照要素内","within"},{"包含至少一个参照要素","contains"},
            {"仅边界接触","touches"},{"穿越","crosses"},{"部分重叠","overlaps"},{"与所有参照要素都不相交","disjoint"},
            {"到最近参照要素的距离不超过","nearby"},{"到最近参照要素的距离大于","farther"}})
            relation->addItem(pair.first,pair.second);
        grid->addRow("选出当前层中",relation);
        radius->setObjectName("conditionMetres");radius->setRange(0.,10000000.);radius->setDecimals(3);
        radius->setValue(500);radius->setSuffix(" 米");grid->addRow("距离",radius);
        auto setRelation=[this,grid]{
            auto id=relation->currentData().toString();
            grid->setRowVisible(radius,id=="nearby"||id=="farther");invalidate();
        };
        auto setReference=[this,grid]{
            if(other->count()==0)return;
            const auto& selected=reference().selected;
            onlyOther->setText(QString("仅用参照图层中已选的 %1 条").arg(selected.size()));
            grid->setRowVisible(onlyOther,!selected.isEmpty());onlyOther->setChecked(false);invalidate();
        };
        connect(other,&QComboBox::currentIndexChanged,this,setReference);
        connect(onlyOther,&QCheckBox::toggled,this,[this]{invalidate();});
        connect(relation,&QComboBox::currentIndexChanged,this,setRelation);
        connect(radius,&QDoubleSpinBox::valueChanged,this,[this]{invalidate();});
        setReference();setRelation();body->addStretch();
        body->addWidget(text("空间关系按单个参照要素判断，缺少几何的记录会跳过。距离按局部投影上的最短直线距离计算。","muted",true));
        tabs->addTab(tab,"按空间位置选择");
        if(other->count()==0||layer.data.crs.isEmpty()){
            tabs->setTabEnabled(1,false);tabs->setTabToolTip(1,"请添加另一个带坐标系的矢量图层，并确认原图层坐标系。");
        }
    }
    void updateResult(){
        if(!hits)return;
        result=combineSelection(layer.selected,*hits,SelectionMode(mode->currentIndex()));
        int hidden=0;
        if(visible)for(auto i:result)hidden+=!visible->contains(i);
        summary->setText(QString("符合 %1 条　·　当前已选 %2 条　→　应用后选中 %3 条")
            .arg(hits->size()).arg(layer.selected.size()).arg(result.size())+
            (hidden?QString("　其中 %1 条被当前表格筛选隐藏").arg(hidden):QString()));
        preview->setRowCount(0);
        QVector<int> columns;
        if(!tabs->currentIndex())for(const auto& term:terms){
            const int index=term.field->currentIndex();
            if(index>=0&&!columns.contains(index))columns<<index;
        }
        for(int c=0;c<layer.data.fields.size()&&columns.size()<12;++c)if(!columns.contains(c))columns<<c;
        QStringList header{"序号","符合条件"};
        for(int c:columns)header<<layer.data.fields.at(c).name;
        preview->setColumnCount(header.size());preview->setHorizontalHeaderLabels(header);
        preview->setColumnWidth(0,70);preview->setColumnWidth(1,87);
        for(int i=0;i<layer.data.features.size()&&preview->rowCount()<25;++i){
            if(!result.contains(i))continue;
            int r=preview->rowCount();
            preview->insertRow(r);
            preview->setItem(r,0,new QTableWidgetItem(QString::number(i+1)));
            preview->setItem(r,1,new QTableWidgetItem(hits->contains(i)?"是":"否"));
            int col=2;
            for(int c:columns){
                auto value=layer.data.features.at(i).values.value(c);
                auto item=new QTableWidgetItem(value.isNull()?"（空值）":attributeText(value));
                item->setToolTip(item->text());preview->setItem(r,col++,item);
            }
        }
        apply->setText(!layer.selected.isEmpty()&&result.isEmpty()?"清空当前选择":"应用选择");
        apply->setEnabled(true);
    }
    void calculate(){
        invalidate();
        RowScope limit;
        if(scope&&scope->isChecked())limit=visible;
        QSet<int> matched;
        if(tabs->currentIndex()==0){
            QVector<Criterion> conditions;
            for(const auto& term:terms){
                auto c=term.read();
                try{
                    RowPredicate validate(layer.data.fields,c);
                }catch(const std::exception& e){
                    summary->setText(QString("第 %1 个条件　").arg(conditions.size()+1)+QString::fromUtf8(e.what()));
                    scroll->ensureWidgetVisible(term.panel);term.value->setFocus();return;
                }
                conditions<<c;
            }
            bool all=logic->currentIndex()==0;
            auto scan=[&]{matched=filterByAttributes(layer.data,conditions,all,limit);};
            if(layer.data.features.size()<20000&&conditions.size()<10)scan();
            else if(!tryTask(this,"筛选记录",scan))return;
        }else{
            const auto& source=reference();
            bool onlySelected=onlyOther->isChecked();
            auto predicate=relation->currentData().toString();
            const auto distance=radius->value();
            if(!tryTask(this,"按空间关系选择",[&]{
                auto subsetData=onlySelected?subset(source.data,source.selected):source.data;
                matched=filterByLocation(layer.data,subsetData,predicate,distance,limit);
            }))return;
        }
        hits=std::move(matched);updateResult();
    }
public:
    SelectionDialog(MainWindow* host,const Project& scene,const Layer& active,RowScope restricted,bool spatial)
        :QDialog(host),project(scene),layer(active),visible(std::move(restricted)){
        setWindowTitle("条件选择 · MYGIS");
        auto* layout=column(this,18,11);auto* head=row();
        head->addWidget(glyph("select","#087a6d",23));head->addWidget(text("条件选择","title"));
        head->addStretch();auto* caption=text({},"label");
        caption->setText(caption->fontMetrics().elidedText(active.name,Qt::ElideMiddle,260));
        caption->setToolTip(active.name);head->addWidget(caption);
        head->addWidget(text(QString("%1 条").arg(layer.data.features.size()),"notice"));layout->addLayout(head);
        if(visible){
            scope=new QCheckBox(QString("仅匹配属性表当前显示的 %1 行（取消勾选可在全部数据中查找）").arg(visible->size()));
            scope->setObjectName("visibleOnly");scope->setChecked(true);
            connect(scope,&QCheckBox::toggled,this,[this]{invalidate();});layout->addWidget(scope);
        }
        tabs->setObjectName("queryKind");buildAttributes();buildLocation();
        if(!tabs->isTabEnabled(1)&&!tabs->isTabEnabled(0))problem("此图层缺少属性字段，空间选择还需要另一个有坐标系的矢量图层。");
        if(spatial&&!tabs->isTabEnabled(1))problem("空间选择需要两个带坐标系的矢量图层。请添加参照图层或检查坐标系。");
        if(spatial||!tabs->isTabEnabled(0))tabs->setCurrentIndex(1);
        connect(tabs,&QTabWidget::currentChanged,this,[this]{invalidate();});
        layout->addWidget(tabs,3);
        auto* options=row();options->addWidget(text("选择方式","label"));
        mode->addItems({"替换当前选择","加入当前选择","从当前选择中减去","与当前选择取交集"});
        if(layer.selected.isEmpty())for(int i:{2,3})static_cast<QStandardItemModel*>(mode->model())->item(i)->setEnabled(false);
        options->addWidget(mode);options->addStretch();options->addWidget(text("下方预览最终选择的前 25 行","muted"));
        auto* evaluate=button("预览匹配","search");
        options->addWidget(evaluate);layout->addLayout(options);
        summary->setObjectName("querySummary");layout->addWidget(summary);
        preview->setObjectName("selectionPreview");preview->setEditTriggers(QAbstractItemView::NoEditTriggers);
        preview->setSelectionBehavior(QAbstractItemView::SelectRows);
        preview->verticalHeader()->hide();preview->horizontalHeader()->setDefaultSectionSize(127);
        preview->setMinimumHeight(75);layout->addWidget(preview,2);
        auto* foot=row();foot->addWidget(text("只更新选择，源数据保持不变。","muted",true));
        foot->addStretch();auto* cancel=button("取消");foot->addWidget(cancel);foot->addWidget(apply);
        layout->addLayout(foot);
        connect(mode,&QComboBox::currentIndexChanged,this,[this]{updateResult();});
        connect(evaluate,&QPushButton::clicked,this,[this]{guard(this,[this]{calculate();});});
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(apply,&QPushButton::clicked,this,[this]{if(hits)accept();});
        invalidate();
        resize(QSize(790,650).boundedTo(screen()->availableGeometry().size()-QSize(65,74)));
    }
    QVector<int> selectedRows()const{return {result.cbegin(),result.cend()};}
};
}
void MainWindow::selectByCondition(bool spatial){
    auto* l=active();
    if(!l||l->raster){notify("请先在图层列表选中一个矢量图层或表格。");return;}
    SelectionDialog dialog(this,project,*l,table->restrictedRows(l->id),spatial);
    if(dialog.exec()!=QDialog::Accepted)return;
    auto rows=dialog.selectedRows();
    const bool hasMap=std::any_of(rows.cbegin(),rows.cend(),[l](int i){return bool(l->data.features.at(i).geom);});
    select(l->id,rows);
    if(!hasMap&&!rows.isEmpty())tableToggle(true);
    notify(QString("已选中 %1 条。").arg(rows.size())+(hasMap?"Ctrl+J 定位，Ctrl+E 导出。":""));
}
}
