#include "ui/attributes.h"
#include "ui/widgets.h"
#include "core/model.h"
#include <QAbstractTableModel>
#include <QHeaderView>
#include <QScrollBar>
#include <QLineEdit>
#include <QTableView>
#include <QCheckBox>
#include <QSortFilterProxyModel>
#include <QClipboard>
#include <QApplication>
#include <QShortcut>
#include <QTimer>
#include <QDate>
#include <QLocale>
#include <ogr_feature.h>
#include <cmath>
#include <functional>

namespace mygis {
namespace {
bool numeric(OGRFieldType type) {
    return type==OFTInteger || type==OFTInteger64 || type==OFTReal;
}
QString display(const QVariant& value) {
    if(value.isNull())return {};
    if(value.typeId()==QMetaType::Double)return QString::number(value.toDouble(),'g',QLocale::FloatingPointShortest);
    if(value.typeId()==QMetaType::QByteArray)return QString("二进制 · %1 字节").arg(value.toByteArray().size());
    return value.toString();
}
QString dataType(const Field& f) {
    switch(f.type) {
    case OFTInteger:return f.subtype==OFSTBoolean?"布尔值 0 / 1":"整数";
    case OFTInteger64:return "长整数";
    case OFTReal:return "小数";
    case OFTString:return "文本";
    case OFTDate:return "日期";
    default:return QString::fromUtf8(OGRFieldDefn::GetFieldTypeName(f.type));
    }
}
QVariant parse(const Field& f,const QString& input,bool& ok) {
    ok=true;
    if(input.isEmpty())return {};
    if(f.type==OFTInteger) {
        int v=input.toInt(&ok);
        if(f.subtype==OFSTBoolean && v!=0 && v!=1)ok=false;
        if(f.subtype==OFSTInt16 && (v<-32768 || v>32767))ok=false;
        return v;
    }
    if(f.type==OFTInteger64)return input.toLongLong(&ok);
    if(f.type==OFTReal) {
        double v=input.toDouble(&ok);
        ok=ok && std::isfinite(v);return v;
    }
    if(f.type==OFTDate) {
        auto date=QDate::fromString(QString(input).replace('/','-'),Qt::ISODate);ok=date.isValid();
        return date.toString("yyyy/MM/dd");
    }
    return input;
}
}
class AttributeModel final : public QAbstractTableModel {
    Layer& layer;
public:
    std::function<void(int,int,QVariant)> apply;
    explicit AttributeModel(Layer& l,QObject* owner):QAbstractTableModel(owner),layer(l){}
    void replace(const Layer& l) {
        beginResetModel();layer=l;endResetModel();
    }
    int rowCount(const QModelIndex& p={}) const override {return p.isValid()?0:int(layer.data.features.size());}
    int columnCount(const QModelIndex& p={}) const override {return p.isValid()?0:1+int(layer.data.fields.size());}
    QVariant headerData(int index,Qt::Orientation orientation,int role) const override {
        if(orientation==Qt::Horizontal && role==Qt::DisplayRole)
            return index==0?QString("序号"):layer.data.fields.at(index-1).name;
        if(orientation==Qt::Horizontal && role==Qt::ToolTipRole && index>0) {
            const auto& f=layer.data.fields.at(index-1);
            return f.name+" · "+dataType(f);
        }
        return {};
    }
    QVariant data(const QModelIndex& idx,int role) const override {
        if(!idx.isValid() || idx.row()>=rowCount() || idx.column()>=columnCount())return {};
        if(!idx.column()) {
            if(role==Qt::DisplayRole || role==Qt::UserRole)return idx.row()+1;
            if(role==Qt::ForegroundRole)return QColor("#6b858d");
            return {};
        }
        const auto& field=layer.data.fields.at(idx.column()-1);
        const auto& v=layer.data.features.at(idx.row()).values.value(idx.column()-1);
        if(role==Qt::UserRole)return v;
        if(role==Qt::DisplayRole&&v.typeId()==QMetaType::Double&&!v.isNull())
            return QString::number(v.toDouble(),'g',10);
        if(role==Qt::DisplayRole)return v.isNull()?QString("空值"):display(v);
        if(role==Qt::EditRole || role==Qt::ToolTipRole)return display(v);
        if(role==Qt::ForegroundRole && v.isNull())return QColor("#a1b2b6");
        if(role==Qt::TextAlignmentRole && numeric(field.type))return int(Qt::AlignRight|Qt::AlignVCenter);
        return {};
    }
    Qt::ItemFlags flags(const QModelIndex& idx) const override {
        auto base=QAbstractTableModel::flags(idx);
        if(idx.isValid() && idx.column()>0) {
            auto type=layer.data.fields.at(idx.column()-1).type;
            if(type==OFTString || type==OFTDate || numeric(type))base|=Qt::ItemIsEditable;
        }
        return base;
    }
    bool setData(const QModelIndex& idx,const QVariant& value,int role) override {
        if(!idx.isValid()||role!=Qt::EditRole||!flags(idx).testFlag(Qt::ItemIsEditable))return false;
        const auto& field=layer.data.fields.at(idx.column()-1);
        if(value.toString()==data(idx,Qt::EditRole).toString())return true;
        bool ok;
        auto parsed=parse(field,value.toString(),ok);
        if(!ok) {
            auto msg="字段「"+field.name+"」需要"+dataType(field)+(field.type==OFTDate?"，如 2026-01-31。":"。");
            QTimer::singleShot(0,this,[this,msg]{warn(qobject_cast<QWidget*>(parent()),msg);});
            return false;
        }
        apply(idx.row(),idx.column()-1,parsed);return true;
    }
};
namespace {
class Filter final : public QSortFilterProxyModel {
    const Layer& layer;
    QString keyword;
    int field=-1,op=0;
    bool marked=false;
public:
    explicit Filter(const Layer& l,QObject* parent):QSortFilterProxyModel(parent),layer(l){}
    void update(const QString& s,int f,int o,bool m) {
        beginFilterChange();
        keyword=s;field=f;op=o;marked=m;
        endFilterChange(Direction::Rows);
    }
protected:
    bool filterAcceptsRow(int r,const QModelIndex&) const override {
        if(r<0||r>=layer.data.features.size())return false;
        if(marked&&!layer.selected.contains(r))return false;
        if(keyword.isEmpty()&&op<8)return true;
        const auto& feature=layer.data.features.at(r);
        auto matches=[&](int i) {
            if(i>=feature.values.size() || i>=layer.data.fields.size())return false;
            const auto& v=feature.values[i];
            if(op==8)return v.isNull();
            if(op==9)return !v.isNull();
            if(v.isNull())return false;
            if(op==0 || op==1)return display(v).contains(keyword,Qt::CaseInsensitive)==(op==0);
            auto type=layer.data.fields[i].type;
            int compare=0;
            if(numeric(type)) {
                bool ok;
                if(type==OFTReal) {
                    const auto a=v.toDouble(),b=keyword.toDouble(&ok);
                    compare=(a>b)-(a<b);
                } else {
                    const auto a=v.toLongLong(),b=keyword.toLongLong(&ok);
                    compare=(a>b)-(a<b);
                }
                if(!ok)return false;
            } else compare=display(v).compare(keyword,Qt::CaseInsensitive);
            switch(op) {
            case 2:return compare==0;
            case 3:return compare!=0;
            case 4:return compare>0;
            case 5:return compare>=0;
            case 6:return compare<0;
            case 7:return compare<=0;
            default:return false;
            }
        };
        if(field>=0)return matches(field);
        bool inverse=op==1||op==3;
        for(int i=0;i<feature.values.size();++i)if(matches(i)!=inverse)return !inverse;
        return inverse;
    }
};
}
AttributePane::AttributePane() {
    setObjectName("panel");setMinimumHeight(145);
    auto* body=column(this,0,0);
    auto* bar=row();bar->setContentsMargins(12,6,10,6);
    label=text("属性表","label");label->setMinimumWidth(58);label->setMaximumWidth(160);
    label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    bar->addWidget(label,2);
    fields=new QComboBox;fields->setMinimumContentsLength(4);
    fields->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    fields->setMaximumWidth(175);fields->setObjectName("attributeField");
    compare=new QComboBox;compare->setObjectName("attributeOperator");
    compare->addItems({"包含","不包含","等于","不等于","大于","大于等于","小于","小于等于","为空","非空"});
    search=new QLineEdit;search->setPlaceholderText("筛选属性");search->setObjectName("attributeFilter");
    search->setClearButtonEnabled(true);search->setMinimumWidth(90);
    bar->addWidget(fields,2);bar->addWidget(compare);bar->addWidget(search,3);
    auto* markAll=button("选择结果","select");markAll->setObjectName("markResults");bar->addWidget(markAll);
    selected=new QCheckBox("仅选中");bar->addWidget(selected);
    auto add=[&](QString img,QString hint,QString action) {
        auto* b=tool(img,{},hint);bar->addWidget(b);
        connect(b,&QToolButton::clicked,this,[this,action]{emit command(action);});
    };
    add("zoom","定位到所选要素  Ctrl+J","zoomSelection");
    add("minus","清除选择","clear");
    add("plus","新建字段","addField");
    add("formula","字段计算器","calc");
    add("table","按字段连接表格","match");
    add("stats","分组统计","summary");
    add("export","导出图层或所选记录","export");
    auto* close=tool("remove",{},"收起属性表");bar->addWidget(close);
    body->addLayout(bar);
    view=new QTableView;view->setObjectName("attributes");
    model=new AttributeModel(layer,this);proxy=new Filter(layer,this);
    model->apply=[this](int r,int c,QVariant v){emit change(layer.id,r,c,v);};
    proxy->setSourceModel(model);proxy->setSortRole(Qt::UserRole);
    proxy->setSortCaseSensitivity(Qt::CaseInsensitive);
    view->setModel(proxy);view->setSelectionBehavior(QAbstractItemView::SelectRows);
    view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    view->setAlternatingRowColors(true);view->verticalHeader()->hide();
    view->verticalHeader()->setDefaultSectionSize(32);view->horizontalHeader()->setMinimumSectionSize(58);
    view->horizontalHeader()->setDefaultSectionSize(146);view->setSortingEnabled(true);view->sortByColumn(0,Qt::AscendingOrder);
    view->setEditTriggers(QAbstractItemView::DoubleClicked|QAbstractItemView::EditKeyPressed);
    view->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    body->addWidget(view,1);
    auto* foot=row();foot->setContentsMargins(13,3,12,4);
    summary=text({},"muted");foot->addWidget(summary,1);
    foot->addWidget(text("悬停看完整数值   ·   双击编辑   ·   Ctrl+C 复制","muted"));
    body->addLayout(foot);
    connect(view->selectionModel(),&QItemSelectionModel::selectionChanged,this,[this]{
        if(syncing)return;
        QVector<int> rows;
        for(auto idx:view->selectionModel()->selectedRows())rows<<proxy->mapToSource(idx).row();
        emit mark(layer.id,rows);
    });
    connect(close,&QToolButton::clicked,this,&AttributePane::closePane);
    connect(markAll,&QPushButton::clicked,this,[this]{emit mark(layer.id,visibleRows());});
    connect(search,&QLineEdit::returnPressed,markAll,&QPushButton::click);
    connect(search,&QLineEdit::textChanged,this,&AttributePane::filter);
    connect(fields,&QComboBox::currentIndexChanged,this,&AttributePane::filter);
    connect(compare,&QComboBox::currentIndexChanged,this,&AttributePane::filter);
    connect(selected,&QCheckBox::toggled,this,&AttributePane::filter);
    auto* copy=new QShortcut(QKeySequence::Copy,view);
    copy->setContext(Qt::WidgetShortcut);
    connect(copy,&QShortcut::activated,this,[this] {
        QStringList lines;
        auto indices=view->selectionModel()->selectedRows();
        std::sort(indices.begin(),indices.end(),[](auto a,auto b){return a.row()<b.row();});
        for(const auto& idx:indices) {
            QStringList values;
            for(int c=1;c<proxy->columnCount();++c)values<<display(idx.siblingAtColumn(c).data(Qt::UserRole)).replace('\t',' ').replace('\n',' ');
            lines<<values.join('\t');
        }
        if(!lines.isEmpty())QApplication::clipboard()->setText(lines.join("\r\n"));
    });
}
void AttributePane::setLayer(const Layer* l) {
    if(!l)return;
    syncing=true;
    bool newLayer=l->id!=layer.id;
    auto pos=view->verticalScrollBar()->value();
    auto x=view->horizontalScrollBar()->value();
    if(newLayer || layer.data.fields.constData()!=l->data.fields.constData()) {
        fields->clear();fields->addItem("全部字段");
        for(auto& f:l->data.fields)fields->addItem(f.name);
        search->clear();compare->setCurrentIndex(0);selected->setChecked(false);
        view->sortByColumn(0,Qt::AscendingOrder);
    }
    bool reset=newLayer || layer.data.features.constData()!=l->data.features.constData()
               || layer.data.fields.constData()!=l->data.fields.constData();
    if(reset)model->replace(*l);
    else layer=*l;
    label->setToolTip(l->name);
    label->setText(label->fontMetrics().elidedText(l->name,Qt::ElideMiddle,145));
    if(newLayer)view->setColumnWidth(0,65);
    syncing=false;
    if(reset||selected->isChecked())filter();else sync();
    if(!newLayer && reset){view->verticalScrollBar()->setValue(pos);view->horizontalScrollBar()->setValue(x);}
}
QVector<int> AttributePane::visibleRows() const {
    QVector<int> result;result.reserve(proxy->rowCount());
    for(int i=0;i<proxy->rowCount();++i)result<<proxy->mapToSource(proxy->index(i,0)).row();
    return result;
}
void AttributePane::filter() {
    if(syncing)return;
    syncing=true;
    search->setEnabled(compare->currentIndex()<8);
    static_cast<Filter*>(proxy)->update(search->text().trimmed(),fields->currentIndex()-1,compare->currentIndex(),selected->isChecked());
    syncing=false;sync();
}
void AttributePane::updateSummary() {
    summary->setText(QString("显示 %1 / %2 行   ·   已选 %3").arg(proxy->rowCount()).arg(model->rowCount()).arg(layer.selected.size()));
}
void AttributePane::sync() {
    syncing=true;
    QItemSelection ranges;
    QVector<int> indices;
    for(int i:std::as_const(layer.selected)) {
        auto idx=proxy->mapFromSource(model->index(i,0));
        if(idx.isValid())indices<<idx.row();
    }
    std::sort(indices.begin(),indices.end());
    for(int i=0;i<indices.size();) {
        int a=indices[i],b=a;
        while(++i<indices.size() && indices[i]==b+1)b=indices[i];
        ranges.select(proxy->index(a,0),proxy->index(b,proxy->columnCount()-1));
    }
    view->selectionModel()->select(ranges,QItemSelectionModel::ClearAndSelect);
    if(indices.size()==1)view->scrollTo(proxy->index(indices.first(),0),QAbstractItemView::EnsureVisible);
    updateSummary();syncing=false;
}
}

void mygis::AttributePane::showLastColumn() {
    if(proxy->columnCount()>0&&proxy->rowCount()>0)
        view->scrollTo(proxy->index(0,proxy->columnCount()-1),QAbstractItemView::PositionAtCenter);
}
