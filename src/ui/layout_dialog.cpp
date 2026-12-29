#include "ui/dialogs.h"
#include "ui/widgets.h"
#include "ui/jobs.h"
#include "ui/layout_canvas.h"
#include "ui/layout_check_dialog.h"
#include <QScrollBar>
#include "ui/compact_fields.h"
#include "ui/label_dialog.h"
#include "ui/template_dialog.h"
#include "ui/book_dialog.h"
#include "ui/map_preview.h"
#include "map/symbols.h"
#include "map/series.h"
#include "core/maps.h"
#include <QCheckBox>
#include <QButtonGroup>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QMenu>
#include <QFileInfo>
#include <QFontComboBox>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPlainTextEdit>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QElapsedTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <functional>
namespace mygis {
namespace {
QIcon diagram(const QString& id){
    QPixmap pm(108,74);pm.fill(Qt::transparent);
    QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Qt::white);p.setPen(QPen(QColor("#809b9d"),2));p.drawRoundedRect(2,2,104,70,4,4);
    auto item=[&](QRectF r,QString color){p.fillRect(r,QColor(color));};
    item({10,9,56,5},"#087568");
    auto map=[&](QRectF r){
        item(r,"#addace");
        p.setPen(QPen(QColor("#ffffff"),3.4));p.drawLine(r.bottomLeft()+QPointF(0,-5),r.topRight()+QPointF(0,7));
    };
    if(id=="atlas"){map({10,20,61,43});item({77,20,21,43},"#b9cdd7");}
    else if(id=="edge"){map({9,9,90,55});item({14,14,42,6},"#086859");item({78,16,15,39},"#eef3f3");}
    else if(id=="report"){map({10,19,88,34});item({10,56,88,7},"#b9cdd7");}
    else{map({10,19,42,34});map({56,19,42,34});item({10,56,88,7},"#b9cdd7");}
    p.end();pm.setDevicePixelRatio(2);return QIcon(pm);
}
QComboBox* combo(const char* name,QList<QPair<QString,QVariant>> spec={}){
    auto* b=new QComboBox;b->setObjectName(name);b->setMinimumContentsLength(3);
    b->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    b->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    for(const auto& [label,data]:spec)b->addItem(label,data);
    return b;
}
QDoubleSpinBox* number(QString name,double minimum,double maximum,double step,int decimals,QString suffix={}){
    auto* box=new CompactDouble;box->setObjectName(name);box->setDecimals(decimals);box->setRange(minimum,maximum);
    box->setSingleStep(step);box->setSuffix(suffix);box->setLocale(QLocale::c());box->setKeyboardTracking(false);
    return box;
}
QFormLayout* form(QVBoxLayout* host){
    auto* grid=new QFormLayout;grid->setHorizontalSpacing(8);grid->setVerticalSpacing(7);
    grid->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);host->addLayout(grid);return grid;
}
QLineEdit* edit(const char* id,const QString& hint,int length){
    auto* box=new QLineEdit;box->setObjectName(id);box->setMaxLength(length);box->setPlaceholderText(hint);return box;
}
QIcon keyIcon(const LegendRow& row,const Project& project){
    QPixmap pm(66,34);pm.fill(Qt::transparent);QPainter p(&pm);const auto& e=row.entry;
    if(!e.ramp.isEmpty()){
        QLinearGradient g(1,0,65,0);
        for(int i=0;i<e.ramp.size();++i)g.setColorAt(i/double(std::max(1,int(e.ramp.size()-1))),e.ramp[i]);
        p.fillRect(QRect(0,6,66,22),g);
    }else if(e.kind>=0){
        for(const auto& l:project.layers)if(l.id==row.layer){
            auto s=l.symbol;if(l.raster){s.outline=0;s.fill=1;}
            if(e.color.lightness()>220)p.fillRect(pm.rect(),QColor("#b6c8ca"));
            paintKey(p,QRectF(3,1,60,32),e.kind,s,e.color);break;
        }
    }else return icon("layers","#447e72");
    p.end();pm.setDevicePixelRatio(2.);return QIcon(pm);
}
// Keep the sheet steady while the selection changes, even on compact screens.
class PageHint final:public QLabel{
    QString full,brief;
    void reflow(){
        const auto fm=fontMetrics();
        auto choice=fm.horizontalAdvance(full)<=width()?full:brief;
        QLabel::setText(fm.elidedText(choice,Qt::ElideRight,width()));
    }
    void resizeEvent(QResizeEvent* e)override{QLabel::resizeEvent(e);reflow();}
public:
    PageHint(){
        setObjectName("muted");setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);setFixedHeight(30);
    }
    void explain(QString message,QString shortForm){
        full=std::move(message);brief=std::move(shortForm);setToolTip(full);setAccessibleName(full);reflow();
    }
};
struct Preview {LayoutResult result;QString error;int revision=0;};
class Editor final:public QDialog{
    const Project& scene;
    Layout opt;
    QString focus="title";
    QVector<Layout> undoStack,redoStack;
    QElapsedTimer mergeClock;
    QString merged;
    LayoutCanvas* canvas;
    QTabWidget* tabs;
    QToolButton *undoButton,*redoButton,*addText,*panMap,*adjustMarks,*manageMarks;
    QPushButton *save,*exportButton,*locateButton,*removeText;
    PageHint* feedback;
    QLabel *status,*zoomLabel,*note,*legendCount;
    QComboBox *format,*dpi,*paper,*orientation,*scheme,*scope,*grid,*northStyle,*scaleStyle,*insetSource;
    QComboBox *element,*alignment,*columns;
    QFontComboBox* font;
    QLineEdit *title,*subtitle,*byline,*legendTitle,*insetTitle;
    QPlainTextEdit *annotation,*bodyText;
    QButtonGroup* presets;
    QCheckBox *labels,*selected,*grayscale,*frame,*ratio,*count,*legendOn,*northOn,*scaleOn,*insetOn;
    QCheckBox *enabled,*bold,*back,*locator,*link,*snap,*wideRamp;
    ColorChip *paperInk,*accent,*pageBackground,*fontInk,*legendPaper;
    QDoubleSpinBox *typeSize,*legendSize,*legendOpacity,*gap,*enlarge;
    QDoubleSpinBox *position[4]{};
    QWidget *typePanel,*northPanel,*scalePanel,*insetPanel,*legendLink,*decoration,*placement;
    QListWidget* list;
    QVector<LegendRow> rows;
    QFutureWatcher<Preview> watcher;
    std::shared_ptr<LayoutCache> cache=std::make_shared<LayoutCache>();
    TaskPtr token;
    QTimer pending;
    int revision=0;
    bool syncing=true,working=false;
    QSpinBox* targetScale;
    QPushButton *book,*areas,*inspect;
    QVector<LayoutCheck> checks;
    QImage proof;
    QStringList lastWarnings;
    QString lastError;
    QRectF displayed;
    QStringList ids{"atlas","edge","report","compare"};
    QVector<std::function<void()>> syncFields;
    QVBoxLayout* tab(const QString& name,QWidget** widget=nullptr){
        auto* page=new QScrollArea;page->setWidgetResizable(true);page->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        page->setFrameShape(QFrame::NoFrame);
        auto* inner=panel();auto* layout=column(inner,13,9);
        page->setWidget(inner);tabs->addTab(page,name);if(widget)*widget=inner;return layout;
    }
    QCheckBox* toggle(QString caption,bool Layout::*member,const char* id=""){
        auto* b=new QCheckBox(caption);b->setObjectName(id);
        syncFields<<[this,b,member]{b->setChecked(opt.*member);};
        connect(b,&QCheckBox::toggled,this,[this,b,member]{change([&]{opt.*member=b->isChecked();});});
        return b;
    }
    void field(QLineEdit* box,QString Layout::*member,QString name){
        syncFields<<[this,box,member]{if(box->text()!=opt.*member)box->setText(opt.*member);};
        connect(box,&QLineEdit::textChanged,this,[this,box,member,name]{
            change([&]{opt.*member=box->text();},name,false);
        });
    }
    void chip(ColorChip* box,QColor Layout::*member){
        syncFields<<[this,box,member]{box->setColor(opt.*member);};
        connect(box,&ColorChip::changed,this,[this,member,box]{change([&]{opt.*member=box->color();});});
    }
    bool busy()const{return working||pending.isActive();}
    void controls(){
        undoButton->setEnabled(!undoStack.isEmpty());redoButton->setEnabled(!redoStack.isEmpty());
        exportButton->setEnabled(!busy()&&lastError.isEmpty()&&(!opt.plain||!scene.crs.isEmpty()));
        save->setEnabled(!busy()&&lastError.isEmpty());
        book->setEnabled(!busy()&&lastError.isEmpty()&&!opt.plain);
        areas->setEnabled(!busy()&&lastError.isEmpty()&&!opt.plain);
        inspect->setEnabled(!busy()&&lastError.isEmpty()&&!opt.plain&&!proof.isNull());
    }
    void request(){
        ++revision;
        if(token)token->stop=true;
        pending.start(75);controls();
        status->setText("正在更新预览…");
        opt.entryCount=int(arrangeLegend(rows,opt).size());
        canvas->invalidateLabels();
        canvas->setPage(opt,focus);
    }
    void change(const std::function<void()>& edit,QString key={},bool sync=true){
        if(syncing)return;
        auto old=opt;edit();
        if(layoutJson(old)==layoutJson(opt))return;
        if(key.isEmpty()||key!=merged||!mergeClock.isValid()||mergeClock.elapsed()>680){
            undoStack<<std::move(old);
            if(undoStack.size()>80)undoStack.removeFirst();
        }
        merged=key;mergeClock.restart();redoStack.clear();
        opt.entryCount=int(arrangeLegend(rows,opt).size());
        if(sync)refresh();else{syncing=true;updatePosition();syncing=false;}
        request();
    }
    void history(bool redo){
        auto& from=redo?redoStack:undoStack;
        if(from.isEmpty())return;
        auto& to=redo?undoStack:redoStack;
        to<<opt;opt=from.takeLast();merged.clear();
        stopModes();refresh();refreshLegend();request();
    }
    void stopModes(){
        QSignalBlocker lock(panMap);panMap->setChecked(false);
        QSignalBlocker marks(adjustMarks);adjustMarks->setChecked(false);
        canvas->adjustLabels(false);
        canvas->navigate(false);canvas->locate(false);
        if(locateButton){QSignalBlocker other(locateButton);locateButton->setChecked(false);}
        feedback->explain("拖动元素或边框   ·   双击编辑   ·   方向键微调   ·   右键平移页面","拖动调整 · 双击编辑");
    }
    void start(){
        if(working)return;
        token=std::make_shared<Task>();working=true;
        auto bounds=canvas->pageBounds();
        const auto edge=std::clamp(qRound(std::max(bounds.width(),bounds.height())*devicePixelRatioF()*1.45),1250,2500);
        watcher.setFuture(QtConcurrent::run([input=scene,o=opt,edge,job=token,cache=cache,index=revision]{
            TaskScope scope(job.get());Preview p;p.revision=index;
            try{p.result=layoutSample(input,o,edge,cache.get());}
            catch(const std::exception& e){p.error=QString::fromUtf8(e.what());}
            return p;
        }));
    }
    void finish(){
        working=false;auto sample=watcher.result();
        if(sample.revision!=revision){if(!pending.isActive())pending.start(0);return;}
        lastError=sample.error;lastWarnings=sample.result.warnings;
        proof=sample.result.image;checks=sample.result.checks;
        auto observations=std::count_if(checks.cbegin(),checks.cend(),[](const auto& c){return c.level!=CheckLevel::Optional;});
        inspect->setText(observations?QString("排版检查 · %1").arg(observations):QString("排版检查"));
        inspect->setIcon(icon(observations?"info":"check",observations?"#a15411":"#08796c"));
        if(!lastError.isEmpty())status->setText("预览失败，检查范围和可见图层。");
        else{
            displayed=sample.result.mapView;
            if(rows.isEmpty()&&!sample.result.rows.isEmpty()){
                rows=sample.result.rows;opt.entryCount=int(arrangeLegend(rows,opt).size());
                refresh();refreshLegend();
            }
            auto size=outputPixels(opt);
            QString line=opt.plain?QString("带坐标输出  ·  长边 %1 px").arg(std::max(size.width(),size.height())):
                QString("%1 × %2 px").arg(size.width()).arg(size.height());
            if(sample.result.denominator>0)line+=QString("   ·   约 1 ∶ %1").arg(QLocale(QLocale::Chinese).toString(qRound64(sample.result.denominator)));
            if(!lastWarnings.isEmpty())line=lastWarnings.first();
            status->setText(line);
        }
        status->setToolTip(lastError.isEmpty()?lastWarnings.join("\n"):lastError);
        status->setStyleSheet(lastWarnings.isEmpty()&&lastError.isEmpty()?"color:#526d78;":"color:#a15411;");
        canvas->setPage(opt,focus);canvas->setResult(sample.result,lastError);controls();labelTip();
    }
    void buildPage(){
        auto* col=tab("版式");
        auto* sheet=row();
        paper=combo("layoutPaper",{{"A4","a4"},{"A3","a3"},{"A5","a5"},{"宽屏 16:9","slide"},{"方形","square"}});
        orientation=combo("layoutOrientation",{{"横向",false},{"纵向",true}});
        sheet->addWidget(paper,3);sheet->addWidget(orientation,2);col->addLayout(sheet);
        connect(paper,&QComboBox::currentIndexChanged,this,[this]{change([&]{
            opt.paper=paper->currentData().toString();opt.positions.clear();
        });});
        connect(orientation,&QComboBox::currentIndexChanged,this,[this]{change([&]{
            opt.portrait=orientation->currentData().toBool();opt.positions.clear();
        });});
        auto* contents=panel();auto* settings=column(contents,0,8);decoration=contents;col->addWidget(contents);
        auto* templates=row();
        auto* borrow=button("套用模板","folder","finderBack");
        auto* store=button("另存模板","save","finderBack");
        borrow->setToolTip("借用同一工程其他地图的布局，或打开 .mylayout 文件");
        store->setToolTip("只保存纸张、位置和样式，留给下一张地图");
        templates->addWidget(borrow,1);templates->addWidget(store,1);settings->addLayout(templates);
        connect(store,&QPushButton::clicked,this,[this]{
            guard(this,[&]{templateDialog(this,scene,opt,true);});
        });
        connect(borrow,&QPushButton::clicked,this,[this]{
            guard(this,[&]{
                auto design=templateDialog(this,scene,opt,false);
                if(!design)return;
                stopModes();focus.clear();
                change([&]{opt=*design;});refreshLegend();
            });
        });
        auto* diagrams=new QGridLayout;diagrams->setSpacing(6);settings->addLayout(diagrams);
        presets=new QButtonGroup(this);
        const QStringList names{"图册","大图","报告","双图"};
        for(int i=0;i<ids.size();++i){
            auto* b=button(names.at(i),{},"layoutTemplate");b->setIcon(diagram(ids[i]));b->setIconSize({49,34});
            b->setCheckable(true);b->setProperty("preset",ids[i]);b->setAccessibleName(names[i]);
            b->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
            b->setToolTip("切换版式会重新安排图框和元素的位置，可撤销。");
            presets->addButton(b,i);diagrams->addWidget(b,i/2,i%2);
        }
        connect(presets,&QButtonGroup::idClicked,this,[this](int i){
            change([&]{
                if(opt.insetTerrain)opt.insetMap={};
                setPreset(opt,ids.at(i));
                if(opt.preset=="compare"&&opt.insetMap.isNull()&&!scene.otherMaps.isEmpty()){
                    opt.insetMap=scene.otherMaps.first().mapId;
                    opt.matchExtent=!scene.otherMaps.first().crs.isEmpty()&&!scene.crs.isEmpty();
                }
                focus.clear();
            });
        });
        int terrain=-1;
        for(int i=0;i<scene.mapCount();++i){
            const auto& m=mapAt(scene,i);
            if(!m.relief["source"].toString().isEmpty()&&(terrain<0||i==scene.mapIndex))terrain=i;
        }
        if(terrain>=0){
            auto* contrast=button("平面与立体地形对照","cube","finderBack");
            contrast->setToolTip("用「立体地形」中保存的视角制作对照图，可在元素页更换来源。");
            settings->addWidget(contrast);
            connect(contrast,&QPushButton::clicked,this,[this,terrain]{
                change([&]{
                    setPreset(opt,"compare");opt.insetTerrain=true;opt.locator=true;
                    opt.insetMap=terrain==scene.mapIndex?QUuid{}:mapAt(scene,terrain).mapId;
                    opt.insetTitle.clear();opt.matchExtent=false;opt.ratio=true;focus.clear();
                });
            });
        }
        settings->addWidget(divider());
        title=edit("layoutTitle","地图标题",300);subtitle=edit("layoutSubtitle","副标题（选填）",420);
        byline=edit("layoutByline","作者、日期或数据来源（选填）",600);
        annotation=new QPlainTextEdit;annotation->setObjectName("layoutNote");annotation->setMaximumHeight(64);
        annotation->setPlaceholderText("地图说明（选填）");
        for(auto* e:{title,subtitle,byline})settings->addWidget(e);
        settings->addWidget(annotation);
        field(title,&Layout::title,"title");field(subtitle,&Layout::subtitle,"subtitle");field(byline,&Layout::byline,"byline");
        connect(annotation,&QPlainTextEdit::textChanged,this,[this]{change([&]{opt.annotation=annotation->toPlainText().left(3000);},"note",false);});
        settings->addWidget(divider());
        auto* checkGrid=new QGridLayout;checkGrid->setSpacing(10);
        legendOn=toggle("图例",&Layout::legend,"layoutHasLegend");
        northOn=toggle("指北针",&Layout::north,"layoutHasNorth");
        scaleOn=toggle("比例尺",&Layout::scale,"layoutHasScale");
        insetOn=toggle("副图",&Layout::inset,"layoutHasInset");
        frame=toggle("图廓线",&Layout::neatline);
        ratio=toggle("数字比例",&Layout::ratio);
        int index=0;
        for(auto* c:{legendOn,northOn,scaleOn,insetOn,frame,ratio}){
            checkGrid->addWidget(c,index/3,index%3);++index;
        }
        settings->addLayout(checkGrid);
        grid=combo("layoutGrid",{{"关闭坐标网",0},{"边缘刻度",1},{"十字丝",2},{"完整格网",3}});
        grid->setToolTip("坐标值使用当前地图的坐标系和单位。");
        scheme=combo("layoutScheme",{{"山水青",0},{"海图蓝",1},{"暖砂棕",2},{"暮色",3},{"铅灰",4}});
        auto* styleRow=row();styleRow->addWidget(grid);styleRow->addWidget(scheme);settings->addLayout(styleRow);
        connect(grid,&QComboBox::currentIndexChanged,this,[this]{change([&]{
            opt.coordinates=grid->currentIndex()>0;opt.grid=std::max(1,grid->currentIndex());
        });});
        connect(scheme,&QComboBox::currentIndexChanged,this,[this]{change([&]{
            opt.theme=scheme->currentIndex();opt.accent={};opt.paperColor={};opt.ink={};opt.legendColor={};
        });});
        col->addWidget(divider());
        col->addWidget(text("地图范围与内容","label"));
        scope=combo("layoutScope",{{"跟随当前地图视野",0},{"全部可见图层的范围",1},{"锁定当前版面范围",2}});
        auto* extentRow=row();extentRow->addWidget(scope,1);
        auto* fill=toggle("铺满图框",&Layout::fillFrame,"fillMapFrame");
        fill->setToolTip("保持比例并从中心裁切边缘，减少图框留白。指定比例后以比例为准。");
        extentRow->addWidget(fill);col->addLayout(extentRow);
        connect(scope,&QComboBox::currentIndexChanged,this,[this]{change([&]{
            opt.whole=scope->currentIndex()==1;
            if(scope->currentIndex()==2){
                opt.fixedView=displayed.isValid()?displayed:scene.view;opt.fixedCrs=scene.crs;
            }else{opt.fixedView={};opt.fixedCrs.clear();}
        });});
        auto* ratioRow=panel("ratioRow");auto* scaleEdit=row(ratioRow,0,5);
        scaleEdit->addWidget(text("出图比例","muted"));
        targetScale=new CompactInt;targetScale->setObjectName("pageScale");
        targetScale->setRange(0,1000000000);targetScale->setKeyboardTracking(false);
        targetScale->setPrefix("1 ∶ ");targetScale->setSpecialValueText("自动适配");
        targetScale->setGroupSeparatorShown(true);
        targetScale->setMinimumWidth(120);
        targetScale->setToolTip("输入分母，以图框中心的实际地面距离估算。平移保持比例，滚轮缩放恢复自由范围。设为 0 自动适配。");
        scaleEdit->addWidget(targetScale,1);
        auto* common=tool("chevron","常用","常用出图比例");
        auto* menu=new QMenu(common);
        for(int n:{0,500,1000,2000,5000,10000,25000,50000,100000,250000,500000,1000000}){
            auto label=n?QString("1 ∶ %1").arg(QLocale(QLocale::Chinese).toString(n)):QString("自动适配");
            menu->addAction(label,this,[this,n]{targetScale->setValue(n);});
        }
        common->setMenu(menu);common->setPopupMode(QToolButton::InstantPopup);
        scaleEdit->addWidget(common);col->addWidget(ratioRow);
        connect(targetScale,&QSpinBox::valueChanged,this,[this](int denominator){
            change([&]{opt.targetScale=denominator;},"scale-value");
        });
        auto* show=row();labels=toggle("标注",&Layout::labels);selected=toggle("选中高亮",&Layout::selected);
        grayscale=toggle("灰度输出",&Layout::grayscale,"pageGrayscale");
        show->addWidget(labels);show->addWidget(selected);show->addWidget(grayscale);col->addLayout(show);
        note=text({},"muted",true);col->addWidget(note);
        auto* design=panel();auto* designCol=column(design,0,7);design->setObjectName("pageColors");
        designCol->addWidget(divider());designCol->addWidget(text("自定义版面颜色","label"));
        auto* swatch=form(designCol);
        accent=new ColorChip("强调色",{},true);chip(accent,&Layout::accent);swatch->addRow("强调色",accent);
        pageBackground=new ColorChip("纸张颜色",{},true);chip(pageBackground,&Layout::paperColor);swatch->addRow("纸张",pageBackground);
        paperInk=new ColorChip("文字颜色",{},true);chip(paperInk,&Layout::ink);swatch->addRow("文字",paperInk);
        col->addWidget(design);col->addStretch();
    }
    void buildType(QVBoxLayout* col){
        typePanel=panel();auto* lines=column(typePanel,0,7);col->addWidget(typePanel);
        bodyText=new QPlainTextEdit;bodyText->setObjectName("layoutContent");bodyText->setMaximumHeight(78);
        bodyText->setPlaceholderText("输入该元素的文字");lines->addWidget(bodyText);
        connect(bodyText,&QPlainTextEdit::textChanged,this,[this]{
            if(syncing)return;
            auto limit=focus=="title"?300:focus=="subtitle"?420:focus=="byline"?600:3000;
            change([&]{changeItemText(opt,focus,bodyText->toPlainText().left(limit));},focus,false);
        });
        auto* f=form(lines);font=new QFontComboBox;font->setMinimumContentsLength(8);
        font->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        font->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);f->addRow("字体",font);
        typeSize=number("layoutFontSize",6,110,1,0);bold=new QCheckBox("加粗");back=new QCheckBox("衬底");
        auto* sizeRow=row();sizeRow->addWidget(typeSize);sizeRow->addWidget(bold);sizeRow->addWidget(back);
        f->addRow("字号",sizeRow);
        fontInk=new ColorChip("文字颜色",{},true);alignment=combo("layoutTextAlignment",{{"靠左",0},{"居中",1},{"靠右",2}});
        auto* styleRow=row();styleRow->addWidget(fontInk,3);styleRow->addWidget(alignment,2);f->addRow("颜色",styleRow);
        auto apply=[this]{
            change([&]{
                auto f=textFormat(opt,focus);f.family=font->currentFont().family();f.size=typeSize->value();
                f.bold=bold->isChecked();f.background=back->isChecked();f.alignment=alignment->currentIndex();
                f.color=fontInk->color();opt.fonts[focus]=f;
            },"letter-"+focus);
        };
        connect(font,&QFontComboBox::currentFontChanged,this,apply);
        connect(typeSize,&QDoubleSpinBox::valueChanged,this,apply);
        connect(bold,&QCheckBox::toggled,this,apply);connect(back,&QCheckBox::toggled,this,apply);
        connect(alignment,&QComboBox::currentIndexChanged,this,apply);connect(fontInk,&ColorChip::changed,this,apply);
    }
    void buildElements(){
        auto* col=tab("元素");
        element=combo("layoutElement");enabled=new QCheckBox("显示");enabled->setObjectName("layoutEnabled");
        auto* picker=row();picker->addWidget(element,1);picker->addWidget(enabled);col->addLayout(picker);
        connect(element,&QComboBox::currentIndexChanged,this,[this]{
            if(syncing)return;
            focus=element->currentData().toString();refresh();canvas->setPage(opt,focus);
        });
        connect(enabled,&QCheckBox::toggled,this,[this](bool v){change([&]{showPart(opt,focus,v);});});
        buildType(col);
        insetPanel=panel();auto* sub=column(insetPanel,0,6);col->addWidget(insetPanel);
        insetSource=combo("insetSource",{{"局部放大主图",QString{}}});
        for(int i=0;i<scene.mapCount();++i){
            const auto& which=mapAt(scene,i);
            if(which.mapId!=scene.mapId)insetSource->addItem("地图 · "+which.mapName,which.mapId.toString());
            if(!which.relief["source"].toString().isEmpty())
                insetSource->addItem("立体地形 · "+which.mapName,QString("terrain/")+(which.mapId==scene.mapId?QString{}:which.mapId.toString()));
        }
        sub->addWidget(text("副图来源","label"));sub->addWidget(insetSource);
        insetTitle=edit("insetTitle","图注，留空自动显示",200);sub->addWidget(insetTitle);field(insetTitle,&Layout::insetTitle,"insetTitle");
        connect(insetSource,&QComboBox::currentIndexChanged,this,[this]{change([&]{
            const auto source=insetSource->currentData().toString();
            opt.insetTerrain=source.startsWith("terrain/");
            opt.insetMap=QUuid(opt.insetTerrain?source.mid(8):source);opt.inset=true;
            if(opt.insetTerrain)opt.matchExtent=false;
        });});
        enlarge=number("insetZoom",1,50,.5,1," ×");
        locateButton=button("在主图上选位置","target");locateButton->setCheckable(true);
        auto* zoom=row();zoom->addWidget(enlarge);zoom->addWidget(locateButton);sub->addLayout(zoom);
        connect(enlarge,&QDoubleSpinBox::valueChanged,this,[this]{change([&]{opt.insetZoom=enlarge->value();},"zoom");});
        connect(locateButton,&QPushButton::toggled,this,[this](bool on){
            if(syncing)return;
            if(!on){stopModes();return;}
            if(!opt.inset)change([&]{opt.inset=true;});
            QSignalBlocker lock(panMap),marks(adjustMarks);
            panMap->setChecked(false);adjustMarks->setChecked(false);
            canvas->adjustLabels(false);canvas->locate(true);canvas->setFocus();
            feedback->explain("单击主图选择放大中心，按 Esc 取消。","点选放大中心");
        });
        locator=toggle("在主图上标记放大范围",&Layout::locator);sub->addWidget(locator);
        link=toggle("副图使用主图范围",&Layout::matchExtent,"linkFrames");sub->addWidget(link);
        sub->addWidget(text("想放入立体山体？先到地图上方「立体地形」保存视角，再从这里选择。插图的指北针与主图独立，比例尺只适用于主图。","muted",true));
        northPanel=panel();auto* n=column(northPanel,0,6);col->addWidget(northPanel);
        northStyle=combo("northStyle",{{"经典指北针",0},{"双色罗盘",1},{"经纬十字",2}});n->addWidget(northStyle);
        n->addWidget(text("按地图中心推算真北方向。坐标系不明时会自动隐藏。","muted",true));
        connect(northStyle,&QComboBox::currentIndexChanged,this,[this]{change([&]{opt.northStyle=northStyle->currentIndex();});});
        scalePanel=panel();auto* s=column(scalePanel,0,6);col->addWidget(scalePanel);
        scaleStyle=combo("scaleStyle",{{"交替方格",0},{"简约线段",1},{"主题色方格",2}});s->addWidget(scaleStyle);
        s->addWidget(toggle("显示数字比例尺",&Layout::ratio));
        s->addWidget(text("比例按主图中心估算，打印时请按原尺寸输出。","muted",true));
        connect(scaleStyle,&QComboBox::currentIndexChanged,this,[this]{change([&]{opt.scaleStyle=scaleStyle->currentIndex();});});
        legendLink=button("编辑图例条目","layers");col->addWidget(legendLink);
        connect(static_cast<QPushButton*>(legendLink),&QPushButton::clicked,this,[this]{tabs->setCurrentIndex(2);});
        placement=panel();auto* place=column(placement,0,9);col->addWidget(placement);
        place->addWidget(divider());place->addWidget(text("位置与尺寸    ·    毫米","label"));
        auto* bounds=new QGridLayout;bounds->setHorizontalSpacing(6);bounds->setVerticalSpacing(6);place->addLayout(bounds);
        bounds->setColumnStretch(1,1);bounds->setColumnStretch(3,1);
        const QStringList names{"左","上","宽","高"};
        for(int i=0;i<4;++i){
            position[i]=number("box"+QString::number(i),0,500,1,2);
            position[i]->setMinimumWidth(88);
            bounds->addWidget(text(names[i],"muted"),i/2,2*(i%2));bounds->addWidget(position[i],i/2,2*(i%2)+1);
            connect(position[i],&QDoubleSpinBox::valueChanged,this,[this,i](double v){
                if(syncing)return;
                auto current=boundsFor(focus);v*=sheetSize(opt).width()/sheetMM(opt).width();
                if(i==0)current.moveLeft(v);if(i==1)current.moveTop(v);
                if(i==2)current.setWidth(v);if(i==3)current.setHeight(v);
                change([&]{opt.positions[focus]=containPart(focus,current,opt);},"metric-"+focus);
            });
        }
        auto* align=row();
        for(auto alignmentName:QStringList{"左对齐","水平居中","右对齐"}){
            auto* buttonAlign=button(alignmentName,{},"segment");align->addWidget(buttonAlign,1);
            connect(buttonAlign,&QPushButton::clicked,this,[this,alignmentName]{change([&]{
                auto rect=boundsFor(focus);auto w=sheetSize(opt).width();
                rect.moveLeft(alignmentName=="左对齐"?40:alignmentName=="右对齐"?w-40-rect.width():(w-rect.width())/2);
                opt.positions[focus]=containPart(focus,rect,opt);
            });});
        }
        place->addLayout(align);
        auto* restore=button("恢复此元素的位置","refresh");place->addWidget(restore);
        connect(restore,&QPushButton::clicked,this,[this]{change([&]{opt.positions.remove(focus);});});
        removeText=button("删除文本框","trash","danger");place->addWidget(removeText);
        connect(removeText,&QPushButton::clicked,this,[this]{remove(focus);});
        place->addWidget(text("可直接拖动和缩放。按住 Alt 暂停吸附，按住 Shift 再按方向键可移动 10 格。","muted",true));
        col->addStretch();
    }
    QRectF boundsFor(const QString& key)const{
        for(const auto& part:layoutParts(opt))if(part.key==key)return part.bounds;
        return {};
    }
    void remove(QString key){
        if(key=="map"||key.isEmpty())return;
        change([&]{
            if(key.startsWith("text-")){
                opt.notes.removeIf([&](const LayoutNote& n){return n.key==key;});
                opt.positions.remove(key);opt.fonts.remove(key);opt.hidden.removeAll(key);focus="title";
            }else showPart(opt,key,false);
        });
    }
    void buildLegend(){
        auto* col=tab("图例");
        auto* top=row();top->addWidget(toggle("显示图例",&Layout::legend));top->addStretch();
        count=toggle("列出要素数量",&Layout::counts,"legendCounts");top->addWidget(count);col->addLayout(top);
        legendTitle=edit("legendTitle","图例标题（留空隐藏）",120);col->addWidget(legendTitle);
        field(legendTitle,&Layout::legendTitle,"legendTitle");
        auto* f=form(col);
        columns=combo("legendColumns",{{"自动",0}});
        for(int i=1;i<=6;++i)columns->addItem(QString("%1 列").arg(i),i);
        legendSize=number("legendFontSize",8,28,1,0);gap=number("legendGap",1.12,2.5,.1,2," ×");
        auto* arrangement=row();arrangement->addWidget(columns,3);arrangement->addWidget(legendSize,2);f->addRow("列数 / 字号",arrangement);
        legendPaper=new ColorChip("图例衬底",{},true);chip(legendPaper,&Layout::legendColor);
        legendOpacity=number("legendOpacity",0,100,5,0," %");
        auto* fill=row();fill->addWidget(legendPaper,3);fill->addWidget(legendOpacity,2);f->addRow("衬底",fill);
        f->addRow("行距",gap);
        wideRamp=toggle("色带两端标数值",&Layout::wideRamp,"legendWideRamp");
        wideRamp->setToolTip("连续色带按数据范围展开。改写过的条目或空间不足时保留短色带和文字。");
        col->addWidget(wideRamp);
        auto property=[this]{
            change([&]{
                opt.columns=columns->currentIndex();opt.legendSize=legendSize->value();
                opt.legendGap=gap->value();opt.legendOpacity=legendOpacity->value()/100.;
            },"legend-style");
        };
        connect(columns,&QComboBox::currentIndexChanged,this,property);
        for(auto* box:{legendSize,gap,legendOpacity})connect(box,&QDoubleSpinBox::valueChanged,this,property);
        col->addWidget(divider());
        auto* line=row();legendCount=text("图例条目","label");line->addWidget(legendCount);line->addStretch();
        for(auto action:QStringList{"全选","全不选","恢复"}){
            auto* b=button(action,{},"link");line->addWidget(b);
            connect(b,&QPushButton::clicked,this,[this,action]{
                change([&]{
                    opt.legendHidden.clear();
                    if(action=="全不选")for(const auto& r:std::as_const(rows))opt.legendHidden<<r.key;
                    else if(action=="恢复"){opt.legendOrder.clear();opt.aliases.clear();}
                });
                refreshLegend();
            });
        }
        col->addLayout(line);
        list=new QListWidget;list->setObjectName("legendEntries");list->setIconSize({33,17});
        list->setDragDropMode(QAbstractItemView::InternalMove);list->setDefaultDropAction(Qt::MoveAction);
        list->setEditTriggers(QAbstractItemView::DoubleClicked|QAbstractItemView::EditKeyPressed);
        list->setMinimumHeight(182);list->setSpacing(1);list->setAlternatingRowColors(true);
        col->addWidget(list,1);
        auto* move=row();auto* rename=button("改名称","edit");auto* up=button("上移","up");auto* down=button("下移","down");
        move->addWidget(rename);move->addWidget(up);move->addWidget(down);col->addLayout(move);
        col->addWidget(text("勾选要列出的条目，可拖动排序。只修改本张图例，不影响图层名称。","muted",true));
        connect(rename,&QPushButton::clicked,this,[this]{if(list->currentItem())list->editItem(list->currentItem());});
        for(auto* buttonMove:{up,down})connect(buttonMove,&QPushButton::clicked,this,[this,buttonMove,up]{
            int i=list->currentRow(),next=i+(buttonMove==up?-1:1);
            if(i<0||next<0||next>=list->count())return;
            syncing=true;
            auto* item=list->takeItem(i);list->insertItem(next,item);list->setCurrentRow(next);
            syncing=false;readLegend();
        });
        connect(list,&QListWidget::itemChanged,this,[this]{readLegend();});
        connect(list->model(),&QAbstractItemModel::rowsMoved,this,[this]{if(!syncing)readLegend();});
    }
    void readLegend(){
        if(syncing)return;
        change([&]{
            opt.legendOrder.clear();
            for(int i=0;i<list->count();++i){
                auto* item=list->item(i);auto id=item->data(Qt::UserRole).toString();
                opt.legendOrder<<id;opt.legendHidden.removeAll(id);
                if(item->checkState()!=Qt::Checked)opt.legendHidden<<id;
                auto value=item->text().simplified().left(180);
                auto source=item->data(Qt::UserRole+1).toString();
                if(value.isEmpty()||value==source.simplified()){
                    opt.aliases.remove(id);
                    if(value.isEmpty()){QSignalBlocker lock(list);item->setText(source);}
                }else opt.aliases[id]=value;
            }
        },"legend-item",false);
        legendCount->setText(QString("已选 %1 / %2").arg(opt.entryCount).arg(rows.size()));
    }
    void refreshLegend(){
        bool before=syncing;syncing=true;
        const auto selectedKey=list->currentItem()?list->currentItem()->data(Qt::UserRole).toString():QString{};
        list->clear();
        auto clean=opt;clean.aliases.clear();
        auto entries=arrangeLegend(rows,clean,true);
        wideRamp->setVisible(std::any_of(rows.cbegin(),rows.cend(),[](const auto& row){
            return !row.entry.lowLabel.isEmpty();
        }));
        for(const auto& row:entries){
            auto* item=new QListWidgetItem(keyIcon(row,scene),opt.aliases.value(row.key,row.entry.text),list);
            item->setFlags((item->flags()|Qt::ItemIsEditable|Qt::ItemIsUserCheckable|Qt::ItemIsDragEnabled)&~Qt::ItemIsDropEnabled);
            item->setCheckState(opt.legendHidden.contains(row.key)?Qt::Unchecked:Qt::Checked);
            item->setData(Qt::UserRole,row.key);item->setData(Qt::UserRole+1,row.entry.text);
            if(row.entry.kind==-1){auto boldFont=item->font();boldFont.setBold(true);item->setFont(boldFont);}
            item->setToolTip(row.entry.text+" · 双击改名");
            if(row.key==selectedKey)list->setCurrentItem(item);
        }
        if(list->count()&&list->currentRow()<0)list->setCurrentRow(0);
        legendCount->setText(QString("已选 %1 / %2").arg(opt.entryCount).arg(rows.size()));syncing=before;
    }
    void updatePosition(){
        const auto box=boundsFor(focus);
        const auto scale=sheetMM(opt).width()/sheetSize(opt).width();
        position[0]->setValue(box.x()*scale);position[1]->setValue(box.y()*scale);
        position[2]->setValue(box.width()*scale);position[3]->setValue(box.height()*scale);
    }
    void refresh(){
        syncing=true;
        for(auto& fn:syncFields)fn();
        choose(format,opt.format);choose(dpi,opt.dpi);choose(paper,opt.paper);choose(orientation,opt.portrait);
        scheme->setCurrentIndex(opt.theme);grid->setCurrentIndex(opt.coordinates?opt.grid:0);
        if(auto* b=presets->button(int(ids.indexOf(opt.preset))))b->setChecked(true);
        if(opt.annotation!=annotation->toPlainText())annotation->setPlainText(opt.annotation);
        scope->setItemText(1,opt.targetScale&&!opt.plain?"以全部可见图层为中心":"全部可见图层的范围");
        scope->setCurrentIndex(opt.whole?1:opt.fixedView.isValid()?2:0);
        auto* fill=findChild<QCheckBox*>("fillMapFrame");fill->setVisible(!opt.plain);fill->setEnabled(!opt.targetScale);
        targetScale->setValue(opt.targetScale);
        findChild<QWidget*>("ratioRow")->setVisible(!opt.plain);
        bool layout=!opt.plain;
        inspect->setVisible(layout);
        paper->setVisible(layout);orientation->setVisible(layout);decoration->setVisible(layout);
        tabs->setTabEnabled(1,layout);tabs->setTabEnabled(2,layout);
        findChild<QWidget*>("pageColors")->setVisible(layout);
        panMap->setEnabled(layout);addText->setEnabled(layout&&opt.notes.size()<40);snap->setEnabled(layout);
        adjustMarks->setEnabled(layout&&opt.labels);
        manageMarks->setVisible(layout&&!opt.labelEdits.isEmpty());
        manageMarks->setText(QString("手工标注 %1").arg(opt.labelEdits.size()));
        if(!opt.labels&&adjustMarks->isChecked())stopModes();
        if(!layout){tabs->setCurrentIndex(0);stopModes();}
        if(opt.plain)note->setText(scene.crs.isEmpty()?"没有坐标系，无法导出。请先指定坐标系。":
            "仅输出地图画面，带空间参考。影像为 RGB 显示结果。保留原始像元请用「栅格格式转换」。");
        else if(opt.format=="svg")note->setText("矢量保留为图形，地名转为轮廓，标题和图例文字可编辑。栅格以图片嵌入，数据量大时建议选 PDF。");
        else if(opt.format=="pdf")note->setText("矢量图层与文字保留轮廓。DPI 影响栅格底图与插图的清晰度。");
        else note->setText("导出整页图片。需要空间坐标时，请在上方选择纯地图格式。");
        columns->setCurrentIndex(opt.columns);legendSize->setValue(opt.legendSize);
        legendOpacity->setValue(opt.legendOpacity*100.);gap->setValue(opt.legendGap);
        element->clear();
        for(const auto& part:layoutParts(opt))element->addItem(part.name+(part.enabled?"":"   ·  隐藏"),part.key);
        if(!focus.isEmpty()&&element->findData(focus)<0&&layout)focus="title";
        choose(element,focus);
        enabled->setEnabled(focus!="map");enabled->setChecked(partVisible(opt,focus));
        auto formatted=focus=="title"||focus=="subtitle"||focus=="byline"||focus=="note"||focus.startsWith("text-");
        typePanel->setVisible(formatted);
        if(formatted){
            auto content=itemText(opt,focus);if(bodyText->toPlainText()!=content)bodyText->setPlainText(content);
            auto style=textFormat(opt,focus);font->setCurrentFont(QFont(style.family));
            typeSize->setValue(style.size);bold->setChecked(style.bold);back->setChecked(style.background);
            alignment->setCurrentIndex(style.alignment);fontInk->setColor(style.color);
        }
        northPanel->setVisible(focus=="north");northStyle->setCurrentIndex(opt.northStyle);
        scalePanel->setVisible(focus=="scale");scaleStyle->setCurrentIndex(opt.scaleStyle);
        legendLink->setVisible(focus=="legend");
        insetPanel->setVisible(focus=="inset");removeText->setVisible(focus.startsWith("text-"));
        const bool zoom=!opt.insetTerrain&&(opt.insetMap.isNull()||opt.insetMap==scene.mapId);
        if(zoom)insetSource->setCurrentIndex(0);else{
            const auto source=opt.insetTerrain?QString("terrain/")+(opt.insetMap.isNull()?QString{}:opt.insetMap.toString()):opt.insetMap.toString();
            int row=insetSource->findData(source);
            insetSource->setCurrentIndex(row);
            if(row<0)insetSource->setPlaceholderText("地图已移除，请重新选择");
        }
        link->setVisible(!zoom&&!opt.insetTerrain);locateButton->setVisible(zoom);
        locator->setVisible(zoom||opt.insetTerrain);enlarge->setVisible(zoom);
        locator->setText(opt.insetTerrain?"标记高程数据范围（近似外框）":"在主图上标记放大范围");
        enlarge->setValue(opt.insetZoom);
        updatePosition();syncing=false;
    }
    void select(QString key,bool editText){
        if(opt.plain)return;
        focus=key;
        if(!key.isEmpty()){
            tabs->setCurrentIndex(key=="legend"&&editText?2:1);
            refresh();
            if(editText){
                if(key=="legend"){legendTitle->setFocus();legendTitle->selectAll();}
                else if(key=="map"){panMap->setChecked(true);canvas->setFocus();}
                else if(typePanel->isVisible()){bodyText->setFocus();bodyText->selectAll();}
            }
        }else tabs->setCurrentIndex(0);
        canvas->setPage(opt,focus);
    }
    void inspectPrint(){
        if(busy()||opt.plain||proof.isNull())return;
        auto target=reviewSheet(this,opt,checks,proof);
        if(target.isEmpty())return;
        stopModes();
        if(target=="marks"){
            if(manageMarks->isVisible())manageMarks->click();
            else if(adjustMarks->isEnabled())adjustMarks->setChecked(true);
        }else if(target=="dpi")dpi->setFocus();
        else if(target=="page"){
            tabs->setCurrentIndex(0);selected->setFocus();
            if(auto* scroll=qobject_cast<QScrollArea*>(tabs->currentWidget()))scroll->ensureWidgetVisible(selected);
        }else{
            select(target,true);
            if(auto* scroll=qobject_cast<QScrollArea*>(tabs->currentWidget()))scroll->verticalScrollBar()->setValue(0);
        }
    }
    void exportFile(){
        if(busy()||!lastError.isEmpty())return;
        if(!lastWarnings.isEmpty()&&!confirm(this,"导出前检查",lastWarnings.join("\n")+"\n仍按当前布局导出吗？","仍然导出"))return;
        auto suffix=opt.format=="pgw"?QString("png"):opt.format;
        auto file=newFile(this,"导出地图",suggestFile(opt.title.isEmpty()?scene.mapName:opt.title,suffix,QSettings().value("results").toString()),
                          suffix.toUpper()+" (*."+suffix+")");
        if(file.isEmpty())return;
        if(QFileInfo(file).suffix().compare(suffix,Qt::CaseInsensitive)!=0){
            warn(this,"所选输出格式是 "+suffix.toUpper()+"，请更改文件扩展名。");return;
        }
        if(tryTask(this,"导出地图",[&]{writeLayout(scene,opt,file);})){
            QSettings().setValue("results",QFileInfo(file).absolutePath());
            exported=file;accept();
        }
    }
    void toolbar(QVBoxLayout* outer){
        auto* bar=panel();auto* line=row(bar,11,7);outer->addWidget(bar);outer->addWidget(divider());
        line->addWidget(glyph("layout","#12796d",23));line->addWidget(text("地图排版","heading"));
        line->addWidget(contextHelp(this,[this]()->QString{
            if(adjustMarks->isChecked())return "标注与地名微调";
            return opt.plain?"合订 PDF 与输出格式":"排版、图例与副图";
        }));
        line->addSpacing(4);
        undoButton=tool("undo",{},"撤销版面编辑  Ctrl+Z");redoButton=tool("redo",{},"重做版面编辑  Ctrl+Y");
        undoButton->setObjectName("layoutUndo");redoButton->setObjectName("layoutRedo");
        connect(undoButton,&QToolButton::clicked,this,[this]{history(false);});
        connect(redoButton,&QToolButton::clicked,this,[this]{history(true);});
        line->addWidget(undoButton);line->addWidget(redoButton);line->addWidget(divider(true));
        addText=tool("edit","文本框","添加可移动的文字");addText->setObjectName("layoutAddText");line->addWidget(addText);
        connect(addText,&QToolButton::clicked,this,[this]{
            auto key="text-"+QUuid::createUuid().toString(QUuid::WithoutBraces);
            change([&]{opt.notes<<LayoutNote{key,"双击输入文字"};focus=key;});
            select(key,true);
        });
        panMap=tool("pan","调整图内范围","开启后，在主图中拖动、滚轮缩放，不影响工程里的地图视野");
        panMap->setCheckable(true);panMap->setObjectName("layoutPanMap");line->addWidget(panMap);
        connect(panMap,&QToolButton::toggled,this,[this](bool on){
            if(syncing)return;
            if(!on){stopModes();return;}
            QSignalBlocker lock(locateButton),marks(adjustMarks);
            locateButton->setChecked(false);adjustMarks->setChecked(false);
            canvas->adjustLabels(false);canvas->navigate(true);canvas->setFocus();
            feedback->explain("拖动主图平移，滚轮缩放，按 Esc 结束范围调整。","拖动或缩放 · Esc 完成");
        });
        adjustMarks=tool("letter","调标注","拖动主图地名，双击改字、颜色与引线。请先在图层样式里开启标注。");
        adjustMarks->setCheckable(true);adjustMarks->setObjectName("adjustMarks");line->addWidget(adjustMarks);
        connect(adjustMarks,&QToolButton::toggled,this,[this](bool on){
            if(syncing)return;
            if(!on){stopModes();return;}
            QSignalBlocker lock(locateButton),pan(panMap);
            locateButton->setChecked(false);panMap->setChecked(false);
            canvas->adjustLabels(true);canvas->setFocus();labelTip();
        });
        line->addStretch();
        format=combo("layoutFormat",{{"印刷与报告 · PDF","pdf"},{"排版图片 · PNG","png"},{"可编辑排版 · SVG","svg"},
            {"纯地图 · GeoTIFF","tif"},{"纯地图 · PNG + 坐标文件","pgw"}});
        format->setFixedWidth(206);line->addWidget(format);
        dpi=combo("layoutDpi");dpi->setFixedWidth(110);
        for(int i:{96,150,240,300,450,600})dpi->addItem(QString("%1 dpi").arg(i),i);
        if(dpi->findData(opt.dpi)<0)dpi->addItem(QString("%1 dpi").arg(opt.dpi),opt.dpi);
        line->addWidget(dpi);
        connect(dpi,&QComboBox::currentIndexChanged,this,[this]{change([&]{opt.dpi=dpi->currentData().toInt();});});
        connect(format,&QComboBox::currentIndexChanged,this,[this]{change([&]{
            opt.format=format->currentData().toString();opt.plain=opt.format=="tif"||opt.format=="pgw";
        });});
    }
    void labelTip(){
        if(!adjustMarks->isChecked())return;
        if(canvas->labels().isEmpty())feedback->explain("主图未显示地名，请检查图层样式的标注字段和显示比例。","请先设置标注字段");
        else feedback->explain("拖动地名 · 双击编辑 · 选中后方向键微调或 Delete 隐藏 · Esc 完成","拖动或双击地名 · Esc 完成");
    }
public:
    QString exported;
    QJsonObject value()const{return layoutJson(opt);}
    Editor(QWidget* parent,const Project& project,const QString& initialName):QDialog(parent),scene(project),
        opt(readLayout(project.printLayout,initialName)){
        setWindowTitle("地图排版与输出  ·  "+scene.mapName);setObjectName("layoutEditor");
        setWindowFlags(windowFlags()|Qt::WindowMaximizeButtonHint);
        auto* outer=column(this,0,0);toolbar(outer);
        auto* split=row(nullptr,0,0);outer->addLayout(split,1);
        auto* main=column(nullptr,0,0);split->addLayout(main,1);
        canvas=new LayoutCanvas;main->addWidget(canvas,1);
        auto* tools=panel();auto* detail=row(tools,8,4);main->addWidget(tools);
        auto* out=tool("minus",{},"缩小版面");auto* in=tool("plus",{},"放大版面");
        zoomLabel=text("100%","muted");zoomLabel->setMinimumWidth(42);zoomLabel->setAlignment(Qt::AlignCenter);
        auto* fit=tool("zoom",{},"整页显示");
        detail->addWidget(out);detail->addWidget(zoomLabel);detail->addWidget(in);detail->addWidget(fit);
        snap=new QCheckBox("吸附");snap->setChecked(true);detail->addSpacing(3);detail->addWidget(snap);
        manageMarks=tool("letter",{},"管理已调整或隐藏的标注");manageMarks->setObjectName("manageMarks");
        manageMarks->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        detail->addWidget(manageMarks);
        connect(manageMarks,&QToolButton::clicked,this,[this]{
            if(auto result=reviewLabels(this,scene,opt.labelEdits))
                change([&]{opt.labelEdits=*result;});
        });
        feedback=new PageHint;detail->addWidget(feedback,1);
        inspect=button("排版检查","check");inspect->setObjectName("inspectSheet");
        inspect->setToolTip("核对文字、图例、标注、遮挡与对比度，可定位到相应元素。");
        detail->addWidget(inspect);
        connect(inspect,&QPushButton::clicked,this,[this]{inspectPrint();});
        connect(snap,&QCheckBox::toggled,canvas,&LayoutCanvas::setSnap);
        connect(in,&QToolButton::clicked,this,[this]{canvas->zoom(1.25);});
        connect(out,&QToolButton::clicked,this,[this]{canvas->zoom(.8);});
        connect(fit,&QToolButton::clicked,canvas,&LayoutCanvas::reset);
        connect(canvas,&LayoutCanvas::magnificationChanged,this,[this](int n){
            zoomLabel->setText(QString::number(n)+"%");if(!syncing)request();
        });
        split->addWidget(divider(true));
        tabs=new QTabWidget;tabs->setObjectName("layoutTabs");tabs->setDocumentMode(true);tabs->setFixedWidth(340);
        tabs->tabBar()->setObjectName("studioSelector");tabs->tabBar()->setExpanding(true);split->addWidget(tabs);
        buildPage();buildElements();buildLegend();
        connect(tabs,&QTabWidget::currentChanged,this,[this](int index){
            if(syncing)return;
            stopModes();
            if(index==1&&focus.isEmpty())focus="title";
            if(index==2)focus="legend";
            if(index==0)focus.clear();
            refresh();canvas->setPage(opt,focus);
        });
        connect(canvas,&LayoutCanvas::selected,this,&Editor::select);
        connect(canvas,&LayoutCanvas::cancelMode,this,&Editor::stopModes);
        connect(canvas,&LayoutCanvas::moveLabel,this,[this](LabelSpot spot,QPointF offset){
            auto edit=currentLabel(spot,opt.labelEdits);edit.placed=true;edit.offset=offset;
            change([&]{opt.labelEdits[spot.key]=edit;},"move-"+spot.key);
        });
        connect(canvas,&LayoutCanvas::hideLabel,this,[this](LabelSpot spot){
            auto edit=currentLabel(spot,opt.labelEdits);edit.hidden=true;
            change([&]{opt.labelEdits[spot.key]=edit;});
        });
        connect(canvas,&LayoutCanvas::editLabel,this,[this](LabelSpot spot){
            if(auto result=editPrintLabel(this,spot,opt.labelEdits))change([&]{
                if(result->revision.isEmpty())opt.labelEdits.remove(spot.key);
                else opt.labelEdits[spot.key]=*result;
            });
        });
        connect(canvas,&LayoutCanvas::placed,this,[this](QString key,QRectF value){
            change([&]{opt.positions[key]=value;},"drag-"+key);
        });
        connect(canvas,&LayoutCanvas::removed,this,&Editor::remove);
        connect(canvas,&LayoutCanvas::located,this,[this](QPointF relative){
            stopModes();change([&]{opt.insetCenter=relative;opt.inset=true;});
        });
        connect(canvas,&LayoutCanvas::extentChanged,this,[this](QRectF extent){
            change([&]{
                if(displayed.isValid()&&std::abs(displayed.width()-extent.width())>displayed.width()*1e-6)opt.targetScale=0;
                opt.whole=false;opt.fillFrame=false;opt.fixedView=extent;opt.fixedCrs=scene.crs;
            },"extent");
        });
        outer->addWidget(divider());
        auto* footer=panel();auto* actions=row(footer,11,6);outer->addWidget(footer);
        status=text("","muted",true);status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);actions->addWidget(status,1);
        auto* cancel=button("取消");save=button("保存布局","save");save->setObjectName("saveLayout");
        exportButton=button("导出并保存布局","export","primary");exportButton->setProperty("action","exportLayout");
        book=button("合订 PDF","book");book->setObjectName("layoutBook");
        book->setToolTip("将同一工程中多张地图合订，保存当前版式");book->setVisible(scene.mapCount()>1);
        connect(book,&QPushButton::clicked,this,[this]{
            guard(this,[this]{
                const auto path=exportBook(this,scene,opt);
                if(!path.isEmpty()){exported=path;accept();}
            });
        });
        areas=button("按区出图","maps");areas->setObjectName("layoutAreas");
        areas->setToolTip("选择区县或地块等面图层，为每个区域生成一页 PDF");
        areas->setVisible(std::any_of(scene.layers.cbegin(),scene.layers.cend(),isAreaIndex));
        connect(areas,&QPushButton::clicked,this,[this]{
            guard(this,[this]{
                const auto path=exportAreas(this,scene,opt);
                if(!path.isEmpty()){exported=path;accept();}
            });
        });
        actions->addWidget(cancel);actions->addWidget(save);actions->addWidget(areas);
        actions->addWidget(book);actions->addWidget(exportButton);
        for(auto* b:findChildren<QPushButton*>())b->setAutoDefault(false);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(save,&QPushButton::clicked,this,&QDialog::accept);
        connect(exportButton,&QPushButton::clicked,this,[this]{guard(this,[&]{exportFile();});});
        connect(new QShortcut(QKeySequence::Undo,this),&QShortcut::activated,this,[this]{history(false);});
        connect(new QShortcut(QKeySequence::Redo,this),&QShortcut::activated,this,[this]{history(true);});
        pending.setSingleShot(true);
        connect(&pending,&QTimer::timeout,this,&Editor::start);
        connect(&watcher,&QFutureWatcher<Preview>::finished,this,&Editor::finish);
        resize(QSize(1340,852).boundedTo(screen()->availableGeometry().size()-QSize(40,65)));
        stopModes();focus.clear();refresh();request();
    }
    ~Editor()override{
        if(token)token->stop=true;
        watcher.waitForFinished();
    }
};
} // namespace
std::optional<QJsonObject> exportLayout(QWidget* host,const Project& project,const QString& name,QString* exported){
    Editor dialog(host,project,name);
    if(dialog.exec()!=QDialog::Accepted)return {};
    if(exported)*exported=dialog.exported;
    return dialog.value();
}
} // namespace mygis
