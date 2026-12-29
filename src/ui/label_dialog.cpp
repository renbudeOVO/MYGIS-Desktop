#include "ui/label_dialog.h"
#include "ui/dialogs.h"
#include "map/lettering.h"
#include "ui/widgets.h"
#include "ui/map_preview.h"
#include <QCheckBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>

namespace mygis {
LabelEdit currentLabel(const LabelSpot& spot,const LabelEdits& edits){
    auto result=edits.value(spot.key);
    if(result.revision!=spot.revision)result={};
    result.revision=spot.revision;
    return result;
}
std::optional<LabelEdit> editPrintLabel(QWidget* host,const LabelSpot& spot,const LabelEdits& edits){
    QDialog d(host);
    d.setObjectName("printLabelDialog");d.setWindowTitle("编辑这条标注");
    auto value=currentLabel(spot,edits);
    auto* col=column(&d,18,12);
    auto* caption=text("原文  ·  "+spot.original,"label",true);
    caption->setMaximumWidth(430);col->addWidget(caption);
    auto* name=new QLineEdit(value.text);name->setPlaceholderText("留空沿用原文");
    name->setObjectName("printLabelName");name->setMaxLength(200);col->addWidget(name);
    auto* form=new QFormLayout;form->setSpacing(9);col->addLayout(form);
    auto* ink=new ColorChip("文字颜色",value.ink,true);form->addRow("颜色",ink);
    auto* size=new QDoubleSpinBox;size->setRange(0,94);size->setDecimals(1);size->setValue(value.size);
    size->setObjectName("printLabelSize");size->setSpecialValueText("跟随图层");form->addRow("字号",size);
    auto* angle=new QDoubleSpinBox;angle->setRange(-180,180);angle->setSingleStep(5);
    angle->setDecimals(1);angle->setSuffix(" °");angle->setValue(value.angle);form->addRow("附加旋转",angle);
    auto* fixed=new QCheckBox("保留手动位置");fixed->setChecked(value.placed);
    auto* leader=new QCheckBox("显示引线");leader->setChecked(value.leader);leader->setEnabled(value.placed);
    QObject::connect(fixed,&QCheckBox::toggled,leader,&QCheckBox::setEnabled);
    auto* place=row();place->addWidget(fixed);place->addWidget(leader);col->addLayout(place);
    fixed->setVisible(value.placed);leader->setVisible(value.placed);
    auto* hide=new QCheckBox("隐藏这条标注");hide->setChecked(value.hidden);col->addWidget(hide);
    col->addWidget(text("修改只用于本页主图，属性表保持原样。","muted",true));
    auto* actions=row();col->addLayout(actions);
    auto* reset=button("恢复默认","undo");reset->setEnabled(edits.contains(spot.key));
    auto* cancel=button("取消");auto* apply=button("应用",{},"primary");
    apply->setObjectName("applyPrintLabel");apply->setDefault(true);
    actions->addWidget(reset);actions->addWidget(contextHelp(&d,"标注与地名微调"));actions->addStretch();
    actions->addWidget(cancel);actions->addWidget(apply);
    QObject::connect(reset,&QPushButton::clicked,&d,[&]{value={};d.accept();});
    QObject::connect(cancel,&QPushButton::clicked,&d,&QDialog::reject);
    QObject::connect(apply,&QPushButton::clicked,&d,[&]{
        value.text=name->text().simplified();
        if(value.text==spot.original)value.text.clear();
        value.ink=ink->color();value.angle=angle->value();value.size=size->value();
        value.placed=fixed->isChecked();value.leader=!value.placed||leader->isChecked();
        if(!value.placed)value.offset={};
        value.hidden=hide->isChecked();
        LabelEdit empty;empty.revision=spot.revision;
        if(value==empty)value={};
        d.accept();
    });
    d.resize(410,d.sizeHint().height());name->selectAll();name->setFocus();
    if(!d.exec())return std::nullopt;
    return value;
}
std::optional<LabelEdits> reviewLabels(QWidget* host,const Project& scene,LabelEdits edits){
    QDialog d(host);d.setWindowTitle("管理手工标注");d.setObjectName("reviewLabels");
    auto* col=column(&d,16,10);
    col->addWidget(text("可恢复自动位置、找回隐藏的地名，或清理已失效的修改。","muted",true));
    auto* list=new QListWidget;list->setObjectName("manualLabelList");
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list->setAlternatingRowColors(true);col->addWidget(list,1);
    auto* tools=row();col->addLayout(tools);
    auto* modify=button("编辑","edit");auto* reveal=button("取消隐藏");
    auto* revert=button("恢复默认","undo");auto* clear=button("全部恢复");clear->setObjectName("resetMarks");
    tools->addWidget(modify);tools->addWidget(reveal);tools->addWidget(revert);tools->addStretch();tools->addWidget(clear);
    auto* actions=row();col->addLayout(actions);
    auto* cancel=button("取消");auto* apply=button("应用",{},"primary");apply->setObjectName("applyReviewLabels");
    actions->addWidget(contextHelp(&d,"标注与地名微调"));actions->addWidget(text("按住 Ctrl 或 Shift 可多选","muted"));
    actions->addStretch();actions->addWidget(cancel);actions->addWidget(apply);
    QHash<QUuid,const Layer*> sources;
    for(const auto& layer:scene.layers)sources.insert(layer.id,&layer);
    QHash<QString,LabelSpot> spots;
    auto key=[](QListWidgetItem* item){return item->data(Qt::UserRole).toString();};
    auto controls=[&]{
        auto items=list->selectedItems();
        bool hidden=false;
        for(auto* item:items)hidden|=edits.value(key(item)).hidden;
        reveal->setEnabled(hidden);revert->setEnabled(!items.isEmpty());
        modify->setEnabled(items.size()==1&&spots.contains(key(items.first())));
        clear->setEnabled(!edits.isEmpty());
    };
    auto fill=[&]{
        QSignalBlocker lock(list);
        int row=std::max(0,list->currentRow());list->clear();spots.clear();
        for(auto it=edits.cbegin();it!=edits.cend();++it){
            const auto id=it.key();
            const auto* layer=sources.value(QUuid(id.section('/',0,0)));
            bool ok=false;const int index=id.section('/',1).toInt(&ok);
            QString original,source="原图层已移除";
            if(layer)source=layer->name;
            if(layer&&ok&&it->revision==labelRevision(*layer,index)){
                original=labelText(layer->symbol,layer->data.features.at(index));
                spots.insert(id,LabelSpot{id,it->revision,original,it->text,{},{}});
            }
            auto name=it->text.isEmpty()?original:it->text;
            QStringList flags;
            if(!spots.contains(id))flags<<"已失效";
            if(it->hidden)flags<<"已隐藏";
            if(it->placed)flags<<"手动位置";
            if(!it->text.isEmpty())flags<<"改字";
            if(flags.isEmpty())flags<<"样式";
            auto* item=new QListWidgetItem((name.isEmpty()?"未命名":name)+"    ·    "+source+"    ·    "+flags.join(" / "),list);
            item->setData(Qt::UserRole,id);item->setToolTip(item->text());
            if(it->hidden||!spots.contains(id))item->setForeground(QColor("#8f583a"));
        }
        list->setCurrentRow(std::min(row,list->count()-1));controls();
    };
    auto edit=[&]{
        if(!modify->isEnabled())return;
        const auto id=key(list->selectedItems().first());
        if(auto result=editPrintLabel(&d,spots.value(id),edits)){
            if(result->revision.isEmpty())edits.remove(id);else edits[id]=*result;
            fill();
        }
    };
    QObject::connect(list,&QListWidget::itemSelectionChanged,&d,controls);
    QObject::connect(modify,&QPushButton::clicked,&d,edit);
    QObject::connect(list,&QListWidget::itemDoubleClicked,&d,edit);
    QObject::connect(reveal,&QPushButton::clicked,&d,[&]{
        for(auto* item:list->selectedItems()){
            const auto id=key(item);auto& value=edits[id];value.hidden=false;
            LabelEdit empty;empty.revision=value.revision;
            if(value==empty)edits.remove(id);
        }
        fill();
    });
    QObject::connect(revert,&QPushButton::clicked,&d,[&]{
        for(auto* item:list->selectedItems())edits.remove(key(item));
        fill();
    });
    QObject::connect(clear,&QPushButton::clicked,&d,[&]{edits.clear();fill();});
    QObject::connect(cancel,&QPushButton::clicked,&d,&QDialog::reject);
    QObject::connect(apply,&QPushButton::clicked,&d,&QDialog::accept);
    fill();d.resize(530,410);
    if(!d.exec())return std::nullopt;
    return edits;
}
} // namespace mygis
