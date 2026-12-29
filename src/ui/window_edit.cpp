#include "core/maps.h"
#include "ui/window.h"
#include "ui/dialogs.h"
#include "ui/jobs.h"
#include "ui/widgets.h"
#include "ui/tool_dialog.h"
#include "core/geo.h"
#include "core/edit.h"
#include "core/vector_io.h"
#include "core/project.h"
#include <QFormLayout>
#include <QDialog>
#include <QLineEdit>
#include <QInputDialog>
#include <QDateTime>

namespace mygis {
void MainWindow::beginDraw(Mode mode) {
    if(mode==Mode::Vertex||mode==Mode::Explore) {
        auto* l=active();
        if(!l||l->raster)problem("请先选择一个矢量图层。");
        if(!l->shown()||l->opacity==0)problem("请先显示选中的图层，确保能看见编辑位置。");
        if(mode==Mode::Vertex) {
            if(l->selected.size()!=1)problem("请先用「识别」选中一个要素，再选择编辑顶点。");
            int i=*l->selected.cbegin();
            if(vertices(l->data.features.at(i).geom).isEmpty())problem("此要素没有几何，无法编辑顶点。");
            setMode(mode);notify("拖动白色顶点 · 双击边线插点 · 右击顶点删除 · Esc 完成",5500);return;
        }
        if(OGR_GT_HasZ(l->data.geometryType)||OGR_GT_HasM(l->data.geometryType))
            problem("当前图层包含高程或测量值。请新建二维图层绘制。");
        auto type=wkbFlatten(l->data.geometryType);
        if(type==wkbUnknown)type=wkbFlatten(inferredGeometry(l->data));
        if(type==wkbPolygon || type==wkbMultiPolygon)mode=Mode::Polygon;
        else if(type==wkbLineString || type==wkbMultiLineString)mode=Mode::Line;
        else if(type==wkbPoint || type==wkbMultiPoint)mode=Mode::Point;
        else problem("混合图层请先按几何类型分开，再追加要素。");
    } else {
        auto next=project;
        bool empty=next.layers.isEmpty();
        QString type=mode==Mode::Point?"点":mode==Mode::Line?"线":"面";
        QDialog dialog(this);dialog.setWindowTitle("新建"+type+"图层");
        auto* box=column(&dialog,20,12);dialog.setMinimumWidth(405);
        box->addWidget(text("新建"+type+"图层","heading"));
        auto* name=new QLineEdit("我的"+type+"图层");box->addWidget(name);
        QComboBox* ref=nullptr;
        if(empty) {
            box->addWidget(text("坐标系","label"));
            ref=spatialReferences(project,next.crs.isEmpty()?"4326":crsId(next.crs));box->addWidget(withReferenceSearch(ref));
        } else box->addWidget(text("使用当前地图的坐标系  ·  "+crsId(project.crs),"muted"));
        box->addWidget(text("新图层随工程保存。可在属性表里添加字段，完成后可独立导出。","muted",true));
        auto* actions=row();box->addLayout(actions);
        auto* cancel=button("取消");auto* go=button("开始绘制","edit","primary");
        actions->addStretch();actions->addWidget(cancel);actions->addWidget(go);
        connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
        connect(go,&QPushButton::clicked,&dialog,[&] {
            guard(&dialog,[&] {
                if(name->text().trimmed().isEmpty())problem("请输入图层名称。");
                if(ref)next.crs=asWkt(parseCrs(targetReference(ref),true));
                dialog.accept();
            });
        });
        name->selectAll();
        if(dialog.exec()!=QDialog::Accepted)return;
        Layer l;l.embedded=true;l.name=name->text().trimmed();l.data.crs=next.crs;
        l.symbol.color=QColor("#df713c");l.symbol.pointSize=5.5;l.symbol.outline=2.2;
        l.data.geometryType=mode==Mode::Point?wkbPoint:mode==Mode::Line?wkbLineString:wkbPolygon;
        l.data.fields={{"名称",OFTString},{"备注",OFTString}};
        next.active=l.id;next.layers.prepend(l);
        if(empty && !next.view.isValid()) {
            auto sr=parseCrs(next.crs);
            next.view=sr.IsGeographic()?QRectF(73,15,62,40):QRectF(-5000,-5000,10000,10000);
        }
        commit(std::move(next),"新建"+type+"图层",-1,empty);
    }
    setMode(mode);notify(instruction(mode));
}
void MainWindow::newFeature(Geometry shape) {
    guard(this,[&] {
        if(!active()||active()->raster)problem("请选择要编辑的矢量图层。");
        changeLayer("绘制要素",[&](Layer& l){appendGeometry(l,shape,project.crs);});
        hint("已添加要素   ·   F6 填写属性，Esc 结束绘制，Ctrl+Z 撤销");
    });
}
void MainWindow::editVertex(QPointF position,double radius,bool insert) {
    guard(this,[&] {
        const auto* l=active();
        if(!l||l->raster||!l->shown()||l->opacity<=0||l->selected.size()!=1)
            problem("请显示图层并选择一个要素。");
        int i=*l->selected.cbegin();
        const auto& g=l->data.features.at(i).geom;
        auto replacement=insert?insertedVertex(g,l->crs(),project.crs,position,radius):
                                removedVertex(g,l->crs(),project.crs,position,radius);
        changeLayer(insert?"插入顶点":"删除顶点",[&](Layer& x){x.data.features[i].geom=replacement;x.embedded=true;});
        hint(QString(insert?"已插入顶点":"已删除顶点")+"   ·   Ctrl+Z 撤销   ·   Esc 结束");
    });
}
void MainWindow::moveVertex(QPointF from,QPointF to,double radius) {
    guard(this,[&] {
        const auto* l=active();
        if(!l || l->raster || !l->shown() || l->opacity<=0 || l->selected.size()!=1)problem("请显示图层并选择一个要素。");
        int i=*l->selected.cbegin();
        auto geom=shiftedVertex(l->data.features.at(i).geom,l->crs(),project.crs,from,to,radius);
        changeLayer("移动顶点",[&](Layer& x){x.data.features[i].geom=geom;x.embedded=true;});
        hint("已移动顶点，Ctrl+Z 可撤销   ·   Esc 结束");
    });
}
void MainWindow::zoomSelection() {
    const auto* l=active();
    if(!l||l->raster||l->selected.isEmpty()){notify("请先选中地图要素或属性表记录。");return;}
    auto area=extentOf(l->data,l->selected);
    if(!area.isValid()){notify("所选记录没有可定位的几何。");return;}
    area=Transform(l->crs(),project.crs)(area);
    if(l->selected.size()==1 && area.width()<canvas->view().width()/40.) {
        auto center=area.center();
        area.setSize(area.size().expandedTo(canvas->view().size()/6.));
        area.moveCenter(center);
    }
    if(!l->shown()){auto next=project;revealLayer(next,l->id);commit(std::move(next),"显示图层");}
    canvas->fit(area,.22);
}
void MainWindow::deleteSelection() {
    const auto* l=active();
    if(!l||l->raster||l->selected.isEmpty()){notify("请先选择要删除的矢量要素。");return;}
    auto count=l->selected.size();
    if(!confirm(this,"删除选中的要素",QString("从工程图层「%1」删除 %2 个要素？\n原始数据不会被改写，可按 Ctrl+Z 撤销。").arg(l->name).arg(count),"删除"))return;
    setMode(Mode::Explore);
    changeLayer("删除选中要素",removeSelected);
    notify(QString("已从工程删除 %1 个要素，按 Ctrl+Z 撤销。").arg(count));
}
void MainWindow::editField(QUuid id,int rowIndex,int col,QVariant value) {
    auto* l=active();
    if(!l || l->id!=id || l->raster || rowIndex<0 || rowIndex>=l->data.features.size()
            || col<0 || col>=l->data.fields.size())return;
    const auto& current=l->data.features.at(rowIndex).values.at(col);
    if(current==value && current.isNull()==value.isNull())return;
    changeLayer("编辑属性",[&](Layer& layer) {
        layer.data.features[rowIndex].values[col]=value;
        layer.embedded=true;
    });
    hint("属性已更新   ·   保存工程会保留修改，原始数据不变");
}
void MainWindow::addField() {
    if(!active()||active()->raster)return;
    QDialog dialog(this);dialog.setWindowTitle("新建字段");dialog.setMinimumWidth(365);
    auto* body=column(&dialog,18,13);body->addWidget(text("新建属性字段","heading"));
    auto* form=new QFormLayout;form->setVerticalSpacing(11);
    auto* name=new QLineEdit;name->setPlaceholderText("例如  站点名称、面积");
    form->addRow("字段名",name);
    auto* type=new QComboBox;
    type->addItem("文本",int(OFTString));type->addItem("小数",int(OFTReal));
    type->addItem("整数",int(OFTInteger));type->addItem("长整数",int(OFTInteger64));type->addItem("日期",int(OFTDate));
    form->addRow("字段类型",type);
    body->addLayout(form);body->addWidget(text("字段初始为空，双击表格单元格即可填写。","muted",true));
    auto* line=row();auto* cancel=button("取消");auto* ok=button("新建","plus","primary");
    line->addStretch();line->addWidget(cancel);line->addWidget(ok);body->addLayout(line);
    connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    connect(ok,&QPushButton::clicked,&dialog,[&] {
        guard(&dialog,[&] {
            Field field{name->text(),OGRFieldType(type->currentData().toInt())};
            changeLayer("新建字段",[&](Layer& l){addAttribute(l.data,field);l.embedded=true;});
            dialog.accept();
        });
    });
    dialog.exec();
}
void MainWindow::info() {if(active())layerInfo(this,*active());}
void MainWindow::style() {
    if(!active())return;
    auto layer=*active();
    if(editStyle(this,layer,&project))changeLayer("编辑图层样式",[&](Layer& l){
        l.symbol=layer.symbol;l.rasterStyle=layer.rasterStyle;l.opacity=layer.opacity;
    });
}
void MainWindow::help(){openTool(guide(this));}
}
