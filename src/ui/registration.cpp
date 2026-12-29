#include "ui/dialogs.h"
#include "ui/jobs.h"
#include "ui/tool_dialog.h"
#include "ui/window.h"
#include "ui/widgets.h"
#include "analysis/registration.h"
#include "core/context.h"
#include "core/geo.h"
#include "core/project.h"
#include "core/references.h"
#include "core/sources.h"

#include <QDialog>
#include <QFileDialog>
#include <QHeaderView>
#include <QLineEdit>
#include <QPainter>
#include <QScreen>
#include <QStyledItemDelegate>
#include <QSettings>
#include <QTableWidget>
#include <cmath>

namespace mygis {
namespace {
class CoordinateDelegate final:public QStyledItemDelegate {
    int digits;
public:
    CoordinateDelegate(QObject* parent,int precision):QStyledItemDelegate(parent),digits(precision){}
    QString displayText(const QVariant& value,const QLocale&) const override {
        bool ok;double v=value.toDouble(&ok);
        if (!ok)return value.toString();
        auto formatted=QString::number(v,'f',digits);
        if(v!=0.&&formatted.toDouble()==0.)return QString::number(v,'g',8);
        while(formatted.endsWith('0'))formatted.chop(1);
        if(formatted.endsWith('.'))formatted.chop(1);
        return formatted;
    }
};
struct Mark{
    QPointF point;
    int number;
    bool check;
    bool active;
};
class TieCanvas final: public Canvas {
public:
    QVector<Mark> marks;
    explicit TieCanvas(Project& map):Canvas(map){setMode(Mode::Point);}
protected:
    void paintEvent(QPaintEvent* e) override {
        Canvas::paintEvent(e);
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        auto tr=toScreen(view(),size());
        auto font=p.font();font.setPixelSize(12);font.setBold(true);p.setFont(font);
        for(const auto& mark:std::as_const(marks)){
            auto pos=tr.map(mark.point);
            if(!QRectF(rect()).adjusted(-35,-35,35,35).contains(pos))continue;
            QColor color(mark.check?"#a041a9":"#00756c");
            if(mark.active)color=QColor("#c04b1b");
            p.save();p.translate(pos);
            p.setBrush(Qt::NoBrush);
            for(int i=0;i<2;i++){
                p.setPen(i?QPen(color,1.8):QPen(Qt::white,4.2));
                p.drawEllipse(QPointF(),6,6);
                p.drawLine(-10,0,10,0);p.drawLine(0,-10,0,10);
            }
            auto s=QString::number(mark.number);double w=std::max(20,p.fontMetrics().horizontalAdvance(s)+8);
            QRectF box(pos.x()+w+9>width()?-w-9:9,pos.y()<26?4:-23,w,18);
            p.setBrush(color);p.setPen(QPen(Qt::white,1));p.drawRoundedRect(box,6,6);
            p.drawText(box,Qt::AlignCenter,s);p.restore();
        }
    }
};

QString chooseImage(QWidget* parent) {
    auto file=QFileDialog::getOpenFileName(parent,"选择待配准影像",QSettings().value("lastFolder").toString(),
        "影像 (*.png *.jpg *.jpeg *.tif *.tiff *.bmp *.jp2 *.img *.dat);;所有文件 (*)");
    if(file.isEmpty())throw Cancelled();
    QSettings().setValue("lastFolder",QFileInfo(file).absolutePath());
    return file;
}

class RegistrationDialog final:public QDialog {
    Project original,reference;
    TieCanvas *left=nullptr,*right=nullptr;
    QTableWidget* table=nullptr;
    QComboBox* crs=nullptr;
    QWidget* chooser=nullptr;
    QLabel *status=nullptr,*caption=nullptr,*guide=nullptr;
    QPushButton *start=nullptr,*save=nullptr;
    QLineEdit* target=nullptr;
    QTransform imageToWorld,worldToImage;
    bool dirty=false;
    bool syncing=false;
    QString shortName;
    QSize dimensions() const {
        auto& a=original.layers.first().image;return {a.width,a.height};
    }
    QString cell(int row,int col) const {return table->item(row,col)->text().trimmed();}
    bool isCheck(int i) const{return table->item(i,4)->checkState()==Qt::Checked;}
    QPointF sourceAt(int i) const {
        bool a,b;
        double x=cell(i,0).toDouble(&a);double y=cell(i,1).toDouble(&b);
        if(!a||!b||!std::isfinite(x)||!std::isfinite(y))
            problem(QString("请补齐第 %1 行的像素列和行。").arg(i+1));
        return {x,y};
    }
    QPointF targetAt(int i,bool geo) const{
        if(cell(i,2).isEmpty()||cell(i,3).isEmpty())
            problem(QString("请在右侧地图选取第 %1 个对应点，或在表格填写 X、Y。").arg(i+1));
        return {coordinateValue(cell(i,2),geo,true),coordinateValue(cell(i,3),geo,false)};
    }
    Registration collect()const{
        Registration reg{dimensions(),targetReference(crs),{}};
        bool geo=parseCrs(reg.crs).IsGeographic();
        for(int i=0;i<table->rowCount();++i)reg.points.append({sourceAt(i),targetAt(i,geo),isCheck(i)});
        return reg;
    }
    int appendRow() {
        QSignalBlocker block(table);
        int n=table->rowCount();
        if(n>=512)problem("最多 512 组同名点。请删除重复的点。");
        table->insertRow(n);
        for(int j=0;j<6;++j){
            auto* item=new QTableWidgetItem;
            if(j>=4)item->setFlags(item->flags()&~Qt::ItemIsEditable);
            if(j==4){
                item->setFlags(item->flags()|Qt::ItemIsUserCheckable);
                item->setCheckState(Qt::Unchecked);item->setText("检查点");
                item->setToolTip("勾选后只验证误差，计算时排除此点。");
            }else item->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
            table->setItem(n,j,item);
        }
        return n;
    }
    void pair(int i,int column,QPointF p) {
        QSignalBlocker block(table);
        auto exact=[](double v){
            auto value=QString::number(v,'g',17);
            if(value.contains('e',Qt::CaseInsensitive))value=QString::number(v,'f',18);
            return value;
        };
        table->item(i,column)->setText(exact(p.x()));
        table->item(i,column+1)->setText(exact(p.y()));
    }
    void refresh() {
        if(syncing)return;
        syncing=true;
        QSignalBlocker block(table);
        int n=table->rowCount();
        chooser->setEnabled(!n);
        left->marks.clear();right->marks.clear();
        start->setEnabled(false);save->setEnabled(false);
        for(int i=0;i<n;i++){
            auto* item=table->item(i,5);item->setText({});item->setBackground({});
            try{left->marks<<Mark{imageToWorld.map(sourceAt(i)),i+1,isCheck(i),i==table->currentRow()};}
            catch(const std::exception&){}
        }
        left->update();
        QString message;
        try{
            auto code=targetReference(crs);
            if(!reference.crs.isEmpty()){
                Transform transform(code,reference.crs);
                bool geo=parseCrs(code).IsGeographic();
                for(int i=0;i<n;++i){
                    try{right->marks<<Mark{transform(targetAt(i,geo)),i+1,isCheck(i),i==table->currentRow()};}
                    catch(const std::exception&){}
                }
            }
            if(!n)message="先选择目标坐标系，再从左图取点。至少 3 组，每组应是同一处路口、角点或地标。";
            else {
                auto reg=collect();save->setEnabled(true);
                auto fit=fitRegistration(reg);
                for(int i=0;i<n;i++){
                    auto* item=table->item(i,5);auto err=fit.residuals[i];
                    item->setText(QString::number(err,'f',3));
                    if(err>2)item->setBackground(QColor("#ffe4d1"));
                }
                message=fit.summary();
                if(!fit.warnings.isEmpty())message+="\n"+fit.warnings.first();
                start->setEnabled(true);
            }
        }catch(const std::exception& e){message=QString::fromUtf8(e.what());}
        right->update();status->setText(message);status->setToolTip(message);syncing=false;
    }
    void selectRow(int i,int col) {
        table->setCurrentCell(i,col);table->scrollToItem(table->item(i,col));
        dirty=true;refresh();
    }
    void recordPoint(bool source,QPointF world) {
        int i=table->currentRow();
        auto code=targetReference(crs);
        if(source){
            auto p=worldToImage.map(world);
            if(!QRectF(QPointF(),dimensions()).contains(p)){status->setText("请在影像范围内选点。");return;}
            if(i<0||!cell(i,0).isEmpty()||!cell(i,1).isEmpty()){
                for(int j=0;j<table->rowCount();++j)
                    if(cell(j,2).isEmpty()||cell(j,3).isEmpty()) {
                        pair(j,0,p);selectRow(j,2);return;
                    }
                i=appendRow();
            }
            pair(i,0,p);selectRow(i,2);
        }else{
            if(i<0) {status->setText("请先在左侧影像单击取点。");return;}
            auto p=Transform(reference.crs,code)(world);
            pair(i,2,p);selectRow(i,2);
        }
    }
    void setSource(const Layer& layer){
        auto& info=layer.image;
        if(!layer.raster||info.transform.size()!=6||info.locationArray)problem("请选择普通影像或已转换的栅格。");
        auto& t=info.transform;
        imageToWorld=QTransform(t[1],t[4],t[2],t[5],t[0],t[3]);
        // Qt treats very small determinants as singular. Sub-metre imagery in
        // geographic degrees may have a valid determinant well below 1e-12.
        double det=t[1]*t[5]-t[2]*t[4];
        if(!std::isfinite(det)||!det)problem("原始影像坐标不可逆，无法取点。");
        worldToImage=QTransform(t[5]/det,-t[4]/det,-t[2]/det,t[1]/det,
            (t[2]*t[3]-t[5]*t[0])/det,(t[4]*t[0]-t[1]*t[3])/det);
        auto source=layer;source.visible=true;source.groupEnabled=true;source.opacity=1;
        original.layers={source};original.crs=layer.crs();original.active=layer.id;original.view=info.bounds;
        caption->setText("1   原图   ·   "+layer.name.left(21)+QString("    %1 × %2").arg(info.width).arg(info.height));
        caption->setToolTip(layer.source);left->reset();
        {QSignalBlocker block(table);table->setRowCount(0);}
        shortName=layer.name+"_配准";
        target->setText(suggestFile(shortName,"tif",outputFolder()));
        target->setCursorPosition(target->text().size());
        dirty=false;refresh();
    }
    bool discard(){
        return !dirty||!table->rowCount()||confirm(this,"保留控制点","当前点位有未保存的修改。可以先取消并点击「保存点位」。","放弃修改");
    }
    void importPoints(){
        auto path=QFileDialog::getOpenFileName(this,"读取 MYGIS 同名点",QFileInfo(original.layers.first().source).absolutePath(),"控制点 (*.json)");
        if(path.isEmpty())return;
        auto reg=readRegistration(path,dimensions());
        auto code=crsId(reg.crs);
        if(!code.startsWith("EPSG:"))problem("请使用带 EPSG 编号的控制点。");
        if(!discard())return;
        setReferenceCode(crs,code);
        {QSignalBlocker block(table);table->setRowCount(0);
            for(auto& p:reg.points){
                int i=appendRow();pair(i,0,p.pixel);pair(i,2,p.target);
                if(p.check)table->item(i,4)->setCheckState(Qt::Checked);
            }
            table->setCurrentCell(0,0);
        }
        dirty=false;refresh();
    }
    void exportPoints(){
        auto reg=collect();
        auto path=newFile(this,"保存同名点",suggestFile(shortName+"_点位","json",QFileInfo(target->text()).absolutePath()),"控制点 (*.json)");
        if(path.isEmpty())return;
        saveRegistration(reg,path);dirty=false;status->setText("已保存点位到 "+QFileInfo(path).fileName());
    }
    void submit(){
        auto reg=collect();
        auto fit=fitRegistration(reg);
        if(!fit.warnings.isEmpty()&&!confirm(this,"复核配准结果",fit.summary()+"\n\n"+fit.warnings.join("\n")+
            "\n\n仍要生成新的 GeoTIFF 和点位文件吗？","继续生成"))return;
        auto path=target->text().trimmed();
        if(path.isEmpty())problem("请选择输出位置。");
        if(QFileInfo(path).suffix().isEmpty())path+=".tif";
        auto dir=QFileInfo(path).absoluteDir();
        if(!dir.exists()&&!dir.mkpath("."))problem("无法创建输出文件夹。");
        auto& source=original.layers.first();
        runTask(this,"影像配准",[&]{
            if(!source.sourceState.isEmpty()&&!changedSource(source,describeSource(source)).isEmpty())
                problem("原图在外部发生了变化，请重新加载并核对控制点。");
            registerImage(source.image,reg,path);
            result=openLayer(path,true);
        });
        result.rasterStyle=source.rasterStyle;
        description="影像配准   ·   "+source.name+" → "+QFileInfo(path).fileName()+"\n"+
            crsId(reg.crs)+"   ·   仿射变换，保留原像元\n"+fit.summary();
        QSettings().setValue("results",dir.absolutePath());dirty=false;accept();
    }
public:
    Layer result;
    QString description;
    void reject() override {if(discard())QDialog::reject();}
    RegistrationDialog(QWidget* parent,const Project& map,const Layer& source):QDialog(parent){
        setWindowTitle("影像配准 · MYGIS");
        setWindowFlag(Qt::WindowMaximizeButtonHint);
        auto* outer=column(this,16,8);
        auto* top=row();top->addWidget(glyph("target","#008276",23));top->addWidget(text("影像配准","title"));
        auto* change=button("换图","folder");top->addWidget(change);top->addStretch();
        top->addWidget(text("目标坐标系","label"));
        auto preferred=map.crs.isEmpty()?"4326":crsId(map.crs);
        crs=spatialReferences(map,preferred);crs->setObjectName("registrationCRS");crs->setMinimumWidth(203);
        chooser=withReferenceSearch(crs);chooser->setToolTip("开始取点后坐标系会锁定。清空点位后可以更换。");top->addWidget(chooser,1);
        auto* load=button("读入点位");save=button("保存点位");top->addWidget(load);top->addWidget(save);
        outer->addLayout(top);

        auto* maps=row(nullptr,0,10);auto* lhs=column();auto* rhs=column();maps->addLayout(lhs,1);maps->addLayout(rhs,1);
        caption=text({},"label");caption->setMinimumWidth(1);caption->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        lhs->addWidget(caption);
        left=new TieCanvas(original);left->setObjectName("registrationSource");lhs->addWidget(left,1);
        if(!map.crs.isEmpty())reference=map;
        bool available=!reference.layers.isEmpty();
        auto* label=text(available?"2   参考地图   ·   "+crsId(reference.crs)+"    自动换算到目标坐标系":"2   填写已知坐标","label");
        rhs->addWidget(label);
        right=new TieCanvas(reference);right->setObjectName("registrationMap");rhs->addWidget(right,1);
        if(available)right->reset();
        else{
            right->hide();
            auto* holder=panel();auto* instructions=column(holder,17,10);instructions->addStretch();
            instructions->addWidget(glyph("target","#15857b",27));
            instructions->addWidget(text("可以直接输入已知坐标","heading"));
            instructions->addWidget(text("在原图点击格网交点，双击下表的 X 和 Y 填入对应坐标。经度或东向坐标在前。","muted",true));
            instructions->addWidget(text("如需双图取点，请先在主窗口打开带坐标的参考图层，再从「工程」进入影像配准。","muted",true));
            instructions->addStretch();rhs->addWidget(holder,1);
        }
        outer->addLayout(maps,5);
        auto* tip=row();
        guide=text(available?"左图新增点 → 右图为选中行定位    ·    滚轮缩放，按住空格拖动    ·    双击单元格修改":"左上外角为 (0, 0)，列向右、行向下，首个像元中心为 (0.5, 0.5)。","muted",true);
        tip->addWidget(guide,1);auto* add=button("手填一行","plus");auto* remove=button("删除选中行","remove");
        tip->addWidget(add);tip->addWidget(remove);outer->addLayout(tip);
        table=new QTableWidget(0,6);table->setObjectName("tiePoints");
        table->setHorizontalHeaderLabels({"原图列 →","原图行 ↓","目标 X · 经度 / 东","目标 Y · 纬度 / 北","仅检查，不参与拟合","偏差 · 像素"});
        table->setToolTip("原图左上外角为 (0, 0)，首个像元中心为 (0.5, 0.5)。右图取点会更新选中行。");
        for(int i=0;i<4;++i)table->setItemDelegateForColumn(i,new CoordinateDelegate(table,i<2?3:8));
        table->setShowGrid(false);table->setAlternatingRowColors(true);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->verticalHeader()->setDefaultSectionSize(29);table->setMinimumHeight(113);
        outer->addWidget(table,3);
        status=text({},"label",true);status->setMinimumHeight(41);status->setObjectName("registrationSummary");outer->addWidget(status);
        auto* bottom=row();bottom->addWidget(text("新 GeoTIFF","label"));
        target=new QLineEdit;target->setObjectName("registrationPath");
        target->setToolTip("另存新文件，不重采样。输出目录另有 .points.json 记录原图点位和误差。");
        auto* select=button("选择位置","folder");auto* cancel=button("取消");start=button("生成配准影像","check","primary");
        bottom->addWidget(target,1);bottom->addWidget(select);bottom->addSpacing(8);bottom->addWidget(cancel);bottom->addWidget(start);
        outer->addLayout(bottom);
        for(auto* b:findChildren<QPushButton*>())b->setAutoDefault(false);
        connect(add,&QPushButton::clicked,this,[this]{guard(this,[&]{auto i=appendRow();selectRow(i,0);table->editItem(table->item(i,0));});});
        connect(remove,&QPushButton::clicked,this,[this]{
            int i=table->currentRow();if(i<0)return;
            {QSignalBlocker block(table);table->removeRow(i);}
            dirty=true;refresh();
        });
        connect(load,&QPushButton::clicked,this,[this]{guard(this,[&]{importPoints();});});
        connect(save,&QPushButton::clicked,this,[this]{guard(this,[&]{exportPoints();});});
        connect(change,&QPushButton::clicked,this,[this]{guard(this,[&]{
            auto path=chooseImage(this);
            Layer image;runTask(this,"加载影像",[&]{image=openLayer(path,true);});
            if(discard())setSource(image);
        });});
        connect(select,&QPushButton::clicked,this,[this]{
            auto file=newFile(this,"保存配准影像",target->text(),"GeoTIFF (*.tif *.tiff)");
            if(!file.isEmpty())target->setText(file);
        });
        connect(left,&Canvas::sketch,this,[this](Geometry g){guard(this,[&]{auto* p=g->toPoint();recordPoint(true,{p->getX(),p->getY()});});});
        connect(right,&Canvas::sketch,this,[this](Geometry g){guard(this,[&]{auto* p=g->toPoint();recordPoint(false,{p->getX(),p->getY()});});});
        for(auto* mapView:{left,right})
            connect(mapView,&Canvas::drawError,this,[this](QString error){if(!error.isEmpty())status->setText(error);});
        connect(table,&QTableWidget::cellChanged,this,[this]{dirty=true;refresh();});
        connect(table,&QTableWidget::currentCellChanged,this,[this]{refresh();});
        connect(crs,&QComboBox::currentTextChanged,this,[this]{refresh();});
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(start,&QPushButton::clicked,this,[this]{guard(this,[&]{submit();});});
        resize(QSize(1110,795).boundedTo(screen()->availableGeometry().size()-QSize(42,65)));
        setSource(source);
    }
};
}
Layer registrationDialog(QWidget* parent,const Project& map,const Layer& layer,QString& info) {
    RegistrationDialog dialog(parent,map,layer);
    if(!dialog.exec())throw Cancelled();
    info=dialog.description;
    return dialog.result;
}
void MainWindow::georeference(){
    Layer image;
    if(auto* current=active();current&&current->raster&&!current->image.georeferenced)image=*current;
    else {
        auto path=chooseImage(this);
        runTask(this,"加载待配准影像",[&]{image=openLayer(path,true);});
    }
    auto scene=project;scene.view=canvas->view();
    QString record;
    auto result=registrationDialog(this,scene,image,record);
    auto next=project;
    if(next.crs.isEmpty()&&next.layers.size()==1&&next.layers.first().id==image.id)next.layers.clear();
    if(next.layers.isEmpty()&&next.crs.isEmpty())next.crs=result.crs();
    QRectF area;
    try{checkCompatible(next,result);area=layerExtent(result,next.crs);}
    catch(const std::exception& e){
        warn(this,"已配准并保存到 "+QDir::toNativeSeparators(result.source)+"\n"+QString::fromUtf8(e.what()),"请在新工程查看配准结果");
        return;
    }
    next.history<<record;if(next.history.size()>200)next.history.removeFirst();
    next.view=fitBounds(area,canvas->size(),.08);next.active=result.id;next.layers.prepend(result);
    commit(std::move(next),"影像配准",-1,true);
    notify("配准已完成。原图保留，点位与误差已保存到影像旁的 .points.json 文件。",6300);
}
}
