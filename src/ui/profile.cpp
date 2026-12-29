#include "analysis/profile.h"
#include "analysis/operation.h"
#include "core/geo.h"
#include "core/context.h"
#include "core/output.h"
#include "ui/dialogs.h"
#include "ui/jobs.h"
#include "ui/widgets.h"
#include "ui/canvas.h"
#include "ui/tool_dialog.h"
#include <QCheckBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFile>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QSignalBlocker>

namespace mygis {
namespace {
QString heightLabel(double z){
    return std::isfinite(z)?QString::number(z,'f',1)+" m":QString("无数据");
}
class TransectMap final: public Canvas {
public:
    QPolygonF trace;
    int current=-1;
    explicit TransectMap(Project& s):Canvas(s){setObjectName("profileMap");}
    void paintRasterFrame(QPainter& p,const QTransform& tx) const override {
        Canvas::paintRasterFrame(p,tx);
        if(trace.size()<2)return;
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        const auto path=tx.map(trace);
        p.setPen(QPen(QColor(255,255,255,220),5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.drawPolyline(path);
        p.setPen(QPen(QColor("#c14522"),2.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.drawPolyline(path);
        p.setPen(QPen(Qt::white,1.8));
        auto font=p.font();font.setBold(true);font.setPixelSize(12);p.setFont(font);
        for(int i:{0,int(path.size())-1}){
            auto pos=path[i];
            p.setBrush(QColor(i?"#bc431e":"#006b62"));p.drawEllipse(pos,10.,10.);
            p.drawText(QRectF(pos.x()-10,pos.y()-10,20,20),Qt::AlignCenter,i?"B":"A");
        }
        if(current>=0&&current<path.size()){
            p.setBrush(QColor("#ed9127"));p.drawEllipse(path.at(current),6.5,6.5);
        }
        p.restore();
    }
};

class ProfilePlot final:public QWidget {
    QRectF bounds()const{return QRectF(rect()).adjusted(74,26,-30,-30);}
    void mouseMoveEvent(QMouseEvent* event)override{
        const auto& rows=data.points;
        if(rows.isEmpty())return;
        const double d=std::clamp((event->position().x()-bounds().left())/bounds().width(),0.,1.)*data.length;
        auto it=std::lower_bound(rows.cbegin(),rows.cend(),d,[](const ProfilePoint& point,double x){return point.distance<x;});
        if(it==rows.cend()||(it!=rows.cbegin()&&d-(it-1)->distance<it->distance-d))--it;
        current=int(std::distance(rows.cbegin(),it));
        if(positioned)positioned(current);
        update();
    }
    void leaveEvent(QEvent*) override {
        current=-1;
        if(positioned)positioned(-1);
        update();
    }
public:
    Profile data;
    int current=-1;
    std::function<void(int)> positioned;
    ProfilePlot(){setObjectName("profilePlot");setMinimumHeight(140);setMouseTracking(true);}
    void draw(QPainter& p,QRectF plot,bool interactive) const {
        p.save();p.setRenderHint(QPainter::Antialiasing);
        auto f=font();f.setPixelSize(12);p.setFont(f);
        const double span=data.maximum-data.minimum;
        const double pad=std::max(1.,span*.08);
        const double low=data.minimum-pad,high=data.maximum+pad;
        auto y=[&](double h){return plot.bottom()-(h-low)*plot.height()/(high-low);};
        auto x=[&](double d){return plot.left()+plot.width()*(d/data.length);};
        p.setPen(QColor("#47636c"));
        p.drawText(QRectF(0,plot.top()-26,100,20),Qt::AlignCenter,"高程 (m)");
        for(int i=0;i<=4;++i){
            double anchor=plot.bottom()-plot.height()*i/4;
            p.setPen(QPen(QColor("#dce7e8"),1,Qt::DashLine));p.drawLine(QPointF(plot.left(),anchor),QPointF(plot.right(),anchor));
            p.setPen(QColor("#536f77"));
            p.drawText(QRectF(0,anchor-11,plot.left()-9,22),Qt::AlignVCenter|Qt::AlignRight,
                       QString::number(low+(high-low)*i/4,'f',span<15?1:0));
        }
        auto intervals=int(std::clamp(plot.width()/135.,3.,8.));
        for(int i=0;i<=intervals;++i) {
            const double position=double(i)/intervals;
            auto point=QRectF(plot.left()+position*plot.width()-50,plot.bottom()+4,100,21);
            auto label=readableDistance(data.length*position);
            if(i==0)label="A  ·  0 m";
            if(i==intervals){label="B  ·  "+label;point.translate(-22,0);}
            p.drawText(point,Qt::AlignCenter,label);
        }
        QLinearGradient shading(plot.topLeft(),plot.bottomLeft());
        shading.setColorAt(0,QColor("#6acaba"));shading.setColorAt(1,QColor("#e6f6ee"));
        QPolygonF segment;
        auto flush=[&]{
            if(segment.isEmpty())return;
            if(segment.size()>1){
                auto area=segment;area<<QPointF(segment.back().x(),plot.bottom())<<QPointF(segment.front().x(),plot.bottom());
                p.setPen(Qt::NoPen);p.setBrush(shading);p.drawPolygon(area);
                p.setPen(QPen(QColor("#00796d"),2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
                p.drawPolyline(segment);
            }else{p.setPen(Qt::NoPen);p.setBrush(QColor("#00796d"));p.drawEllipse(segment.first(),2.,2.);}
            segment.clear();
        };
        for(const auto& s:data.points){
            if(!std::isfinite(s.height)){flush();continue;}
            segment<<QPointF(x(s.distance),y(s.height));
        }
        flush();
        if(interactive&&current>=0&&current<data.points.size()){
            const auto& at=data.points[current];
            const double px=x(at.distance);
            p.setPen(QPen(QColor("#d56b1a"),1.2,Qt::DashLine));
            p.drawLine(QPointF(px,plot.top()),QPointF(px,plot.bottom()));
            if(std::isfinite(at.height)){
                p.setPen(QPen(Qt::white,1.6));p.setBrush(QColor("#ed9127"));
                p.drawEllipse(QPointF(px,y(at.height)),5.5,5.5);
            }
            const QString title=readableDistance(at.distance)+"   "+heightLabel(at.height);
            const double w=p.fontMetrics().horizontalAdvance(title)+20;
            const QRectF tip(std::clamp(px-w/2,plot.left(),plot.right()-w),1,w,24);
            p.setPen(Qt::NoPen);p.setBrush(QColor("#193f48"));p.drawRoundedRect(tip,5,5);
            p.setPen(Qt::white);p.drawText(tip,Qt::AlignCenter,title);
        }
        p.restore();
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.fillRect(rect(),Qt::white);
        if(data.points.isEmpty()){
            p.setPen(QColor("#57717a"));
            p.drawText(rect(),Qt::AlignCenter,"在地图上依次单击，双击或回车完成剖面线。按住空格可平移地图。");
        } else draw(p,bounds(),true);
    }
    QImage exportImage(const QString& source,const QString& stats,const QString& description)const{
        QImage image(2240,1060,QImage::Format_RGB32);image.fill(Qt::white);
        QPainter p(&image);p.scale(2.,2.);
        auto f=font();f.setPixelSize(22);f.setBold(true);p.setFont(f);
        p.setPen(QColor("#173d47"));
        p.drawText(33,41,p.fontMetrics().elidedText("高程剖面   ·   "+source,Qt::ElideMiddle,1040));
        f.setBold(false);f.setPixelSize(15);p.setFont(f);p.setPen(QColor("#496276"));
        p.drawText(34,72,stats);
        draw(p,QRectF(85,127,975,307),false);
        p.drawText(33,497,description);
        p.setPen(QColor("#00796d"));p.drawText(QRectF(995,478,86,25),Qt::AlignRight|Qt::AlignVCenter,"MYGIS");
        return image;
    }
};


class ProfileWindow final:public QDialog {
    const Project& source;
    Project preview;
    QComboBox *image,*band,*vertical,*method,*lines;
    QDoubleSpinBox* interval;
    TransectMap* map;
    ProfilePlot* plot;
    QLabel *stats,*help;
    QPushButton *csv,*png,*add,*calculate;
    Geometry path;
    QString pathCrs;
    QString summary,note;
    const Layer& chosen()const{return requireLayer(source,image->currentData().toUuid());}
    void resetResult(){
        map->trace.clear();map->current=-1;map->update();
        plot->current=-1;plot->data={};plot->update();
        csv->setEnabled(false);png->setEnabled(false);add->setEnabled(false);
        calculate->setEnabled(bool(path));
        stats->setText(path?"采样设置已改变，点击「生成剖面」重新计算。":"在上方绘制一条剖面线，或使用已选择的线要素。");
        help->setText("滚轮缩放  ·  右击撤回顶点  ·  双击或回车完成");
    }
    void setupScene(){
        const auto& layer=chosen();
        const QSignalBlocker freeze(band);
        band->clear();
        for(int i=0;i<layer.image.bands;++i)band->addItem(layer.image.bandNames.value(i),i+1);
        preview.crs=layer.crs();
        Layer copy=layer;copy.visible=true;copy.groupEnabled=true;copy.opacity=1;copy.rasterStyle.red=1;
        copy.rasterStyle.mode="pseudo";copy.rasterStyle.ramp="land";copy.rasterStyle.stretch="percent";
        copy.rasterStyle.hideZero=false;copy.rasterStyle.reversed=false;copy.rasterStyle.gamma=1;
        preview.layers={copy};preview.active=copy.id;preview.view=layer.image.bounds;
        map->reset();
        map->fit(layer.image.bounds,.025);map->setMode(Mode::Line);
        resetResult();
    }
    void render(){
        if(!path){help->setText("请先绘制一条剖面线。");return;}
        resetResult();
        ProfileOptions options;
        options.interval=interval->value();options.band=band->currentData().toInt();
        options.heightUnit=vertical->currentData().toString();options.bilinear=method->currentIndex()==0;
        const auto& layer=chosen();
        Profile result;
        if(!tryTask(this,"提取剖面高程",[&]{result=sampleProfile(layer.image,path,pathCrs,options);}))return;
        for(const auto& sample:result.points)map->trace<<sample.location;
        map->update();
        const auto& p=result;
        summary=QString("长度 %1      最低 %2     最高 %3     累计爬升 %4     累计下降 %5")
            .arg(readableDistance(p.length),heightLabel(p.minimum),heightLabel(p.maximum),heightLabel(p.ascent),heightLabel(p.descent));
        stats->setText(summary);
        note=QString("%1 / %2 个样本有效   ·   间距 %3   ·   %4   ·   WGS 84 椭球距离")
            .arg(p.valid).arg(p.points.size()).arg(readableDistance(p.interval),method->currentText());
        if(p.valid!=p.points.size())note+="   ·   空白处断开";
        help->setText(note);
        for(auto* b:{csv,png,add})b->setEnabled(true);
        plot->data=std::move(result);plot->update();
    }
    void useLine(){
        map->clearSketch();
        if(lines->currentIndex()==0) {
            path.reset();resetResult();map->setMode(Mode::Line);return;
        }
        auto& layer=requireLayer(source,lines->currentData().toUuid());
        int index=layer.selected.size()==1?*layer.selected.cbegin():0;
        path=layer.data.features.at(index).geom;pathCrs=layer.crs();
        render();
        if(!map->trace.isEmpty())map->fit(map->trace.boundingRect().adjusted(-chosen().image.pixelWidth,-chosen().image.pixelHeight,
            chosen().image.pixelWidth,chosen().image.pixelHeight),.13);
    }
    void save(bool graph){
        auto target=newFile(this,graph?"保存剖面图":"导出剖面采样表",
            suggestFile(chosen().name+"_剖面",graph?"png":"csv",outputFolder()),graph?"PNG 图像 (*.png)":"CSV 表格 (*.csv)");
        if(target.isEmpty())return;
        NewDataset stage(target);
        if(graph){
            if(!plot->exportImage(chosen().name,summary,note).save(stage.path(),"PNG"))problem("输出图像失败。");
        }else{
            auto bytes=profileCsv(plot->data);
            QFile f(stage.path());if(!f.open(QIODevice::WriteOnly)||f.write(bytes)!=bytes.size()||!f.flush())problem("写入表格失败。");
        }
        stage.commit();
        help->setText("已保存到 "+fontMetrics().elidedText(target,Qt::ElideMiddle,width()-420));
    }
public:
    ProfileWindow(QWidget* host,const Project& project):QDialog(host),source(project) {
        setWindowTitle("地形剖面 · MYGIS");
        resize(QSize(1050,790).boundedTo(screen()->availableGeometry().size()-QSize(55,70)));
        auto* box=column(this,15,9);
        auto* head=row();
        head->addWidget(glyph("mountain","#08796e",24));head->addWidget(text("地形剖面","title"));head->addSpacing(10);
        auto make=[](int size) {
            auto* c=new QComboBox;c->setMinimumContentsLength(size);
            c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);return c;
        };
        head->addWidget(text("高程图层","label"));
        image=make(12);image->setObjectName("profileDem");head->addWidget(image,3);
        band=make(7);head->addWidget(band,2);
        vertical=make(10);
        vertical->addItem("原图单位（缺省米）","auto");vertical->addItem("米","m");
        vertical->addItem("厘米","cm");vertical->addItem("英尺","ft");vertical->addItem("美制测量英尺","us-ft");
        head->addWidget(vertical,2);
        box->addLayout(head);
        auto* controls=row();
        lines=make(10);lines->setObjectName("profileLine");lines->addItem("在地图上画线",QUuid{});
        int score=-1,best=-1;
        for(const auto& layer:project.layers) {
            if(layer.raster&&layer.image.georeferenced&&!layer.crs().isEmpty()){
                int points=layer.id==project.active?30:0;
                if(layer.image.bands==1)points+=3;
                if(layer.name.contains("dem",Qt::CaseInsensitive)||layer.name.contains("高程"))points+=10;
                if(points>score){score=points;best=image->count();}
                image->addItem(layer.name,layer.id);
            }
            if(layer.raster||layer.crs().isEmpty()||layer.data.features.isEmpty())continue;
            int pick=layer.selected.size()==1?*layer.selected.constBegin():layer.data.features.size()==1?0:-1;
            if(pick<0||pick>=layer.data.features.size())continue;
            const auto& g=layer.data.features[pick].geom;
            if(present(g)&&wkbFlatten(g->getGeometryType())==wkbLineString)
                lines->addItem((layer.selected.size()==1?"已选线 · ":"线 · ")+layer.name,layer.id);
        }
        if(best<0)problem("请先添加带有坐标系和定位信息的高程影像。");
        image->setCurrentIndex(best);
        controls->addWidget(lines,2);
        auto* clear=button("重画","edit");controls->addWidget(clear);
        controls->addSpacing(5);controls->addWidget(text("间距","label"));
        interval=new QDoubleSpinBox;interval->setObjectName("profileStep");interval->setRange(0,1e7);interval->setDecimals(2);
        interval->setSuffix(" m");interval->setSpecialValueText("自动");interval->setMinimumWidth(100);
        interval->setToolTip("填 0 自动参考影像中心像元大小，沿线最多自动取 5001 个样本。");
        controls->addWidget(interval);
        method=make(5);method->addItems({"双线性","最近邻"});controls->addWidget(method);
        calculate=button("生成剖面","play","primary");controls->addWidget(calculate);box->addLayout(controls);
        map=new TransectMap(preview);map->setMinimumHeight(160);
        box->addWidget(map,3);
        stats=text({},"label");stats->setObjectName("profileStats");box->addWidget(stats);
        plot=new ProfilePlot;box->addWidget(plot,2);
        help=text({},"muted");box->addWidget(help);
        auto* actions=row();box->addLayout(actions);
        csv=button("导出 CSV","table");png=button("保存剖面图","image");
        add=button("采样点添加到地图","plus","primary");
        auto* close=button("关闭");
        actions->addWidget(csv);actions->addWidget(png);actions->addStretch();actions->addWidget(close);actions->addWidget(add);
        for(auto* b:findChildren<QPushButton*>())b->setAutoDefault(false);
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        connect(add,&QPushButton::clicked,this,&QDialog::accept);
        connect(clear,&QPushButton::clicked,this,[this]{QSignalBlocker block(lines);lines->setCurrentIndex(0);useLine();});
        connect(image,&QComboBox::currentIndexChanged,this,[this]{guard(this,[&]{setupScene();});});
        connect(band,&QComboBox::currentIndexChanged,this,[this]{
            if(band->currentIndex()<0)return;
            preview.layers[0].rasterStyle.red=band->currentData().toInt();map->redraw();resetResult();
        });
        for(auto* choice:{vertical,method})connect(choice,&QComboBox::currentIndexChanged,this,&ProfileWindow::resetResult);
        connect(interval,&QDoubleSpinBox::valueChanged,this,&ProfileWindow::resetResult);
        connect(lines,&QComboBox::currentIndexChanged,this,[this]{guard(this,[&]{useLine();});});
        connect(calculate,&QPushButton::clicked,this,[this]{guard(this,[&]{render();});});
        connect(map,&Canvas::sketch,this,[this](Geometry g){
            QSignalBlocker block(lines);lines->setCurrentIndex(0);
            path=std::move(g);pathCrs=preview.crs;guard(this,[&]{render();});
        });
        connect(map,&Canvas::drawError,this,[this](const QString& value){if(!value.isEmpty())help->setText(value);});
        connect(map,&Canvas::message,this,[this](const QString& message){if(!message.isEmpty())help->setText(message);});
        connect(csv,&QPushButton::clicked,this,[this]{guard(this,[&]{save(false);});});
        connect(png,&QPushButton::clicked,this,[this]{guard(this,[&]{save(true);});});
        plot->positioned=[this](int i){
            map->current=i;map->update();
            if(plot->data.points.isEmpty())return;
            if(i<0){help->setText(note);return;}
            const auto& pt=plot->data.points[i];
            auto slope=std::isfinite(pt.grade)?QString::number(pt.grade,'f',1)+"%":QString("—");
            help->setText(QString("里程 %1   ·   高程 %2   ·   前一段坡度 %3   ·   经度 %4   纬度 %5")
                .arg(readableDistance(pt.distance),heightLabel(pt.height),slope)
                .arg(pt.lonLat.x(),0,'f',6).arg(pt.lonLat.y(),0,'f',6));
        };
        setupScene();
    }
    Layer output()const {
        Layer layer;
        layer.name=chosen().name+"_剖面采样";
        layer.embedded=true;layer.data=profilePoints(plot->data);layer.symbol.pointSize=2;
        layer.symbol.color=QColor("#c5522b");
        return layer;
    }
};
} // namespace
std::optional<Layer> profileDialog(QWidget* parent,const Project& project){
    ProfileWindow dialog(parent,project);
    if(dialog.exec()!=QDialog::Accepted)return std::nullopt;
    return dialog.output();
}
} // namespace mygis
