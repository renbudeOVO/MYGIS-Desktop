#include "core/vector_export.h"
#include "core/vector_io.h"
#include "core/geo.h"
#include "core/context.h"
#include "ui/dialogs.h"
#include "ui/tool_dialog.h"
#include "ui/jobs.h"
#include "ui/widgets.h"
#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QScreen>
#include <QSettings>
#include <QSignalBlocker>
#include <QTableWidget>

namespace mygis {
namespace {
QString fieldType(const Field& f) {
    switch(f.type){
    case OFTString:return "文本";
    case OFTReal:return "小数";
    case OFTInteger:return "整数";
    case OFTInteger64:return "长整数";
    case OFTBinary:return "二进制";
    case OFTDate:return "日期";
    case OFTDateTime:return "日期时间";
    case OFTTime:return "时间";
    default:return "其他";
    }
}
QTableWidgetItem* cell(const QString& name,bool toggle=false,bool checked=false) {
    auto* item=new QTableWidgetItem(name);
    item->setToolTip(name);
    item->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable|(toggle?Qt::ItemIsUserCheckable:Qt::NoItemFlags));
    if(toggle)item->setCheckState(checked?Qt::Checked:Qt::Unchecked);
    return item;
}
QString pathToWrite(QLineEdit* input,const QString& ext) {
    auto name=QDir::fromNativeSeparators(input->text().trimmed());
    if(name.isEmpty()||!QFileInfo(name).isAbsolute())problem("请选择要保存的位置。");
    if(QFileInfo(name).suffix().isEmpty())name+="."+ext;
    if(QFileInfo(name).suffix().toLower()!=ext)problem("输出格式与文件名不一致，请使用 ."+ext+" 扩展名。");
    if(QFileInfo::exists(name))problem("目标文件已经存在。请使用新的名称。");
    if(!QDir().mkpath(QFileInfo(name).absolutePath()))problem("无法创建输出目录。");
    return name;
}

class Transfer final:public QDialog {
    const Project& map;
    const Layer* layer;
    const bool package;
    QComboBox *format=nullptr,*projection=nullptr;
    QWidget* reference=nullptr;
    QCheckBox *selection=nullptr,*idColumn=nullptr,*reproject=nullptr;
    QTableWidget* table;
    QLabel *advice,*count;
    QLineEdit* file;
    QPushButton* run;
    QString suggested,oldExt;
    Layers vectors;
    bool fixedCrs()const{return extension()=="geojson"||extension()=="kml";}
    QString extension()const{
        if(package)return "gpkg";
        const auto fmt=format->currentData().toString();
        return fmt=="xy"?"csv":fmt;
    }
    void setupVector(QVBoxLayout* layout) {
        auto* form=new QFormLayout;
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setHorizontalSpacing(16);form->setVerticalSpacing(8);
        format=new QComboBox;format->setObjectName("exportFormat");
        format->addItem("GeoPackage  ·  .gpkg    推荐","gpkg");
        format->addItem("Shapefile  ·  .shp 多个配套文件","shp");
        format->addItem("GeoJSON  ·  .geojson 经纬度","geojson");
        format->addItem("CSV  ·  几何写入 WKT 列","csv");
        if(wkbFlatten(layer->data.geometryType)==wkbPoint)format->addItem("CSV  ·  点坐标写入 X、Y 列","xy");
        format->addItem("KML  ·  .kml 地标","kml");format->addItem("FlatGeobuf  ·  .fgb 空间索引","fgb");
        form->addRow("文件格式",format);
        auto* scope=row();
        selection=new QCheckBox(QString("仅导出选中的 %1 条").arg(layer->selected.size()));
        selection->setObjectName("exportSelected");selection->setChecked(!layer->selected.isEmpty());
        selection->setVisible(!layer->selected.isEmpty());
        idColumn=new QCheckBox("原要素 ID 另存为一列");idColumn->setToolTip("不保证源要素 ID 唯一。新增 source_id 列，重名时自动加序号。");
        scope->addWidget(selection);scope->addSpacing(8);scope->addWidget(idColumn);scope->addStretch();
        form->addRow("记录范围",scope);
        auto* crs=row();
        reproject=new QCheckBox("转换坐标系");reproject->setObjectName("exportReproject");
        crs->addWidget(reproject);
        projection=spatialReferences(map);projection->setObjectName("exportReference");
        reference=withReferenceSearch(projection);
        crs->addWidget(reference,1);
        form->addRow("输出坐标",crs);
        layout->addLayout(form);
        connect(selection,&QCheckBox::toggled,this,&Transfer::updateState);
        connect(idColumn,&QCheckBox::toggled,this,&Transfer::updateState);
        connect(reproject,&QCheckBox::toggled,this,&Transfer::updateState);
        connect(format,&QComboBox::currentIndexChanged,this,&Transfer::updateState);
    }
    void makeTable() {
        if(package) {
            for(const auto& l:map.layers)if(!l.raster&&!l.data.features.isEmpty())vectors<<l;
            if(vectors.isEmpty())problem("当前工程还没有非空矢量图层。");
        }
        const int n=package?int(vectors.size()):int(layer->data.fields.size());
        table=new QTableWidget(n,package?4:5);
        table->setObjectName("exportFields");
        table->setHorizontalHeaderLabels(package?QStringList{"写入图层","要素数","坐标系","数据库表名"}:
            QStringList{"源字段","类型","导出名称 · 双击修改","转文本","实际写入名称"});
        table->verticalHeader()->hide();
        table->setShowGrid(false);table->setAlternatingRowColors(true);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        auto* header=table->horizontalHeader();
        header->setSectionResizeMode(0,QHeaderView::Stretch);
        header->setSectionResizeMode(package?3:2,QHeaderView::Stretch);
        table->setColumnWidth(1,84);
        if(package)table->setColumnWidth(2,135);
        else{table->setColumnWidth(3,69);header->setSectionResizeMode(4,QHeaderView::Stretch);}
        for(int row=0;row<n;++row){
            if(package){
                const auto& l=vectors.at(row);
                table->setItem(row,0,cell(l.name,true,l.visible));
                table->setItem(row,1,cell(QString::number(l.data.features.size())));
                table->setItem(row,2,cell(crsId(l.crs())));
                table->setItem(row,3,cell({}));
            }else{
                const auto& f=layer->data.fields.at(row);
                table->setItem(row,0,cell(f.name,true,true));table->setItem(row,1,cell(fieldType(f)));
                table->setItem(row,2,new QTableWidgetItem(f.name));
                auto* toText=cell({},f.type!=OFTString);
                toText->setToolTip(f.type==OFTBinary?"转为 Base64 文本":"适合长编号和不支持的字段类型");
                table->setItem(row,3,toText);table->setItem(row,4,cell({}));
            }
        }
        connect(table,&QTableWidget::itemChanged,this,[this](QTableWidgetItem*){updateState();});
    }
    bool included(int i)const{return table->item(i,0)->checkState()==Qt::Checked;}
    Layers chosen()const{
        Layers results;
        for(int i=0;i<table->rowCount();++i)if(included(i))results<<vectors.at(i);
        return results;
    }
    QVector<ExportColumn> columns()const{
        QVector<ExportColumn> result;
        for(int i=0;i<table->rowCount();++i)if(included(i))
            result.append({i,table->item(i,2)->text().trimmed(),table->item(i,3)->checkState()==Qt::Checked});
        return result;
    }
    void selectAll(bool state) {
        QSignalBlocker stop(table);
        for(int i=0;i<table->rowCount();++i)table->item(i,0)->setCheckState(state?Qt::Checked:Qt::Unchecked);
        updateState();
    }
    void updateState(){
        QSignalBlocker stop(table);
        auto ext=extension();
        QStringList labels,notes;
        QString stem="地图图层";
        if(package) {
            auto selected=chosen();
            labels=packageLayerNames(selected);
            qint64 size=0;for(const auto& l:selected)size+=l.data.features.size();
            count->setText(QString("%1 个图层   ·   %2 条记录").arg(selected.size()).arg(size));
            run->setEnabled(!selected.isEmpty());
            notes<<"每层按原坐标系保存全部要素。隐藏层默认不勾选。保留图层数据，样式和分析历史请通过保存工程保留。";
        }else{
            stem=layer->name+(selection->isChecked()?"_选中":"");
            const auto selected=columns();
            VectorData schema;
            for(auto c:selected)schema.fields.append({c.name,layer->data.fields[c.index].type});
            labels=actualFieldNames(schema.fields,ext);
            notes=exportWarnings({},ext);
            const auto n=selection->isChecked()?layer->selected.size():layer->data.features.size();
            count->setText(QString("%1 条   ·   %2 列").arg(n).arg(selected.size()+int(idColumn->isChecked())));
            run->setEnabled(n>0);
            reproject->setEnabled(!fixedCrs()&&!layer->crs().isEmpty());
            reference->setEnabled(!fixedCrs()&&reproject->isEnabled()&&reproject->isChecked());
            if(fixedCrs()){
                reproject->setText("自动转 WGS 84");reference->hide();
            }else{
                reference->setVisible(reference->isEnabled());
                reproject->setText(reference->isEnabled()?"转换坐标系":"转换到其他坐标系");
                if(!reference->isEnabled())notes.prepend("保留 "+crsId(layer->crs())+"。");
            }
            if(ext=="gpkg")notes<<"取消勾选可去掉不需要的字段。转文本适合不参与计算的长编号。";
            if(ext=="shp"&&selected.isEmpty()&&!idColumn->isChecked())notes<<"未选字段时，DBF 将创建默认编号列。";
            if(ext=="kml")notes<<"扩展属性写作文本。";
        }
        int j=0;
        for(int i=0;i<table->rowCount();++i){
            auto* last=table->item(i,table->columnCount()-1);
            auto name=included(i)?labels.value(j++):"—";
            auto desired=table->item(i,package?0:2)->text();
            last->setText(name);last->setToolTip(name);
            last->setForeground(QColor(included(i)&&name!=desired?"#ac5716":"#315664"));
        }
        advice->setText(notes.join("  "));
        if(file->text().isEmpty()||file->text()==suggested){
            suggested=QDir::toNativeSeparators(suggestFile(stem,ext,outputFolder()));
            file->setText(suggested);
        }else if(!oldExt.isEmpty()&&oldExt!=ext) {
            auto path=file->text();if(path.endsWith("."+oldExt,Qt::CaseInsensitive)){
                path.chop(oldExt.size());file->setText(path+ext);
            }
        }
        oldExt=ext;
    }


    void save(){
        const auto path=pathToWrite(file,extension());
        if(package) {
            const auto layers=chosen();
            if(!tryTask(this,"导出多图层 GeoPackage",[&]{exportPackage(layers,path);}))return;
        }else {
            ExportPlan plan;
            plan.fields=columns();
            plan.selectedOnly=selection->isChecked();plan.addId=idColumn->isChecked();
            plan.pointXY=format->currentData()=="xy";
            if(reference->isEnabled())plan.targetCrs=targetReference(projection);
            if(!tryTask(this,"导出 "+layer->name,[&]{exportPlanned(*layer,plan,path);}))return;
        }
        QSettings().setValue("results",QFileInfo(path).absolutePath());
        outputName=path;
        accept();
    }
public:
    QString outputName;
    Transfer(QWidget* host,const Project& project,const Layer* active)
        :QDialog(host),map(project),layer(active),package(active==nullptr) {
        setWindowTitle(package?"导出多个矢量图层 · MYGIS":"导出矢量图层 · MYGIS");
        resize(QSize(770,620).boundedTo(screen()->availableGeometry().size()-QSize(50,78)));
        auto* layout=column(this,17,11);
        auto* header=row();
        header->addWidget(glyph("export","#05796c",22));
        header->addWidget(text(package?"多图层 GeoPackage":"导出矢量图层","title"));
        header->addStretch();
        if(!package)header->addWidget(text(fontMetrics().elidedText(layer->name,Qt::ElideMiddle,320),"muted"));
        layout->addLayout(header);
        if(!package)setupVector(layout);
        auto* controls=row();
        controls->addWidget(text(package?"选择图层":"选择字段","label"));
        controls->addSpacing(8);count=text({},"muted");controls->addWidget(count);controls->addStretch();
        auto* all=button("全选");auto* none=button("清空");
        controls->addWidget(all);controls->addWidget(none);
        layout->addLayout(controls);
        makeTable();layout->addWidget(table,1);
        advice=text({},"muted",true);layout->addWidget(advice);
        auto* destination=row();
        file=new QLineEdit;file->setObjectName("exportPath");file->setClearButtonEnabled(true);
        auto* choose=button("浏览");
        destination->addWidget(file,1);destination->addWidget(choose);layout->addLayout(destination);
        auto* footer=row();footer->addWidget(text("只创建新文件，原图层保持不变。","muted"));footer->addStretch();
        auto* cancel=button("取消");run=button("导出并核对","export","primary");
        footer->addWidget(cancel);footer->addWidget(run);layout->addLayout(footer);
        connect(all,&QPushButton::clicked,this,[this]{selectAll(true);});
        connect(none,&QPushButton::clicked,this,[this]{selectAll(false);});
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(run,&QPushButton::clicked,this,[this]{guard(this,[this]{save();});});
        connect(choose,&QPushButton::clicked,this,[this]{
            auto name=newFile(this,"另存为",file->text(),extension().toUpper()+" (*."+extension()+")");
            if(!name.isEmpty())file->setText(QDir::toNativeSeparators(name));
        });
        for(auto* btn:findChildren<QPushButton*>())btn->setAutoDefault(false);
        updateState();
    }
};
} // namespace
QString vectorExportDialog(QWidget* host,const Project& scene,const Layer* active){
    Transfer dialog(host,scene,active);
    dialog.exec();
    return dialog.outputName;
}
} // namespace mygis
