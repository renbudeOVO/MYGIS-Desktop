#include "ui/template_dialog.h"
#include "ui/dialogs.h"
#include "ui/jobs.h"
#include "ui/widgets.h"
#include "map/layout_template.h"
#include "core/maps.h"
#include <QDialog>
#include <QFileDialog>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QSettings>

namespace mygis {
namespace {
// Schematics deliberately draw no map data, labels or project text.
class SheetDrawing final:public QWidget {
    Layout page;
    QString kind;
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),QColor("#e6edef"));
        const auto sheet=sheetSize(page);
        const auto area=sheet.scaled(size()-QSize(48,62),Qt::KeepAspectRatio);
        const auto scale=area.width()/sheet.width();
        QRectF frame({},area);frame.moveCenter(QPointF(width()*.5,height()*.5-8));
        p.fillRect(frame.translated(3,4),QColor("#cad8d9"));
        p.fillRect(frame,page.paperColor.isValid()?page.paperColor:Qt::white);
        auto color=page.accent.isValid()?page.accent:QColor("#17786c");
        for(const auto& part:layoutParts(page)){
            if(!part.enabled)continue;
            const auto& key=part.key;
            if((key=="subtitle"||key=="note")&&itemText(page,key).isEmpty())continue;
            const QRectF box(frame.topLeft()+part.bounds.topLeft()*scale,part.bounds.size()*scale);
            p.save();p.setClipRect(box);
            auto font=p.font();font.setPixelSize(11);p.setFont(font);
            if(key=="map"||key=="inset"){
                const bool main=key=="map";
                const QColor ink=main?color:QColor("#56758f");
                p.fillRect(box,main?QColor("#e0f2eb"):QColor("#e4edf3"));
                p.setPen(QPen(main?QColor("#c9e4db"):QColor("#c9dce6"),1));
                for(double x=box.left()-box.height();x<box.right();x+=11)
                    p.drawLine(QPointF(x,box.bottom()),QPointF(x+box.height(),box.top()));
                QString title=main?"主地图":kind=="terrain"?"立体地形":kind=="map"?"对照地图":"局部放大";
                p.setPen(QPen(ink,1.3));p.drawRect(box.adjusted(.6,.6,-.6,-.6));
                font.setBold(true);font.setPixelSize(box.width()>120?14:11);p.setFont(font);
                p.drawText(box,Qt::AlignCenter,title);
            }else if(key=="north"){
                p.setPen(Qt::NoPen);p.setBrush(color);
                const auto w=box.width()*.29;
                p.drawPolygon(QPolygonF{box.center()-QPointF(0,w),box.center()+QPointF(w*.65,w),
                              box.center()+QPointF(0,w*.6),box.center()+QPointF(-w*.65,w)});
            }else if(key=="scale"){
                p.setPen(QPen(color,3));p.drawLine(QPointF(box.left()+3,box.center().y()),QPointF(box.right()-3,box.center().y()));
            }else if(key=="legend"||key=="note"){
                p.fillRect(box,key=="legend"?QColor("#eef3ee"):QColor("#f5efe3"));
                p.setPen(QColor("#274a53"));p.drawText(box,Qt::AlignCenter,key=="legend"?"图例":"说明");
            }else{
                if(key=="title"||key.startsWith("text-")){
                    p.fillRect(box,QColor("#e6f0f2"));p.setPen(color);
                    p.drawText(box.adjusted(4,0,0,0),Qt::AlignVCenter,part.name);
                }else{
                    auto bar=box.adjusted(0,box.height()*.27,-box.width()*.37,-box.height()*.27);
                    if(key=="crs")bar.moveRight(box.right());
                    p.fillRect(bar,QColor("#b2c6ca"));
                }
            }
            p.restore();
        }
        p.setPen(QColor("#557079"));p.drawText(rect().adjusted(6,height()-26,-6,-3),Qt::AlignCenter,"版式示意图    ·    不含地图数据");
    }
public:
    SheetDrawing(){setMinimumSize(260,275);setAccessibleName("模板布局示意图");}
    void setDesign(const LayoutTemplate& design,const QString& type,bool inset){
        page=design.style;kind=type;page.inset=inset;
        page.insetTerrain=kind=="terrain";page.entryCount=6;
        if(design.subtitle)page.subtitle="副标题";
        if(design.description)page.annotation="说明";
        update();
    }
};
QString folder(){return QSettings().value("layoutTemplates",QSettings().value("results")).toString();}
void remember(const QString& file){QSettings().setValue("layoutTemplates",QFileInfo(file).absolutePath());}
}
std::optional<Layout> templateDialog(QWidget* parent,const Project& scene,const Layout& current,bool saving){
    QDialog d(parent);
    d.setWindowTitle(saving?"另存版式模板":"套用版式模板");d.setObjectName("templateDialog");
    auto* col=column(&d,0,0);
    auto* header=panel();auto* title=row(header,12,9);
    title->addWidget(glyph("layout","#12796d",23));title->addWidget(text(d.windowTitle(),"heading"));
    title->addWidget(contextHelp(&d,"复用版式模板"));title->addStretch();
    title->addWidget(text(".mylayout","badge"));col->addWidget(header);col->addWidget(divider());
    auto* body=row(nullptr,0,0);auto* drawing=new SheetDrawing;body->addWidget(drawing,1);
    auto* side=panel();side->setFixedWidth(300);auto* controls=column(side,16,10);
    body->addWidget(side);col->addLayout(body,1);
    auto box=[](const char* id){
        auto* b=new QComboBox;b->setObjectName(id);
        b->setMinimumContentsLength(5);
        b->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        b->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);return b;
    };
    auto* choice=box("templateSource");auto* file=button("打开模板文件","folder");
    auto* binding=box("templateInset");auto* sourceTitle=text("副图使用","label");
    QVector<LayoutTemplate> designs;
    if(!saving){
        controls->addWidget(text("借用其他地图的版式","label"));
        for(int i=0;i<scene.mapCount();++i){
            const auto& m=mapAt(scene,i);
            if(i==scene.mapIndex||m.printLayout.isEmpty())continue;
            auto opt=readLayout(m.printLayout);
            if(opt.plain)continue;
            choice->addItem(m.mapName);
            designs<<readLayoutTemplate(makeLayoutTemplate(opt));
        }
        choice->setPlaceholderText("暂无其他已保存的版式");choice->setEnabled(!designs.isEmpty());
        controls->addWidget(choice);controls->addWidget(file);controls->addWidget(divider());
    }else{
        choice->setParent(&d);choice->hide();file->setParent(&d);file->hide();
        controls->addWidget(text("保存到模板","label"));
        controls->addWidget(text("纸张和方向、图框位置、配色与字体、图例样式、指北针、比例尺和空白文本框。","",true));
        controls->addWidget(divider());
        designs<<readLayoutTemplate(makeLayoutTemplate(current));
    }
    auto* summary=text({},"label",true);controls->addWidget(summary);
    controls->addWidget(sourceTitle);
    binding->addItem("局部放大本图",QString{});
    for(int i=0;i<scene.mapCount();++i){
        const auto& m=mapAt(scene,i);
        if(i!=scene.mapIndex)binding->addItem("地图 · "+m.mapName,m.mapId.toString());
        if(!m.relief["source"].toString().isEmpty())
            binding->addItem("立体地形 · "+m.mapName,QString("terrain/")+(i==scene.mapIndex?QString{}:m.mapId.toString()));
    }
    binding->addItem("不使用副图","off");controls->addWidget(binding);
    auto* tip=text({},"muted",true);controls->addWidget(tip);
    controls->addStretch();
    auto* details=text(saving?"地图、源路径、图层编号、署名、地名和说明文字均不写入模板。":
        "沿用当前地图的标题、内容、图例条目和范围。手工标注会保留，套用后请检查位置。可用 Ctrl+Z 撤销。","muted",true);
    controls->addWidget(details);col->addWidget(divider());
    auto* base=panel();auto* actions=row(base,12,8);
    auto* cancel=button("取消");auto* use=button(saving?"选择保存位置":"套用到当前地图",{},"primary");
    actions->addStretch();actions->addWidget(cancel);actions->addWidget(use);col->addWidget(base);
    auto index=[&]{return saving?0:choice->currentIndex();};
    auto update=[&]{
        int i=index();bool available=i>=0&&i<designs.size();
        use->setEnabled(available);
        if(!available){
            sourceTitle->hide();binding->hide();
            summary->setText("选择一个 .mylayout 文件");
            tip->setText("也可先在其他地图保存布局，再直接套用。左侧显示当前版式。");
            auto local=readLayoutTemplate(makeLayoutTemplate(current));
            drawing->setDesign(local,local.insetKind,local.style.inset);
            return;
        }
        const auto& spec=designs.at(i);const auto& page=spec.style;
        const auto mm=sheetMM(page);
        summary->setText(QString("%1 × %2 mm   ·   %3 个文本框").arg(mm.width(),0,'g',5).arg(mm.height(),0,'g',5).arg(page.notes.size()));
        binding->setVisible(!saving&&page.inset);sourceTitle->setVisible(!saving&&page.inset);
        auto data=binding->currentData().toString();
        auto kind=saving?spec.insetKind:data.startsWith("terrain/")?"terrain":data.isEmpty()?"detail":"map";
        drawing->setDesign(spec,kind,page.inset&&(saving||data!="off"));
        QStringList notes;
        if(page.inset){
            auto name=spec.insetKind=="map"?"对照地图":spec.insetKind=="terrain"?"立体地形":"局部放大";
            notes<<QString("原版式含%1。").arg(name);
            if(!saving&&(kind!=spec.insetKind||data=="off"))notes<<"副图来源已更换，请核对图注。";
            if(saving)notes<<"副图来源在套用时选择。";
        }
        if(!saving&&page.notes.size()>current.notes.size())notes<<"新增的文本框为空，双击可填写。";
        if(!saving&&current.notes.size()>page.notes.size())notes<<"多余的原文本框会保留，请检查排布。";
        tip->setText(notes.join(""));
    };
    auto select=[&]{
        int i=index();QSignalBlocker lock(binding);
        int row=0;
        if(i>=0&&i<designs.size()){
            const auto kind=designs.at(i).insetKind;
            for(int n=1;n<binding->count()-1;++n){
                auto value=binding->itemData(n).toString();
                if(kind=="terrain"&&value.startsWith("terrain/")){
                    if(!row||value=="terrain/")row=n;
                }else if(kind=="map"&&!value.startsWith("terrain/")&&!row)row=n;
            }
        }
        binding->setCurrentIndex(row);update();
    };
    QObject::connect(choice,&QComboBox::currentIndexChanged,&d,select);
    QObject::connect(binding,&QComboBox::currentIndexChanged,&d,update);
    const auto filter=QStringLiteral("MYGIS 版式模板 (*.mylayout)");
    QObject::connect(file,&QPushButton::clicked,&d,[&]{
        const auto path=QFileDialog::getOpenFileName(&d,"打开版式模板",folder(),filter);
        if(path.isEmpty())return;
        guard(&d,[&]{
            designs<<loadLayoutTemplate(path);
            choice->addItem(icon("folder"),QFileInfo(path).fileName());choice->setEnabled(true);
            choice->setCurrentIndex(choice->count()-1);remember(path);
        });
    });
    std::optional<Layout> result;
    QObject::connect(cancel,&QPushButton::clicked,&d,&QDialog::reject);
    QObject::connect(use,&QPushButton::clicked,&d,[&]{
        guard(&d,[&]{
            if(saving){
                auto path=newFile(&d,"保存版式模板",suggestFile("地图版式","mylayout",folder()),filter);
                if(path.isEmpty())return;
                saveLayoutTemplate(current,path);remember(path);
            }else if(index()>=0){
                auto ref=binding->currentData().toString();const bool terrain=ref.startsWith("terrain/");
                result=applyTemplate(current,designs.at(index()),QUuid(terrain?ref.mid(8):ref),terrain,ref!="off");
            }
            d.accept();
        });
    });
    select();d.resize(QSize(860,526).boundedTo(d.screen()->availableGeometry().size()-QSize(34,68)));
    d.exec();return result;
}
} // namespace mygis
