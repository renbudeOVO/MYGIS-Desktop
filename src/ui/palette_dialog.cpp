#include "ui/dialogs.h"
#include "ui/jobs.h"
#include "ui/map_preview.h"
#include "ui/widgets.h"
#include "map/cartography.h"
#include "core/maps.h"
#include <QButtonGroup>
#include <QCheckBox>
#include <QDialog>
#include <QGridLayout>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QScrollArea>
#include <QTabBar>
#include <QTabWidget>
#include <QLabel>
#include <array>

namespace mygis {
namespace {
// A thumbnail uses the same seven base colors and categorical route strokes
// as the actual preset. No raster icons or network requests are involved.
class ThemeTile final:public QAbstractButton{
    MapTheme sample;
public:
    ThemeTile(const MapTheme& theme):sample(theme){
        setObjectName("theme-"+theme.id);setToolTip(theme.summary);
        setAccessibleName(theme.title);setCursor(Qt::PointingHandCursor);setCheckable(true);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);setFixedHeight(94);
        setFocusPolicy(Qt::StrongFocus);setText(theme.title);
    }
    QSize sizeHint()const override{return {142,94};}
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        auto frame=QRectF(rect()).adjusted(1,1,-1,-1);
        p.setPen(Qt::NoPen);p.setBrush(isChecked()?QColor("#e8f6f1"):QColor("#ffffff"));p.drawRoundedRect(frame,8,8);
        QPainterPath clip;clip.addRoundedRect(QRectF(2,2,width()-4,62),7,7);
        clip.addRect(QRectF(2,50,width()-4,14));clip.setFillRule(Qt::WindingFill);
        p.save();p.setClipPath(clip);p.scale(width()/150.,1.);
        p.fillRect(0,0,150,64,sample.paper);
        p.setBrush(sample.park);p.drawEllipse(QRectF(-15,18,76,65));p.drawEllipse(QRectF(72,-37,96,62));
        p.save();p.translate(75,33);p.rotate(-25);
        for(int j=-4;j<5;++j)for(int i=-5;i<6;++i){
            int x=i*18,y=j*14;
            if((i<-2&&j>=0)||(i>=2&&j<-1))continue;
            p.fillRect(x,y,18,14,sample.street);
            p.fillRect(x+1,y+1,16,12,sample.land);
            p.fillRect(x+3,y+3,5,8,sample.building);p.fillRect(x+10,y+3,5,5,sample.building);
        }
        p.restore();
        QPainterPath river;river.moveTo(-7,51);river.cubicTo(46,-15,99,85,162,21);
        p.setPen(QPen(sample.water,14,Qt::SolidLine,Qt::RoundCap));p.setBrush(Qt::NoBrush);p.drawPath(river);
        QPolygonF line{{-5,32},{28,17},{49,17},{83,48},{108,48},{157,24}};
        p.setPen(QPen(sample.paper,6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.drawPolyline(line);
        p.setPen(QPen(sample.lines.first(),3.2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.drawPolyline(line);
        p.setPen(QPen(sample.paper,1.65));p.setBrush(sample.accent);
        for(int i=1;i<=4;++i)p.drawEllipse(line.at(i),3.5,3.5);
        p.restore();
        p.setPen(QPen(QColor(isChecked()?"#008674":underMouse()||hasFocus()?"#77b8ae":"#dce5e6"),isChecked()?2.:1.));
        p.setBrush(Qt::NoBrush);p.drawRoundedRect(frame,8,8);
        auto f=font();f.setPixelSize(13);f.setWeight(isChecked()?QFont::DemiBold:QFont::Normal);p.setFont(f);
        p.setPen(QColor(isChecked()?"#086c5f":"#243e46"));
        p.drawText(QRect(10,63,width()-26,28),Qt::AlignLeft|Qt::AlignVCenter,sample.title);
        if(isChecked()){
            p.setBrush(QColor("#0a8a76"));p.setPen(Qt::NoPen);p.drawEllipse(QPoint(width()-16,77),8,8);
            p.setPen(QPen(Qt::white,1.6,Qt::SolidLine,Qt::RoundCap));
            p.drawPolyline(QPolygonF{{width()-20.,77.},{width()-17.,80.},{width()-12.,74.}});
        }
    }
};
struct SwatchSpec{const char* name;QColor MapTheme::*member;};
constexpr std::array<SwatchSpec,8> swatches{{
    {"背景",&MapTheme::paper},{"地块",&MapTheme::land},{"水系",&MapTheme::water},{"绿地",&MapTheme::park},
    {"道路",&MapTheme::street},{"建筑",&MapTheme::building},{"文字",&MapTheme::ink},{"强调",&MapTheme::accent}
}};
class PaletteDialog final:public QDialog{
    const Project& scene;
    MapPreview* preview;
    QCheckBox *visible,*keep,*readable;
    QButtonGroup* themes;
    QLabel *hint,*info;
    QVector<ColorChip*> colors;
    QMap<QUuid,QComboBox*> roles;
    QJsonObject plan;
    bool setup=true;
    MapTheme readTheme()const{
        auto t=mapThemes().at(themes->checkedId());
        for(int i=0;i<colors.size();++i)t.*(swatches[size_t(i)].member)=colors.at(i)->color();
        return t;
    }
    ThemeOptions readOptions()const{
        ThemeOptions options;
        options.visibleOnly=visible->isChecked();options.keepCategories=keep->isChecked();options.legibility=readable->isChecked();
        for(auto it=roles.cbegin();it!=roles.cend();++it)options.role[it.key()]=it.value()->currentData().toString();
        return options;
    }
    void updatePreview(){
        if(setup)return;
        const auto t=readTheme();
        hint->setText(t.summary+"  ·  下方色块可单独调整");
        Project copy=scene;applyTheme(copy,t,readOptions());
        preview->updateScene(copy);
    }
    void pick(int i,bool restore=false){
        setup=true;
        const auto& style=mapThemes().at(i);
        themes->button(i)->setChecked(true);
        for(int k=0;k<colors.size();++k){
            const auto& item=swatches[size_t(k)];
            QColor color(restore?plan["c"+QString::number(k)].toString():QString{});
            if(!color.isValid())color=style.*(item.member);
            colors.at(k)->setColor(color);
        }
        setup=false;updatePreview();
    }
    QVBoxLayout* page(QTabWidget* tabs,const QString& title){
        auto* scroll=new QScrollArea;scroll->setFrameShape(QFrame::NoFrame);scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* inner=panel();auto* col=column(inner,14,10);
        scroll->setWidget(inner);tabs->addTab(scroll,title);return col;
    }
    void themePage(QTabWidget* tabs){
        auto* col=page(tabs,"选择主题");
        themes=new QButtonGroup(this);themes->setExclusive(true);
        auto* tiles=new QGridLayout;tiles->setSpacing(8);
        int i=0;
        for(const auto& style:mapThemes()){
            auto* card=new ThemeTile(style);
            themes->addButton(card,i);tiles->addWidget(card,i/2,i%2);++i;
        }
        col->addLayout(tiles);hint=text("","muted",true);col->addWidget(hint);col->addWidget(divider());
        auto* grid=new QGridLayout;grid->setHorizontalSpacing(6);grid->setVerticalSpacing(6);
        grid->setColumnStretch(1,1);grid->setColumnStretch(3,1);
        i=0;
        for(const auto& spec:swatches){
            auto* b=new ColorChip(spec.name,QColor("#ffffff"));b->setObjectName("themeColor");
            colors<<b;grid->addWidget(text(spec.name,"muted"),i/2,2*(i%2));grid->addWidget(b,i/2,2*(i%2)+1);
            connect(b,&ColorChip::changed,this,&PaletteDialog::updatePreview);++i;
        }
        col->addLayout(grid);
        auto* reset=button("恢复本主题默认配色",{},"link");
        col->addWidget(reset);col->addStretch();
        connect(reset,&QPushButton::clicked,this,[this]{pick(themes->checkedId());});
        connect(themes,&QButtonGroup::idClicked,this,[this](int i){pick(i);});
    }
    void rolePage(QTabWidget* tabs){
        auto* col=page(tabs,"图层用途");
        col->addWidget(text("根据名称和类型推测，识别有误时可修改。选择「保持原样」可保护单个图层的配色。","muted",true));
        const QList<QPair<QString,QString>> choices{
            {"keep","保持原样"},{"water","水系"},{"park","绿地"},{"street","道路"},{"building","建筑"},
            {"land","地块"},{"contour","等高线"},{"route","线路"},{"label","文字"},{"accent","强调对象"},{"thematic","专题数据"}};
        for(const auto& layer:scene.layers){
            auto* r=row();auto* name=text(fontMetrics().elidedText(layer.name,Qt::ElideMiddle,141),layer.shown()?"label":"muted");
            name->setToolTip(layer.name);name->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            r->addWidget(name,1);auto* choice=new QComboBox;choice->setFixedWidth(140);
            choice->setObjectName("role-"+layer.id.toString(QUuid::WithoutBraces));
            if(layer.raster){
                choice->addItem("保持原样","keep");
                if(layer.rasterStyle.mode=="relief")choice->addItem("高程配色","relief");
            }else for(const auto& [id,label]:choices)choice->addItem(label,id);
            auto use=plan["roles"].toObject()[layer.id.toString()].toString(guessRole(layer));
            choose(choice,use);roles[layer.id]=choice;
            r->addWidget(choice);col->addLayout(r);
            connect(choice,&QComboBox::currentIndexChanged,this,&PaletteDialog::updatePreview);
        }
        col->addStretch();
    }
public:
    PaletteDialog(QWidget* parent,const Project& project):QDialog(parent),scene(project),plan(scene.colorPlan){
        setObjectName("paletteDialog");setWindowTitle("整图配色  ·  "+scene.mapName);
        setWindowFlags(windowFlags()|Qt::WindowMaximizeButtonHint);
        auto* outer=column(this,0,0);
        auto* bar=panel();auto* header=row(bar,12,9);
        header->addWidget(glyph("palette","#0c786b",22));header->addWidget(text("整图配色","heading"));
        header->addWidget(text(fontMetrics().elidedText(scene.mapName,Qt::ElideMiddle,230),"badge"));
        header->addWidget(contextHelp(this,"整图配色与符号"));
        header->addStretch();auto* gray=new QCheckBox("灰度预览");header->addWidget(gray);
        gray->setToolTip("只影响预览。需要黑白输出时，请在制图排版中选择灰度。");
        auto* prior=button("按住看原图");header->addWidget(prior);outer->addWidget(bar);outer->addWidget(divider());
        auto* body=row(nullptr,0,0);outer->addLayout(body,1);
        auto* tabs=new QTabWidget;tabs->setDocumentMode(true);tabs->setObjectName("themeTabs");
        tabs->setFixedWidth(358);tabs->tabBar()->setObjectName("studioSelector");tabs->tabBar()->setExpanding(true);
        themePage(tabs);rolePage(tabs);body->addWidget(tabs);body->addWidget(divider(true));
        auto* right=column(nullptr,0,0);preview=new MapPreview;right->addWidget(preview,1);
        auto* control=panel();auto* lines=column(control,11,7);
        auto* opts=row(nullptr,0,8);
        visible=new QCheckBox("只改可见层");visible->setChecked(plan["visible"].toBool(true));
        keep=new QCheckBox("保留分类色");keep->setChecked(plan["keep"].toBool(false));
        readable=new QCheckBox("增强标注和线路");readable->setChecked(plan["readable"].toBool(true));
        readable->setToolTip("统一文字、光晕与描边颜色，并给线路加外描边。");
        for(auto* toggle:{visible,keep,readable}){
            opts->addWidget(toggle);connect(toggle,&QCheckBox::toggled,this,&PaletteDialog::updatePreview);
        }
        opts->addStretch();auto* fit=tool("zoom","复位","还原预览视野");opts->addWidget(fit);lines->addLayout(opts);
        info=text("","muted",true);info->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        lines->addWidget(info);right->addWidget(control);body->addLayout(right,1);
        outer->addWidget(divider());auto* foot=panel();auto* actions=row(foot,12,7);
        actions->addWidget(text("主题只调整显示，应用后可用 Ctrl+Z 撤销。","muted"));actions->addStretch();
        auto* cancel=button("取消");auto* copy=button("应用到副本","maps");auto* use=button("应用到当前地图",{},"primary");
        copy->setEnabled(scene.mapCount()<MaxMaps);
        for(auto* b:{cancel,copy,use})actions->addWidget(b);
        for(auto* b:findChildren<QPushButton*>())b->setAutoDefault(false);
        outer->addWidget(foot);
        connect(copy,&QPushButton::clicked,this,[this]{done(31);});
        connect(use,&QPushButton::clicked,this,&QDialog::accept);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(gray,&QCheckBox::toggled,preview,&MapPreview::grayscale);
        connect(prior,&QPushButton::pressed,this,[this]{preview->updateScene(scene);});
        connect(prior,&QPushButton::released,this,&PaletteDialog::updatePreview);
        connect(fit,&QToolButton::clicked,preview,&MapPreview::reset);
        connect(preview,&MapPreview::finished,this,[this](int,const QStringList& errors){
            info->setText(errors.isEmpty()?"识别错了图层？在左侧「图层用途」修改。滚轮缩放，拖动查看细节。":errors.join("  "));
        });
        int selected=0;
        for(int i=0;i<mapThemes().size();++i)if(mapThemes()[i].id==plan["id"].toString())selected=i;
        resize(QSize(1110,760).boundedTo(screen()->availableGeometry().size()-QSize(48,70)));pick(selected,true);
    }
    void apply(Project& project,bool copy){
        const auto t=readTheme();
        const auto opt=readOptions();
        if(copy)appendMap(project,availableMapName(project,project.mapName.left(45)+" · "+t.title),true);
        applyTheme(project,t,opt);
        QJsonObject savedRoles;
        for(auto it=opt.role.cbegin();it!=opt.role.cend();++it)savedRoles[it.key().toString()]=it.value();
        QJsonObject saved{{"id",t.id},{"visible",opt.visibleOnly},{"keep",opt.keepCategories},
                          {"readable",opt.legibility},{"roles",savedRoles}};
        for(int i=0;i<colors.size();++i)saved["c"+QString::number(i)]=colors.at(i)->color().name();
        project.colorPlan=saved;
    }
};
}
bool mapPaletteDialog(QWidget* parent,Project& scene){
    PaletteDialog dialog(parent,scene);
    const auto result=dialog.exec();
    if(result==QDialog::Accepted||result==31){dialog.apply(scene,result==31);return true;}
    return false;
}
}
