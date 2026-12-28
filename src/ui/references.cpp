#include "ui/tool_dialog.h"
#include "ui/widgets.h"
#include "ui/jobs.h"
#include "ui/window.h"
#include "core/context.h"
#include "core/geo.h"
#include "core/references.h"
#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QScreen>
#include <QTableWidget>
#include <QTimer>
#include <cmath>

namespace mygis {
namespace {
QString displayName(const ReferenceEntry& row) {
    if(row.name.contains("Gauss-Kruger") && (row.name.startsWith("CGCS2000") ||
           row.name.startsWith("Beijing") || row.name.startsWith("Xian"))) {
        QString family=row.name.startsWith("CGCS2000")?"CGCS2000":row.name.startsWith("Beijing")?"北京 1954":"西安 1980";
        auto band=row.name.contains("3-degree")?"三度带":"六度带";
        QString kind=row.name.contains(" CM ")?QString("%1 · 无带号").arg(row.name.section(' ',-1)):
                     QString("第 %1 带 · 含带号").arg(row.name.section(' ',-1));
        return family+" "+band+" "+kind;
    }
    return row.aliases.isEmpty()||row.projected?row.name:row.aliases;
}
}
void setReferenceCode(QComboBox* box,QString code) {
    if(code.startsWith("EPSG:",Qt::CaseInsensitive))code.remove(0,5);
    parseCrs(code,true);
    if(box->findData(code)<0) {
        QString caption=crsName(code);
        for(const auto& entry:referenceCatalog())if(entry.code==code){caption=displayName(entry);break;}
        box->addItem("EPSG:"+code+"  ·  "+caption,code);
    }
    choose(box,code);
    box->setEditText(box->itemText(box->currentIndex()));
    if(auto* input=box->lineEdit())input->setCursorPosition(0);
}

namespace {
void browse(QComboBox* box) {
    const auto& records=referenceCatalog();
    QDialog dialog(box->window());dialog.setWindowTitle("查找坐标系 · MYGIS");
    auto* body=column(&dialog,18,10);
    auto* heading=row();heading->addWidget(glyph("globe","#13887c",22));
    heading->addWidget(text("查找坐标系","title"));heading->addStretch();
    auto* count=text({},"muted");heading->addWidget(count);body->addLayout(heading);
    auto* filters=row();auto* query=new QLineEdit;
    query->setClearButtonEnabled(true);query->setPlaceholderText("名称、分带、EPSG 编号，例如 三度带 114 或 UTM 50N");
    query->setObjectName("referenceSearch");
    auto* category=new QComboBox;category->addItems({"全部类型","地理坐标系","投影坐标系"});
    filters->addWidget(query,1);filters->addWidget(category);body->addLayout(filters);
    auto* presets=row();
    for(auto choice:{"常用","CGCS2000","三度带","北京 1954","西安 1980","UTM"}) {
        auto* btn=button(choice);btn->setAutoDefault(false);presets->addWidget(btn);
        QObject::connect(btn,&QPushButton::clicked,&dialog,[query,choice]{query->setText(QString(choice)=="常用"?"":choice);query->setFocus();});
    }
    presets->addStretch();body->addLayout(presets);
    auto* table=new QTableWidget(0,3);table->setObjectName("referenceList");
    table->setHorizontalHeaderLabels({"EPSG","类型","坐标系名称"});
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(34);
    table->setShowGrid(false);table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(0,78);table->setColumnWidth(1,72);body->addWidget(table,1);
    auto* description=text({},"label",true);description->setMinimumHeight(34);body->addWidget(description);
    auto* area=text({},"muted",true);area->setMinimumHeight(52);body->addWidget(area);
    auto footer=row();footer->addWidget(text("离线查询  ·  经度 / 东向 X 在前","muted"));footer->addStretch();
    auto* cancel=button("取消");auto* accept=button("选用坐标系","globe","primary");
    footer->addWidget(cancel);footer->addWidget(accept);body->addLayout(footer);
    QVector<int> matches;
    auto update=[&]{
        int i=table->currentRow();bool ok=i>=0&&i<matches.size();
        accept->setEnabled(ok);
        if(!ok){description->setText("没有匹配项，请调整名称或编号。");area->clear();return;}
        auto& item=records[matches[i]];
        description->setText(item.name+"\n"+(item.aliases.isEmpty()?QString("EPSG:%1").arg(item.code):item.aliases));
        QString coverage;
        if(item.hasBounds)coverage=QString("经度 %1° 至 %2°，纬度 %3° 至 %4°。")
            .arg(item.west).arg(item.east).arg(item.south).arg(item.north);
        area->setText(coverage+"\n"+item.area.left(140)+(item.area.size()>140?"…":""));
        area->setToolTip(item.area);
    };
    auto search=[&] {
        matches=referenceSearch(query->text(),category->currentIndex());
        int shown=std::min(int(matches.size()),300);
        count->setText(QString("%1 个匹配%2").arg(matches.size()).arg(shown<matches.size()?" · 显示前 300 个":""));
        {
            QSignalBlocker block(table);
            table->clearContents();table->setRowCount(shown);
            for(int i=0;i<shown;++i) {
                auto& item=records[matches[i]];
                QString name=displayName(item);
                auto* label=new QTableWidgetItem(name);label->setToolTip(item.name+"\n"+item.aliases);
                table->setItem(i,0,new QTableWidgetItem(item.code));
                table->setItem(i,1,new QTableWidgetItem(item.projected?"投影":"地理"));
                table->setItem(i,2,label);
            }
            if(shown)table->setCurrentCell(0,0);
            table->scrollToTop();
        }
        update();
    };
    QObject::connect(table,&QTableWidget::currentCellChanged,&dialog,update);
    QObject::connect(query,&QLineEdit::textChanged,&dialog,search);
    QObject::connect(category,&QComboBox::currentIndexChanged,&dialog,search);
    QObject::connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    QObject::connect(accept,&QPushButton::clicked,&dialog,&QDialog::accept);
    QObject::connect(table,&QTableWidget::cellDoubleClicked,&dialog,&QDialog::accept);
    QObject::connect(query,&QLineEdit::returnPressed,&dialog,[&] {if(accept->isEnabled())dialog.accept();});
    search();query->setFocus();
    dialog.resize(720,std::min(650,dialog.screen()->availableGeometry().height()-70));
    if(dialog.exec() && table->currentRow()>=0)setReferenceCode(box,records[matches[table->currentRow()]].code);
}
}
QWidget* withReferenceSearch(QComboBox* box) {
    auto* widget=panel();auto* layout=row(widget);
    auto* search=button("查找","search");search->setAutoDefault(false);
    search->setToolTip("在本机 EPSG 数据库中按地区、中央经线或编号查找坐标系");
    layout->addWidget(box,1);layout->addWidget(search);
    QObject::connect(search,&QPushButton::clicked,widget,[box]{guard(box->window(),[box]{browse(box);});});
    return widget;
}


void MainWindow::coordinates() {
    QDialog dialog(this);dialog.setWindowTitle("坐标换算与定位 · MYGIS");dialog.resize(578,490);
    auto* body=column(&dialog,20,12);
    auto* head=row();head->addWidget(glyph("target","#14796d",24));head->addWidget(text("坐标换算与定位","title"));head->addStretch();
    auto* center=button("取地图中心","target");center->setEnabled(!project.crs.isEmpty()&&project.view.isValid());
    head->addWidget(center);body->addLayout(head);
    auto* form=new QFormLayout;form->setVerticalSpacing(10);form->setHorizontalSpacing(14);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);body->addLayout(form);
    auto* from=spatialReferences(project);
    auto* to=spatialReferences(project,"3857");
    from->setObjectName("inputCRS");to->setObjectName("outputCRS");
    auto* x=new QLineEdit;auto* y=new QLineEdit;x->setObjectName("inputX");y->setObjectName("inputY");
    x->setPlaceholderText("例如 114.25 或 114°15′00″E");
    y->setPlaceholderText("例如 30.50 或 30°30′00″N");
    form->addRow("输入坐标系",withReferenceSearch(from));
    form->addRow("经度 / X",x);form->addRow("纬度 / Y",y);
    auto* controls=row();auto* swap=button("反向换算","swap");auto* local=button("按位置选 WGS 84 / UTM");
    controls->addWidget(swap);controls->addWidget(local);controls->addStretch();form->addRow({},controls);
    form->addRow("目标坐标系",withReferenceSearch(to));
    body->addWidget(divider());
    auto* output=text("填写坐标后点「换算」。经纬度使用度，投影坐标使用原坐标系的线性单位。","label",true);
    output->setTextInteractionFlags(Qt::TextSelectableByMouse);output->setObjectName("coordinatesResult");
    output->setMinimumHeight(63);body->addWidget(output);
    auto* notes=text("本工具处理水平坐标。转换不同大地基准时，精度取决于本机可用的转换参数。","muted",true);
    body->addWidget(notes);
    body->addStretch();
    auto* foot=row();auto* copy=button("复制结果");auto* pin=button("定位并标点","point");
    auto* go=button("换算","play","primary");auto* done=button("关闭");
    foot->addWidget(copy);foot->addWidget(pin);foot->addStretch();foot->addWidget(done);foot->addWidget(go);
    body->addLayout(foot);
    for(auto* b:dialog.findChildren<QPushButton*>())b->setAutoDefault(false);
    go->setDefault(true);
    auto input=[&] {
        bool angular=parseCrs(targetReference(from)).IsGeographic();
        return QPointF(coordinateValue(x->text(),angular,true),coordinateValue(y->text(),angular,false));
    };
    auto put=[&](QPointF p) {
        x->setText(QString::number(p.x(),'f',10));
        y->setText(QString::number(p.y(),'f',10));
    };
    QString copied;
    auto clear=[&]{
        copy->setEnabled(false);copied.clear();output->setText("填写坐标后点「换算」。");
        notes->setText("仅换算水平坐标。转换不同大地基准时，精度取决于本机可用的转换参数。");
    };
    copy->setEnabled(false);
    connect(from,&QComboBox::currentTextChanged,&dialog,clear);connect(to,&QComboBox::currentTextChanged,&dialog,clear);
    connect(x,&QLineEdit::textChanged,&dialog,clear);connect(y,&QLineEdit::textChanged,&dialog,clear);
    auto convert=[&] {
        auto a=targetReference(from),b=targetReference(to);
        auto p=input();auto q=Transform(a,b)(p);auto sr=parseCrs(b);
        bool angular=sr.IsGeographic();
        int n=angular?9:4;
        const char* linearName=nullptr;
        auto factor=angular?0.:sr.GetLinearUnits(&linearName);
        QString unit=angular?"°":std::abs(factor-1)<1e-9?" m":" "+QString::fromUtf8(linearName);
        QString detail=angular?"\n"+sexagesimal(q.x(),true)+"     "+sexagesimal(q.y(),false):QString{};
        output->setText(QString("X    %1%3\nY    %2%3").arg(q.x(),0,'f',n).arg(q.y(),0,'f',n).arg(unit)+detail);
        auto ll=Transform(a,"4326")(p);
        QStringList outside;
        for(const auto& record:referenceCatalog()) {
            if((record.code==a||record.code==b)&&!record.covers(ll))outside<<("EPSG:"+record.code);
        }
        if(!outside.isEmpty())notes->setText("此点在 "+outside.join("、")+" 的常用范围外，请核对坐标系和分带。");
        copied=QString::number(q.x(),'f',n)+"\t"+QString::number(q.y(),'f',n);
        copy->setEnabled(true);
        return q;
    };

    connect(go,&QPushButton::clicked,&dialog,[&]{guard(&dialog,[&]{convert();});});
    connect(copy,&QPushButton::clicked,&dialog,[&]{QApplication::clipboard()->setText(copied);notes->setText("已复制两列坐标，可粘贴至表格。");});
    connect(local,&QPushButton::clicked,&dialog,[&]{guard(&dialog,[&]{
        auto ll=Transform(targetReference(from),"4326")(input());
        setReferenceCode(to,QString::number(utmFor(ll)));convert();
    });});
    connect(center,&QPushButton::clicked,&dialog,[&]{guard(&dialog,[&]{
        put(Transform(project.crs,targetReference(from))(canvas->view().center()));
        convert();
    });});
    connect(swap,&QPushButton::clicked,&dialog,[&]{guard(&dialog,[&]{
        auto q=convert();auto a=targetReference(from),b=targetReference(to);
        setReferenceCode(from,b);setReferenceCode(to,a);put(q);convert();
    });});
    connect(done,&QPushButton::clicked,&dialog,&QDialog::reject);
    connect(pin,&QPushButton::clicked,&dialog,[&]{guard(&dialog,[&]{
        if(!project.layers.isEmpty()&&project.crs.isEmpty())problem("当前地图没有坐标系，请先指定原始坐标系。");
        const auto q=convert();const auto code=targetReference(to);const auto in=targetReference(from);
        Project next=project;
        if(next.crs.isEmpty())next.crs=asWkt(parseCrs(code));
        auto xy=Transform(code,next.crs)(q);
        auto p=input();
        Layer l;l.embedded=true;l.name="坐标定位 · "+crsId(code);l.data.crs=asWkt(parseCrs(code));
        l.data.geometryType=wkbPoint;l.data.fields={{"原始坐标系",OFTString},{"原X",OFTReal},{"原Y",OFTReal},{"X",OFTReal},{"Y",OFTReal}};
        l.data.features.append({owned(new OGRPoint(q.x(),q.y())),{crsId(in),p.x(),p.y(),q.x(),q.y()},1});
        l.symbol.color=QColor("#ca395d");l.symbol.pointSize=7;
        next.active=l.id;next.layers.prepend(std::move(l));
        auto view=canvas->view();
        if(!view.isValid()||project.layers.isEmpty()) {
            auto size=1200./metersPerUnit(next.crs,xy);
            view=QRectF(0,0,size,size);
        }
        view.moveCenter(xy);next.view=view;
        commit(std::move(next),"坐标定位",-1,true);dialog.accept();
    });});
    auto defaultRef=crsId(project.crs);
    if(defaultRef.startsWith("EPSG:")&&defaultRef!="EPSG:4326")setReferenceCode(to,defaultRef);
    if(center->isEnabled()) {
        try {put(Transform(project.crs,"4326")(canvas->view().center()));convert();}
        catch(const std::exception&){clear();}
    }
    dialog.exec();
}
} // namespace mygis
