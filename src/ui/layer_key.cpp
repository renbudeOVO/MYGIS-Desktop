#include "ui/layer_key.h"
#include "ui/jobs.h"
#include "ui/widgets.h"
#include "map/legend.h"
#include "map/renderer.h"
#include "map/symbols.h"
#include "core/context.h"
#include <QApplication>
#include <QColorDialog>
#include <QDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QScreen>
#include <QStyledItemDelegate>
#include <algorithm>

namespace mygis {
namespace {
class KeyPainter final:public QStyledItemDelegate {
    const QVector<LegendEntry>& data;
    const Layer& layer;
public:
    KeyPainter(QListWidget* list,const QVector<LegendEntry>& items,const Layer& source)
      :QStyledItemDelegate(list),data(items),layer(source){}
    QSize sizeHint(const QStyleOptionViewItem&,const QModelIndex& idx)const override{
        return {180,data.at(idx.row()).kind==3?53:33};
    }
    void paint(QPainter* painter,const QStyleOptionViewItem& opt,const QModelIndex& idx)const override {
        const auto& item=data.at(idx.row());
        const bool picked=opt.state.testFlag(QStyle::State_Selected);
        auto& p=*painter;p.save();p.translate(opt.rect.topLeft());p.setRenderHint(QPainter::Antialiasing);
        int w=opt.rect.width();
        p.setPen(Qt::NoPen);
        if(picked||opt.state.testFlag(QStyle::State_MouseOver)){
            p.setBrush(picked?QColor("#dff2eb"):QColor("#f1f6f6"));
            p.drawRoundedRect(QRectF(1,1,w-2,opt.rect.height()-2),5,5);
        }
        if(item.kind==3&&item.ramp.size()>=2){
            QLinearGradient gradient(9,0,w-9,0);
            for(int i=0;i<item.ramp.size();++i)gradient.setColorAt(i/double(item.ramp.size()-1),item.ramp[i]);
            p.setBrush(gradient);p.drawRoundedRect(QRectF(8,30,w-16,14),3,3);
        }else if(item.kind>=0){
            if(item.color.lightness()>220)p.fillRect(QRect(5,5,38,24),QColor("#d1dfe0"));
            paintKey(p,QRectF(8,8,32,18),item.kind,layer.symbol,item.color);
        }
        auto f=opt.font;f.setPixelSize(12);p.setFont(f);
        int right=8;
        if(item.count>=0){
            p.setPen(QColor("#48726e"));
            const auto value=QLocale(QLocale::Chinese).toString(item.count);
            right+=p.fontMetrics().horizontalAdvance(value)+8;
            p.drawText(QRect(2,0,w-11,33),Qt::AlignVCenter|Qt::AlignRight,value);
        }
        const int left=item.kind>=0&&item.kind<3?50:8,span=std::max(20,w-left-right);
        p.setPen(QColor("#1c3d44"));
        p.drawText(QRect(left,0,span,33),Qt::AlignVCenter,p.fontMetrics().elidedText(item.text,Qt::ElideMiddle,span));
        p.restore();
    }
};
}
LayerKeyResult viewLayerKey(QWidget* host,const Layer& l,QPoint at) {
    QVector<LegendEntry> rows;
    LayerKeyResult result;
    const bool visible=l.shown()&&l.opacity>0;
    if(!tryTask(host,"正在统计图例",[&]{
        auto source=l;source.visible=source.groupEnabled=true;source.opacity=1;
        rows=layerLegend(source);
        rows.removeIf([](const auto& item){return item.kind==-1;});
    }))return result;
    const bool classified=!l.raster&&l.symbol.classifyField>=0&&!l.symbol.palette.isEmpty()&&!rows.isEmpty();
    QDialog dlg(host,Qt::Popup);dlg.setObjectName("layerKey");
    dlg.setWindowTitle("图层图例");dlg.setFixedWidth(323);dlg.setModal(true);
    auto* root=column(&dlg,13,8);
    auto* head=row();head->addWidget(glyph("layers","#147265",17));
    auto* name=text(l.name,"heading");name->setToolTip(l.name);
    name->setText(name->fontMetrics().elidedText(l.name,Qt::ElideMiddle,224));
    head->addWidget(name,1);
    auto* close=tool("remove",{},"关闭图例");close->setFixedSize(24,24);
    QObject::connect(close,&QToolButton::clicked,&dlg,&QDialog::reject);head->addWidget(close);root->addLayout(head);
    QString info=l.raster?QString("栅格  ·  %1 个波段").arg(l.image.bands):
        QString("矢量  ·  共 %1 个要素").arg(l.data.features.size());
    if(classified)info+=QString("  ·  已选 %1 个").arg(l.selected.size());
    root->addWidget(text(info,"muted"));
    if(!visible)root->addWidget(text("图层已隐藏或完全透明。显示后才能按类别选择。","taskWarning",true));
    if(classified&&l.symbol.classifyField<l.data.fields.size())
        root->addWidget(text("按「"+l.data.fields.at(l.symbol.classifyField).name+"」分组","suggestLabel",true));
    auto* list=new QListWidget;list->setObjectName("legendList");
    list->setItemDelegate(new KeyPainter(list,rows,l));list->setMouseTracking(true);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setSelectionMode(classified?QAbstractItemView::SingleSelection:QAbstractItemView::NoSelection);
    int h=0;
    for(const auto& item:rows){
        auto* line=new QListWidgetItem(item.text,list);
        if(item.count>=0)line->setToolTip(item.text+QString("\n%1 个要素").arg(item.count));
        else line->setToolTip(item.text);
        line->setData(Qt::UserRole,item.classIndex);h+=item.kind==3?53:33;
    }
    if(rows.size()>7){
        auto* search=new QLineEdit;search->setPlaceholderText("搜索图例项");
        search->setClearButtonEnabled(true);search->setObjectName("filterKey");
        QObject::connect(search,&QLineEdit::textChanged,list,[list](const QString& q){
            list->setCurrentRow(-1);
            for(int i=0;i<list->count();++i)list->item(i)->setHidden(!list->item(i)->text().contains(q.trimmed(),Qt::CaseInsensitive));
        });root->addWidget(search);
    }
    root->addWidget(list);list->setFixedHeight(std::min(241,h+6));list->setVisible(!rows.isEmpty());
    if(rows.isEmpty())root->addWidget(text(l.raster?"当前显示方式没有分类图例。":"本层仅显示文字标注。","finderNote",true));
    auto* detail=text(classified?"点选上方类别可查看名称、数量和颜色。":"","taskHint",true);
    detail->setVisible(classified);detail->setMaximumHeight(52);root->addWidget(detail);
    auto* choose=button("选择该类","target","primary");auto* add=button("加入已选","plus");
    choose->setObjectName("keySelect");add->setObjectName("keyAppend");
    auto* color=button("改色","palette");color->setObjectName("keyColor");
    auto* operations=row();
    for(auto* b:{choose,add,color}){operations->addWidget(b);b->setVisible(classified);b->setEnabled(false);}
    root->addLayout(operations);
    auto select=[&](const QString& action){
        int index=list->currentRow();
        if(index<0||index>=rows.size()||!visible||!classified||rows.at(index).count<=0)return;
        result.action=action;result.classIndex=rows.at(index).classIndex;dlg.accept();
    };
    QObject::connect(choose,&QPushButton::clicked,&dlg,[&]{select("select");});
    QObject::connect(add,&QPushButton::clicked,&dlg,[&]{select("append");});
    QObject::connect(list,&QListWidget::currentRowChanged,&dlg,[&](int i){
        bool chosen=i>=0&&i<rows.size()&&classified;
        bool valid=chosen&&visible&&rows.at(i).count>0;
        choose->setEnabled(valid);add->setEnabled(valid);
        color->setEnabled(chosen&&rows.at(i).classIndex>=0);
        if(chosen){
            const auto& item=rows.at(i);
            detail->setText(QString("%1   ·   %2 个要素   ·   %3").arg(item.text).arg(item.count).arg(item.color.name()));
            detail->setToolTip(detail->text());
        }else detail->setText("点选上方类别可查看名称、数量和颜色。");
    });
    QObject::connect(color,&QPushButton::clicked,&dlg,[&]{
        const int i=list->currentRow();if(i<0||i>=rows.size()||rows.at(i).classIndex<0)return;
        result.action="color";result.classIndex=rows.at(i).classIndex;result.color=rows.at(i).color;dlg.accept();
    });
    root->addWidget(divider());
    auto* bottom=row();
    auto* style=button("样式与标注","palette");auto* zoom=button("缩放到图层","zoom");
    bottom->addWidget(style,1);bottom->addWidget(zoom,1);root->addLayout(bottom);
    QObject::connect(style,&QPushButton::clicked,&dlg,[&]{result.action="style";dlg.accept();});
    QObject::connect(zoom,&QPushButton::clicked,&dlg,[&]{result.action="zoom";dlg.accept();});
    if(classified)list->setCurrentRow(0);
    dlg.adjustSize();const auto* screen=QApplication::screenAt(at);
    const auto bounds=(screen?screen:host->screen())->availableGeometry().adjusted(6,6,-6,-6);
    dlg.move(std::clamp(at.x(),bounds.x(),std::max(bounds.x(),bounds.right()-dlg.width())),
             std::clamp(at.y()-24,bounds.y(),std::max(bounds.y(),bounds.bottom()-dlg.height())));
    if(dlg.exec()!=QDialog::Accepted)return {};
    if(result.action=="color"){
        result.color=QColorDialog::getColor(result.color,host,"修改该类颜色");
        if(!result.color.isValid())return {};
    }else if(result.action=="select"||result.action=="append"){
        if(!tryTask(host,"按类别选择要素",[&]{
            for(int i=0;i<l.data.features.size();++i){
                if(i%2048==0)progress();
                if(symbolClass(l.symbol,l.data.features.at(i))==result.classIndex||
                    (result.action=="append"&&l.selected.contains(i)))result.rows<<i;
            }
        }))return {};
    }
    return result;
}
} // namespace mygis
