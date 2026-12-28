#include "ui/window.h"
#include "ui/catalog.h"
#include "ui/tool_dialog.h"
#include "ui/dialogs.h"
#include "ui/widgets.h"
#include "ui/jobs.h"
#include "analysis/operation.h"
#include "core/geo.h"
#include "core/project.h"
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QInputDialog>
#include <QLineEdit>
#include <QUndoView>

namespace mygis {
namespace {
QString record(const Project& project,const Operation& req,const OperationResult& result) {
    const auto& def=spec(req.id);
    const auto& input=requireLayer(project,req.first);
    QStringList details;
    details<<QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss")+"   "+def.name;
    details<<"输入图层  "+input.name+(req.selectionA?QString("（选择 %1 条）").arg(input.selected.size()):QString{});
    if(req.id=="merge"){
        QStringList names;
        for(auto id:req.sources)names<<requireLayer(project,id).name;
        details<<"合并顺序  "+names.join(" → ")+(req.selectionA?"  仅已选":"  所有要素");
    }
    if(pointSurface(req.id)){
        auto& s=req.surface;
        details<<"数值  "+result.layer.image.analysis.value("field").toString()+QString("  ·  搜索半径 %1 米").arg(s.radius);
        if(!s.density)details<<QString("幂指数 %1  ·  邻点数 %2 到 %3").arg(s.power).arg(s.minimum).arg(s.maximum);
        if(!s.reference)details<<QString("自动网格  %1 米").arg(s.cell);
    }
    if(req.id=="hillshade")details<<QString("光照方位 %1°   高度 %2°   垂直夸张 %3 倍")
        .arg(req.raster.azimuth).arg(req.raster.altitude).arg(req.raster.exaggeration);
    if(req.id=="polygonize")details<<QString("第 %1 波段   %2邻域   最小 %3 个像元").arg(req.raster.band)
        .arg(req.eightConnected?"八":"四").arg(req.parameter);
    if(!req.second.isNull()) {
        const auto& b=requireLayer(project,req.second);
        details<<"参考图层  "+b.name+(req.selectionB?QString("（选择 %1 条）").arg(b.selected.size()):QString{});
    }
    if(!req.field.isEmpty())details<<"目标坐标系或字段  "+req.field;
    if(req.parameter!=0)details<<"参数  "+QString::number(req.parameter,'g',12);
    const auto& r=req.raster;
    if(bandPair(req.id))details<<QString("A 波段 %1   B 波段 %2   乘数 %3   偏移 %4").arg(r.band).arg(r.otherBand)
        .arg(r.scale,0,'g',12).arg(r.offset,0,'g',12);
    if(r.independentB)details<<QString("B 单独定标   乘数 %1   偏移 %2").arg(r.scaleB,0,'g',12).arg(r.offsetB,0,'g',12);
    if(req.id=="pca"||req.id=="kmeans"){
        QStringList bands;for(int b:r.bandOrder)bands<<QString::number(b);
        details<<"参与波段  "+(bands.isEmpty()?"全部光谱波段":bands.join(", "))+"   "+(r.standardize?"逐波段标准化":"原始像元值");
    }
    if(!r.formula.isEmpty())details<<"表达式  "+r.formula;
    if(!r.paths.isEmpty()) {
        QStringList inputs;
        for(const auto& path:r.paths)inputs<<QFileInfo(path).fileName();
        details<<"文件顺序  "+inputs.join(" → ");
    }
    if(!r.format.isEmpty())details<<"格式  "+r.format+"  "+r.dataType;
    details<<"结果  "+result.layer.name+"   ·   "+result.details;
    if(result.layer.raster)details<<"文件  "+QFileInfo(result.layer.source).fileName();
    return details.join("\n");
}
}
void MainWindow::process(const QString& id,const QRectF& clip) {
    if(id=="calc"||id=="summary"||id=="match"){attributeTool(id);return;}
    if(id=="profile") {
        if(std::none_of(project.layers.cbegin(),project.layers.cend(),[](const Layer& l){return l.raster;}))chooseData();
        if(project.layers.isEmpty())return;
        auto result=profileDialog(this,project);
        if(!result)return;
        auto next=project;
        next.history<<QString("地形剖面   %1   ·   %2 个采样点").arg(result->name).arg(result->data.features.size());
        if(next.history.size()>200)next.history.removeFirst();
        next.active=result->id;next.layers.prepend(std::move(*result));
        commit(std::move(next),"保存剖面采样点");
        notify("剖面采样点已添加。打开属性表可查看里程、高程和坡度。");
        return;
    }
    if(id=="compare"){
        if(project.layers.isEmpty())chooseData();
        if(project.layers.isEmpty())return;
        Project scene=project;scene.view=canvas->view();
        compareLayers(this,scene);return;
    }
    if(id=="georef"){georeference();return;}
    if(id=="coordinates"){coordinates();return;}
    if(id=="route"||id=="service"){planRoute(id=="service");return;}
    if(id=="batch"){batchConvert(this);return;}
    auto ready=[&] {
        int rasters=0,vectors=0;
        for(const auto& l:std::as_const(project.layers)) {
            if(l.raster)++rasters;else ++vectors;
        }
        int needV=(pairOperation(id)||id=="merge")?2:(!primaryRaster(id)||usesMask(id))?1:0;
        int needR=(multipleFiles(id)||id=="align")?2:primaryRaster(id)?1:0;
        return (rasters<needR?QString("至少 %1 个栅格图层").arg(needR):QString{})+
            ((rasters<needR&&vectors<needV)?" 和 ":"")+
            (vectors<needV?QString("至少 %1 个矢量图层").arg(needV):QString{});
    };
    auto missing=ready();
    if(!missing.isEmpty()) {
        if(confirm(this,"添加输入数据","「"+spec(id).name+"」需要"+missing+"。","添加数据"))chooseData();
        if(!ready().isEmpty())return;
    }
    if(id=="stats") {
        if(active()&&active()->raster){statistics(this,*active());return;}
        QStringList names;QVector<int> ids;
        for(int i=0;i<project.layers.size();++i) {
            auto& l=project.layers.at(i);
            if(l.raster) {names<<QString("%1   %2  ·  %3").arg(i+1).arg(l.name,layerSummary(l));ids<<i;}
        }
        bool ok=true;
        auto chosen=names.size()==1?names.first():QInputDialog::getItem(this,"像元统计","请选择栅格",names,0,false,&ok);
        if(ok&&names.contains(chosen))statistics(this,project.layers.at(ids[names.indexOf(chosen)]));
        return;
    }
    Project scene=project;scene.view=canvas->view();
    if(id=="rclip" && clip.isValid() && !clipSource.isNull())scene.active=clipSource;
    ToolDialog dialog(this,scene,id,clip);
    if(id=="rclip" && clip.isValid() && !clipDestination.isEmpty())
        if(auto* field=dialog.findChild<QLineEdit*>("outputFile"))field->setText(clipDestination);
    while(dialog.exec()==QDialog::Accepted) {
        auto req=dialog.request;
        OperationResult result;
        try {
            runTask(this,spec(id).name,[&]{result=execute(scene,req);});
        }catch(const Cancelled&){notify("操作已取消。");return;}
        catch(const std::exception& ex) {
            warn(this,QString::fromUtf8(ex.what()),"请检查输入或参数");
            continue;
        }
        auto next=project;
        next.history<<record(scene,req,result);
        if(next.history.size()>200)next.history.removeFirst();
        auto name=result.layer.name;
        auto taken=[&](const QString& n) {
            return std::any_of(next.layers.cbegin(),next.layers.cend(),[&](const Layer& l){return l.name==n;});
        };
        for(int n=2;taken(result.layer.name);++n)result.layer.name=name+" ("+QString::number(n)+")";
        QString details=result.layer.name+"   ·   "+result.details;
        if(result.layer.raster)details+="\n已保存到 "+QDir::toNativeSeparators(result.layer.source);
        else details+="\n结果随工程保存，可从「导出」另存文件。";
        try {checkCompatible(next,result.layer);}
        catch(const std::exception& e) {
            if(!result.layer.raster)throw;
            commit(std::move(next),spec(id).name);
            warn(this,details+"\n"+QString::fromUtf8(e.what()),"已输出文件，未自动叠加");return;
        }
        auto area=layerExtent(result.layer,next.crs);
        bool zoom=area.isValid() && (!scene.view.intersects(area) || id=="rclip" || id=="mask");
        if(zoom)next.view=fitBounds(area,canvas->size(),.08);
        next.active=result.layer.id;next.layers.prepend(std::move(result.layer));
        commit(std::move(next),spec(id).name,-1,zoom);
        notify(details,6300);hint(result.details+"  ·  按 Ctrl+Z 从工程移除结果");
        return;
    }
    if(dialog.drawClip) {
        clipSource=dialog.request.first;
        clipDestination=dialog.request.raster.output;
        setMode(Mode::Clip);
        notify("拖动选择裁剪区域，按 Esc 取消。");
    }
}
void MainWindow::showHistory() {
    QDialog dialog(this);dialog.setWindowTitle("工程历史");dialog.resize(660,515);
    auto* root=column(&dialog,18,12);root->addWidget(text("工程历史","title"));
    auto* tabs=new QTabWidget;root->addWidget(tabs,1);
    auto* log=new QPlainTextEdit;log->setReadOnly(true);
    QStringList reverse;
    for(auto it=project.history.crbegin();it!=project.history.crend();++it)reverse<<*it;
    log->setPlainText(reverse.isEmpty()?"使用工具箱进行分析后，输入、参数和结果会记录在这里。":reverse.join("\n\n"));
    tabs->addTab(log,"分析记录");
    auto* stack=panel();auto* layout=column(stack,12,8);
    layout->addWidget(text("单击即可回到任意一步。已经导出的独立文件会保留。","muted",true));
    auto* history=new QUndoView(&undo);history->setEmptyLabel("初始状态");history->setCleanIcon(icon("save"));
    layout->addWidget(history,1);tabs->addTab(stack,"本次编辑");
    auto* done=button("完成",{},"primary");root->addWidget(done,0,Qt::AlignRight);
    connect(done,&QPushButton::clicked,&dialog,&QDialog::accept);
    dialog.exec();
}
}
