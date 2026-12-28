#include "ui/dialogs.h"
#include "ui/tool_dialog.h"
#include "ui/widgets.h"
#include "ui/jobs.h"
#include "core/context.h"
#include "core/table.h"
#include "core/project.h"
#include "core/geo.h"
#include "core/vector_io.h"
#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QScreen>
#include <QTableWidget>

namespace mygis {
Layer importTable(QWidget* host,const Project& project,const QString& file,bool* matchInfer) {
    const bool lookup=matchInfer!=nullptr;
    auto ext=QFileInfo(file).suffix().toLower();
    bool workbook=ext=="xlsx"||ext=="ods";
    QDialog dialog(host);
    const QString title=lookup?"读取连接表":"表格定位";
    dialog.setWindowTitle(title+" · MYGIS");
    auto* layout=column(&dialog,18,11);
    auto* head=row();
    head->addWidget(glyph("table","#087a6d",22));head->addWidget(text(title,"title"));head->addStretch();
    head->addWidget(text(dialog.fontMetrics().elidedText(QFileInfo(file).fileName(),Qt::ElideMiddle,350),"muted"));
    layout->addLayout(head);
    auto* line=row();layout->addLayout(line);
    auto* sheet=new QComboBox;sheet->setObjectName("tableSheet");
    auto* encoding=new QComboBox;auto* delimiter=new QComboBox;
    line->addWidget(sheet,1);sheet->setVisible(workbook);
    line->addWidget(encoding,1);encoding->setVisible(!workbook);
    line->addWidget(delimiter,1);delimiter->setVisible(!workbook);
    if(workbook) {
        QStringList sheets;
        runTask(host,"读取工作表",[&]{sheets=vectorLayers(file);});
        sheet->addItems(sheets);
    }else {
        encoding->addItems({"UTF-8","GB18030","UTF-16","BIG5","CP1252"});
        encoding->setCurrentText(detectEncoding(file));
        for(const auto& opt:QVector<QStringList>{{"自动分隔","AUTO"},{"逗号","COMMA"},
             {"制表符","TAB"},{"分号","SEMICOLON"},{"空格","SPACE"},{"竖线","PIPE"}})
            delimiter->addItem(opt[0],opt[1]);
        if(ext=="tsv")choose(delimiter,"TAB");
    }
    auto* header=new QCheckBox("首行是字段名");header->setChecked(true);line->addWidget(header);
    auto* preview=new QTableWidget;preview->setObjectName("previewRows");
    preview->setEditTriggers(QAbstractItemView::NoEditTriggers);preview->setAlternatingRowColors(true);
    preview->setSelectionBehavior(QAbstractItemView::SelectColumns);preview->setMinimumHeight(116);
    preview->verticalHeader()->setDefaultSectionSize(27);preview->setShowGrid(false);
    preview->horizontalHeader()->setDefaultSectionSize(125);
    preview->horizontalHeader()->setStretchLastSection(true);layout->addWidget(preview,1);
    auto* note=text({},"muted",true);layout->addWidget(note);
    auto* form=new QFormLayout;form->setVerticalSpacing(9);form->setHorizontalSpacing(14);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);layout->addLayout(form);
    auto* mode=new QComboBox;mode->addItems({"两列坐标生成点","读取一列 WKT 几何"});form->addRow("定位方式",mode);
    auto fieldBox=[](QString id){
        auto* c=new QComboBox;c->setObjectName(id);
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(6);return c;
    };
    auto* x=fieldBox("xColumn");auto* y=fieldBox("yColumn");auto* wkt=fieldBox("wktColumn");
    auto* coord=panel();auto* pair=row(coord,0,8);pair->addWidget(text("经度 / X"));pair->addWidget(x,1);
    pair->addWidget(text("纬度 / Y"));pair->addWidget(y,1);
    form->addRow("坐标列",coord);form->addRow("几何列",wkt);
    auto* crs=spatialReferences(project);
    QString originalCrs,originalLabel;
    auto* reference=withReferenceSearch(crs);
    form->addRow("原始坐标系",reference);
    if(lookup) {form->setRowVisible(mode,false);form->setRowVisible(reference,false);}
    const QFileInfo input(file);
    const bool declared=ext=="csv"&&!lookup&&input.dir().exists(input.completeBaseName()+".csvt");
    auto* numbers=new QCheckBox(declared?"使用配套 .csvt 中的字段类型，保留文本编号":"自动识别数值列，保留带前导零的编号");
    numbers->setChecked(true);
    form->addRow({},numbers);
    layout->addWidget(text(lookup?"连接表不需要坐标列。请核对标题行、编码和编号格式。匹配字段会按原始文本读取。":"请按数据说明确认坐标系。未能定位的记录保留在属性表。导入的副本随工程保存，原表不会被改写。","muted",true));
    auto* foot=row();foot->addStretch();auto* no=button("取消");auto* ok=button(lookup?"用作连接表":"添加到地图","plus","primary");
    foot->addWidget(no);foot->addWidget(ok);layout->addLayout(foot);
    auto formatChanged=[&]{form->setRowVisible(coord,!lookup&&mode->currentIndex()==0);form->setRowVisible(wkt,!lookup&&mode->currentIndex()!=0);};
    QObject::connect(mode,&QComboBox::currentIndexChanged,&dialog,formatChanged);
    auto settings=[&]{return TableRead{sheet->currentText(),encoding->currentText(),delimiter->currentData().toString(),header->isChecked(),declared&&numbers->isChecked()};};
    auto update=[&] {
        preview->clear();preview->setRowCount(0);ok->setEnabled(false);
        for(auto* target:{x,y,wkt})target->clear();
        try {
            auto opts=settings();VectorData rows;
            runTask(&dialog,"预览前 12 条记录",[&]{rows=tableRows(file,opts,12);});
            auto map=suggestedMapping(rows);
            if(!lookup&&!map.crs.isEmpty()&&originalCrs.isEmpty()){
                originalCrs=map.crs;
                originalLabel="数据自带  ·  "+crsId(originalCrs)+"  "+crsName(originalCrs);
                crs->insertItem(0,originalLabel,"source");crs->setCurrentIndex(0);
                crs->setEditText(originalLabel);
                crs->lineEdit()->setCursorPosition(0);
            }
            QStringList labels;
            for(int i=0;i<rows.fields.size();++i) {
                const auto& name=rows.fields[i].name;labels<<name;
                for(auto* target:{x,y,wkt})target->addItem(name,i);
            }
            preview->setColumnCount(int(labels.size()));preview->setHorizontalHeaderLabels(labels);
            preview->setRowCount(int(rows.features.size()));
            for(int r=0;r<rows.features.size();++r)for(int c=0;c<labels.size();++c) {
                auto cell=rows.features[r].values[c].toString();
                auto* item=new QTableWidgetItem(cell.left(96));item->setToolTip(cell.left(512));preview->setItem(r,c,item);
            }
            mode->setCurrentIndex(map.wkt>=0);formatChanged();
            x->setCurrentIndex(map.x);y->setCurrentIndex(map.y);wkt->setCurrentIndex(map.wkt);
            for(auto* input:{x,y,wkt})input->setPlaceholderText("请选择字段");
            note->setText(QString("预览 %1 条记录，%2 列。%3").arg(rows.features.size()).arg(labels.size())
                .arg(lookup?QString():map.wkt>=0|| (map.x>=0&&map.y>=0)?"已按字段名匹配，请核对下方设置。":"请选择坐标列或 WKT 列。"));
            ok->setEnabled(!rows.features.isEmpty());
        }catch(const Cancelled&){note->setText("已取消读取。");}
        catch(const std::exception& ex){note->setText(QString::fromUtf8(ex.what()).left(210));}
    };
    for(auto* c:{sheet,encoding,delimiter})QObject::connect(c,&QComboBox::currentIndexChanged,&dialog,update);
    QObject::connect(header,&QCheckBox::toggled,&dialog,update);
    QObject::connect(no,&QPushButton::clicked,&dialog,&QDialog::reject);
    Layer layer;
    QObject::connect(ok,&QPushButton::clicked,&dialog,[&] {
        guard(&dialog,[&]{
            TableMapping mapping;mapping.inferNumbers=!declared&&numbers->isChecked();
            if(mode->currentIndex()==1)mapping.wkt=wkt->currentIndex();
            else {mapping.x=x->currentIndex();mapping.y=y->currentIndex();}
            if(!lookup)mapping.crs=!originalCrs.isEmpty()&&crs->currentText()==originalLabel?originalCrs:targetReference(crs);
            auto opts=settings();
            if(!tryTask(&dialog,lookup?"读取连接表":"定位表格记录",[&] {
                layer.data=tableRows(file,opts);
                if(!lookup)layer.data=locateRows(std::move(layer.data),mapping);
                else *matchInfer=mapping.inferNumbers;
            }))return;
            layer.name=QFileInfo(file).completeBaseName()+(workbook?" · "+opts.sheet:"");
            layer.embedded=true;
            if(!lookup)checkCompatible(project,layer);
            dialog.accept();
        });
    });
    update();
    dialog.resize(698,std::min(635,dialog.screen()->availableGeometry().height()-90));
    if(!dialog.exec())throw Cancelled();
    return layer;
}
} // namespace mygis
