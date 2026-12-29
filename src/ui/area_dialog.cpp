#include "ui/book_dialog.h"
#include "ui/dialogs.h"
#include "ui/widgets.h"
#include "ui/jobs.h"
#include "map/series.h"
#include "core/geo.h"
#include "core/context.h"
#include <QAbstractListModel>
#include <QCheckBox>
#include <QDialog>
#include <QFormLayout>
#include <QLineEdit>
#include <QListView>
#include <QRegularExpression>
#include <QScreen>
#include <QSortFilterProxyModel>
#include <QSpinBox>
#include <QTimer>
#include <algorithm>
namespace mygis {
namespace {
class AreaList final:public QAbstractListModel {
public:
    const Layer* source=nullptr;
    int field=-1;
    QSet<int> checked;
    std::function<void()> changed;
    bool available(int i)const{
        if(!source||i<0||i>=source->data.features.size())return false;
        const auto& g=source->data.features.at(i).geom;
        if(!present(g))return false;
        const auto type=wkbFlatten(g->getGeometryType());
        return type==wkbPolygon||type==wkbMultiPolygon;
    }
    void use(const Layer& layer,int column){
        beginResetModel();
        if(source!=&layer){
            checked.clear();source=&layer;
            if(!source->selected.isEmpty()){
                if(source->selected.size()<=MaxBookPages)
                    for(auto i:source->selected)if(available(i))checked.insert(i);
            }else if(source->data.features.size()<=MaxBookPages){
                for(int i=0;i<source->data.features.size();++i)if(available(i))checked.insert(i);
            }
        }
        field=column;endResetModel();
    }
    void replace(QSet<int> rows){
        checked=std::move(rows);
        if(rowCount())emit dataChanged(index(0,0),index(rowCount()-1,0),{Qt::CheckStateRole});
        if(changed)changed();
    }
    int rowCount(const QModelIndex& parent={})const override{
        return parent.isValid()||!source?0:int(source->data.features.size());
    }
    Qt::ItemFlags flags(const QModelIndex& idx)const override{
        if(!idx.isValid()||!available(idx.row()))return Qt::NoItemFlags;
        return Qt::ItemIsEnabled|Qt::ItemIsSelectable|Qt::ItemIsUserCheckable;
    }
    QVariant data(const QModelIndex& idx,int role)const override{
        int i=idx.row();if(i<0||i>=rowCount())return {};
        if(role==Qt::CheckStateRole)return checked.contains(i)?Qt::Checked:Qt::Unchecked;
        if(role==Qt::SizeHintRole)return QSize(160,33);
        if(role==Qt::UserRole)return i;
        if(role==Qt::DisplayRole||role==Qt::ToolTipRole){
            auto name=areaName(*source,field,i);
            return name+"    ·    第 "+QString::number(i+1)+" 条"+
                (!available(i)?"    ·    无面边界":source->selected.contains(i)?"    ·    地图已选":"");
        }
        return {};
    }
    bool setData(const QModelIndex& idx,const QVariant& value,int role)override{
        if(role!=Qt::CheckStateRole||!available(idx.row()))return false;
        if(value.toInt()==Qt::Checked){
            if(checked.size()>=MaxBookPages&&!checked.contains(idx.row()))return false;
            checked.insert(idx.row());
        }else checked.remove(idx.row());
        emit dataChanged(idx,idx,{Qt::CheckStateRole});if(changed)changed();return true;
    }
};
QComboBox* picker(const QString& id){
    auto* control=new QComboBox;control->setObjectName(id);
    control->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    control->setMinimumContentsLength(4);control->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    return control;
}
}
QString exportAreas(QWidget* parent,const Project& scene,const Layout& page){
    if(scene.crs.isEmpty())problem("按区出图需要地图坐标系。请先在主窗口右下角设置。");
    QDialog d(parent);d.setObjectName("seriesWizard");d.setWindowTitle("按区出图");
    d.setWindowFlags(d.windowFlags()|Qt::WindowMaximizeButtonHint);
    auto* outer=column(&d,0,0);auto* head=panel();auto* header=row(head,12,8);
    header->addWidget(glyph("maps","#117969",22));header->addWidget(text("按区出图","heading"));
    header->addWidget(text("每个面一页","badge"));header->addWidget(contextHelp(&d,"按区出图"));header->addStretch();
    header->addWidget(text("1  选择区域      /      2  检查并合订","muted"));
    outer->addWidget(head);outer->addWidget(divider());
    auto* body=row(nullptr,0,0);outer->addLayout(body,1);
    auto* left=panel();left->setFixedWidth(350);auto* controls=column(left,16,10);
    body->addWidget(left);body->addWidget(divider(true));
    controls->addWidget(text("区域与页标题","label"));
    auto* form=new QFormLayout;form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);form->setSpacing(8);
    controls->addLayout(form);
    auto* layer=picker("seriesLayer");auto* field=picker("seriesField");
    form->addRow("面图层",layer);form->addRow("名称字段",field);
    auto* name=new QLineEdit(AreaOptions{}.title);name->setMaxLength(220);name->setObjectName("seriesTitle");
    form->addRow("每页标题",name);
    auto* example=text({},"muted",true);example->setMaximumWidth(314);
    controls->addWidget(example);
    auto* tokens=row();
    for(auto key:QStringList{"名称","编号","图名"}){
        auto* add=button("插入"+key,{},"segment");tokens->addWidget(add);
        QObject::connect(add,&QPushButton::clicked,&d,[name,key]{name->insert("{"+key+"}");name->setFocus();});
    }
    controls->addLayout(tokens);controls->addWidget(divider());
    controls->addWidget(text("范围与比例","label"));
    auto* view=row();auto* scale=picker("seriesScale");
    scale->addItem("每页放大至合适比例",false);scale->addItem("全册使用同一比例",true);
    auto* gap=new QSpinBox;gap->setObjectName("seriesGap");gap->setRange(2,50);gap->setSuffix(" %");gap->setValue(10);
    view->addWidget(scale,1);view->addWidget(text("留白","muted"));view->addWidget(gap);controls->addLayout(view);
    auto* shade=new QCheckBox("突出区界，淡化区外内容");shade->setChecked(true);shade->setObjectName("seriesEmphasis");
    controls->addWidget(shade);controls->addStretch();
    auto* info=text("每页使用当前纸张、配色和全图图例。副图、图例计数、手工地名修改及选择高亮只在本次分区输出中关闭。请检查副标题、署名和说明是否适用。","muted",true);
    info->setMaximumWidth(314);controls->addWidget(info);
    auto* panelRight=panel();body->addWidget(panelRight,1);auto* right=column(panelRight,16,9);
    auto* title=row();title->addWidget(text("勾选要输出的区域","label"));title->addStretch();
    auto* count=text({},"badge");title->addWidget(count);right->addLayout(title);
    auto* filter=new QLineEdit;filter->setPlaceholderText("按名称或记录号筛选");filter->setObjectName("seriesFilter");
    filter->setClearButtonEnabled(true);filter->addAction(icon("search"),QLineEdit::LeadingPosition);right->addWidget(filter);
    auto* actions=row();auto* matches=button("只选匹配项",{},"link");auto* selected=button("用地图选择",{},"link");
    auto* clear=button("清空",{},"link");actions->addWidget(matches);actions->addWidget(selected);actions->addStretch();actions->addWidget(clear);
    right->addLayout(actions);
    AreaList items;QSortFilterProxyModel proxy;
    proxy.setSourceModel(&items);proxy.setFilterCaseSensitivity(Qt::CaseInsensitive);proxy.setDynamicSortFilter(false);
    auto* list=new QListView;list->setObjectName("areaPages");list->setModel(&proxy);
    list->setAlternatingRowColors(true);list->setUniformItemSizes(true);list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    right->addWidget(list,1);
    auto* hint=text({},"muted",true);right->addWidget(hint);
    outer->addWidget(divider());auto* foot=panel();auto* buttons=row(foot,12,8);
    auto* message=text({},"muted",true);message->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    auto* cancel=button("返回排版");auto* next=button("逐页预览","right","primary");
    buttons->addWidget(message,1);buttons->addWidget(cancel);buttons->addWidget(next);outer->addWidget(foot);
    int best=-1,index=-1;
    for(int i=0;i<scene.layers.size();++i){
        const auto& l=scene.layers.at(i);
        if(!isAreaIndex(l)||l.crs().isEmpty())continue;
        int score=(!l.selected.isEmpty()?160:0)+(l.id==scene.active?70:0)+(l.shown()?8:0);
        if(l.data.features.size()<=MaxBookPages)score+=35;
        if(l.name.contains(QRegularExpression("区县|行政|县界|分区|省界|市界|乡镇|绿地")))score+=18;
        if(score>best){best=score;index=layer->count();}
        layer->addItem(l.name+QString("  ·  %1").arg(l.data.features.size()),i);
        layer->setItemData(layer->count()-1,l.name,Qt::ToolTipRole);
    }
    if(index<0)problem("请先添加带坐标的面图层，例如区县、地块或公园边界。");
    layer->setCurrentIndex(index);
    auto input=[&]()->const Layer&{return scene.layers.at(layer->currentData().toInt());};
    auto update=[&]{
        int n=int(items.checked.size());
        count->setText(QString("已选 %1 / %2").arg(n).arg(items.rowCount()));
        bool validTitle=name->text().contains("{名称}")||name->text().contains("{编号}");
        next->setEnabled(n>0&&validTitle);
        selected->setEnabled(!input().selected.isEmpty()&&input().selected.size()<=MaxBookPages);
        matches->setEnabled(proxy.rowCount()>0&&proxy.rowCount()<=MaxBookPages);
        clear->setEnabled(n>0);
        auto hintText=QString("匹配 %1 条。筛选不会取消已勾选的区域。").arg(proxy.rowCount());
        if(proxy.rowCount()>MaxBookPages)hintText=QString("匹配 %1 条。请缩小筛选范围，或直接勾选。").arg(proxy.rowCount());
        hint->setText(hintText);
        int first=n?*std::min_element(items.checked.cbegin(),items.checked.cend()):proxy.rowCount()?proxy.index(0,0).data(Qt::UserRole).toInt():-1;
        auto preview=first<0?QString{}:areaTitle(name->text(),areaName(input(),items.field,first),scene.mapName,first);
        example->setText(preview.isEmpty()?"用 {名称} 或 {编号} 区分各页。":QString("示例   ")+example->fontMetrics().elidedText(preview,Qt::ElideRight,268));
        example->setToolTip(preview);
        if(!validTitle)message->setText("请在标题中插入「名称」或「编号」。");
        else if(n==MaxBookPages)message->setText(QString("已达每册 %1 页的上限，更多区域请分册导出。").arg(MaxBookPages));
        else if(!n)message->setText(QString("勾选一个或多个区域，每册最多 %1 页。可先在地图上框选。").arg(MaxBookPages));
        else message->setText(QString("将生成 %1 页 PDF。下一步可检查图面、拖动排序或取消勾选。").arg(n));
    };
    items.changed=update;
    auto fields=[&]{
        QSignalBlocker lock(field);field->clear();field->addItem("用记录编号",-1);
        int pick=0,weight=0;
        for(int i=0;i<input().data.fields.size();++i){
            const auto& f=input().data.fields.at(i);
            field->addItem(f.name,i);
            auto priority=f.name.contains(QRegularExpression("名称|地名|区名|县名|地块名|街道名|name",QRegularExpression::CaseInsensitiveOption))?
                3:f.type==OFTString?1:0;
            if(priority>weight){weight=priority;pick=field->count()-1;}
        }
        field->setCurrentIndex(pick);
        filter->clear();proxy.setFilterFixedString({});
        items.use(input(),field->currentData().toInt());update();
    };
    QObject::connect(layer,&QComboBox::currentIndexChanged,&d,fields);
    QObject::connect(field,&QComboBox::currentIndexChanged,&d,[&]{items.use(input(),field->currentData().toInt());update();});
    QObject::connect(name,&QLineEdit::textChanged,&d,update);
    QTimer debounce;debounce.setSingleShot(true);
    QObject::connect(filter,&QLineEdit::textChanged,&d,[&]{matches->setEnabled(false);debounce.start(100);});
    QObject::connect(&debounce,&QTimer::timeout,&d,[&]{proxy.setFilterFixedString(filter->text().trimmed());update();});
    QObject::connect(matches,&QPushButton::clicked,&d,[&]{
        QSet<int> only;
        for(int i=0;i<proxy.rowCount()&&i<MaxBookPages;++i){
            auto row=proxy.index(i,0).data(Qt::UserRole).toInt();
            if(items.available(row))only.insert(row);
        }
        items.replace(only);
    });
    QObject::connect(selected,&QPushButton::clicked,&d,[&]{
        QSet<int> picked;
        for(int i:input().selected)if(items.available(i))picked.insert(i);
        items.replace(picked);
    });
    QObject::connect(clear,&QPushButton::clicked,&d,[&]{items.replace({});});
    QObject::connect(cancel,&QPushButton::clicked,&d,&QDialog::reject);
    QString result;
    QObject::connect(next,&QPushButton::clicked,&d,[&]{
        guard(&d,[&]{
            AreaOptions spec;spec.layer=input().id;spec.field=items.field;spec.title=name->text();
            spec.margin=gap->value()/100.;spec.uniform=scale->currentData().toBool();spec.emphasize=shade->isChecked();
            spec.rows=items.checked.values();std::sort(spec.rows.begin(),spec.rows.end());
            QVector<BookPage> plans;
            if(!tryTask(&d,"检查区域与比例",[&]{plans=areaPages(scene,page,spec);}))return;
            result=reviewAreaBook(&d,scene,page,plans);
            if(!result.isEmpty())d.accept();
        });
    });
    fields();d.resize(QSize(835,620).boundedTo(d.screen()->availableGeometry().size()-QSize(40,62)));
    d.exec();return result;
}
} // namespace mygis
