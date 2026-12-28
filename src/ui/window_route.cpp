#include "ui/window.h"
#include "ui/jobs.h"
#include "ui/widgets.h"
#include "core/context.h"
#include "core/geo.h"
#include "core/project.h"
#include "analysis/operation.h"
#include "analysis/classify.h"
#include "analysis/vector.h"
#include <QCheckBox>
#include <QDateTime>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <algorithm>

namespace mygis {
namespace {
int findField(const VectorData& network,QStringList names) {
    for(int i=0;i<network.fields.size();++i)
        if(names.contains(network.fields.at(i).name,Qt::CaseInsensitive))return i;
    return -1;
}
bool lineLayer(const Layer& layer) {
    if(layer.raster||layer.crs().isEmpty()||layer.data.features.isEmpty())return false;
    for(const auto& f:layer.data.features)if(present(f.geom))return f.geom->getDimension()==1;
    return false;
}
int serviceGeometry(const Layer& layer){
    if(layer.raster||layer.crs().isEmpty())return -1;
    for(auto& f:layer.data.features)if(present(f.geom)){
        if(wkbFlatten(f.geom->getGeometryType())==wkbPoint)return 0;
        if(f.geom->getDimension()==2)return 2;
        break;
    }
    return -1;
}
VectorData transportNetwork(const Layer& source,bool only,bool motor){
    auto network=only?subset(source.data,source.selected):source.data;
    if(motor) {
        int field=findField(network,{"fclass"});
        const QSet<QString> allowed={"motorway","motorway_link","trunk","trunk_link","primary","primary_link",
            "secondary","secondary_link","tertiary","tertiary_link","residential","living_street","unclassified",
            "service","track","road"};
        network.features.removeIf([&](const Feature& f){return !allowed.contains(f.values.value(field).toString().toLower());});
    }
    return network;
}
QStringList splitCodes(const QLineEdit* field) {
    return field->text().split(QRegularExpression("[,，;；\\s]+"),Qt::SkipEmptyParts);
}
}

void MainWindow::planRoute(bool service) {
    if(std::none_of(project.layers.cbegin(),project.layers.cend(),lineLayer)) {
        if(confirm(this,"添加路网","请添加带坐标系的道路中心线，或在练习地图中使用「城市道路」。","添加数据"))chooseData();
        if(std::none_of(project.layers.cbegin(),project.layers.cend(),lineLayer))return;
    }
    if(service){
        auto missing=[&]{return std::none_of(project.layers.cbegin(),project.layers.cend(),[](const Layer& l){return serviceGeometry(l)==0;});};
        if(missing()){
            if(confirm(this,"需要设施点","请添加带坐标系的单点图层，或在练习地图中使用「公交站点」。","添加数据"))chooseData();
            if(missing())return;
        }
    }
    const QString dialogTitle=service?"路网可达范围":"最短路径";
    QDialog dialog(this);
    dialog.setWindowTitle(dialogTitle+" · MYGIS");
    auto* root=column(&dialog,0,0);
    auto* header=panel();
    auto* head=row(header,18);
    head->addWidget(glyph("route","#087a6d",24));head->addWidget(text(dialogTitle,"title"));head->addStretch();
    head->addWidget(text("路网分析","notice"));root->addWidget(header);root->addWidget(divider());
    auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);
    auto* panelBody=panel();auto* body=column(panelBody,18,12);
    auto* form=new QFormLayout;
    form->setVerticalSpacing(10);form->setHorizontalSpacing(14);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    body->addLayout(form);
    auto box=[] {
        auto* c=new QComboBox;
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(10);
        c->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);return c;
    };
    auto* source=box();int priority=-1;
    for(const auto& l:project.layers)if(lineLayer(l)) {
        source->addItem(l.name+"  ·  "+layerSummary(l),l.id);
        int score=(l.id==project.active?12:0)+(l.visible?1:0)+
            (l.name.contains("道路")||l.name.contains("road",Qt::CaseInsensitive)?8:0);
        if(score>priority){priority=score;source->setCurrentIndex(source->count()-1);}
    }
    form->addRow("道路图层",source);
    auto* only=new QCheckBox("仅用已选道路");form->addRow({},only);
    auto* motor=new QCheckBox("按 fclass 排除步道、台阶、自行车道等非机动车路段");
    form->addRow({},motor);
    QComboBox *facilities=nullptr,*locations=nullptr,*flow=nullptr;
    QCheckBox *limitSites=nullptr,*limitTargets=nullptr;
    QDoubleSpinBox *budget=nullptr;
    if(service){
        facilities=box();facilities->setObjectName("serviceSites");
        locations=box();locations->setObjectName("serviceTargets");locations->addItem("不评估其他位置");
        int best=-1;
        for(const auto& layer:project.layers){
            auto kind=serviceGeometry(layer);
            if(kind<0)continue;
            auto caption=layer.name+"  ·  "+layerSummary(layer);
            if(kind==0){
                facilities->addItem(caption,layer.id);
                int score=(layer.name.contains("站点")?10:0)+(layer.id==project.active?5:0);
                if(score>best){best=score;facilities->setCurrentIndex(facilities->count()-1);}
            }
            locations->addItem(caption+(kind==2?"  ·  取面内点":""),layer.id);
        }
        form->addRow("设施点",facilities);
        limitSites=new QCheckBox;form->addRow({},limitSites);
        flow=box();flow->setObjectName("travelDirection");
        flow->addItems({"前往最近设施","从设施向外出发"});form->addRow("行进方向",flow);
        form->addRow("评估点或地块",locations);
        limitTargets=new QCheckBox;form->addRow({},limitTargets);
        auto limitSelection=[&](QComboBox* c,QCheckBox* check,const QString& label){
            auto set=[&,c,check,label]{
                auto id=c->currentData().toUuid();
                auto n=id.isNull()?0:requireLayer(project,id).selected.size();
                check->setChecked(false);form->setRowVisible(check,n>0);
                check->setText(QString("仅用选中的 %1 个%2").arg(n).arg(label));
            };
            connect(c,&QComboBox::currentIndexChanged,&dialog,set);set();
        };
        limitSelection(facilities,limitSites,"设施");limitSelection(locations,limitTargets,"位置");
    }
    auto* cost=box();cost->addItems({"路程最短  ·  按椭球距离","时间最少  ·  按速度估算"});form->addRow("路径目标",cost);
    auto* speed=box();form->addRow("速度字段",speed);
    auto* reverseSpeed=box();form->addRow("逆向速度字段",reverseSpeed);
    auto spin=[](double value,double min,double max,QString unit,int digits) {
        auto* f=new QDoubleSpinBox;f->setDecimals(digits);f->setRange(min,max);
        f->setValue(value);f->setSuffix(unit);return f;
    };
    if(service){
        budget=spin(500,.01,1e7," 米",2);budget->setObjectName("serviceBudget");
        form->insertRow(form->rowCount()-2,"可达上限",budget);
    }
    auto* fallback=spin(service?5:30,.1,1000," km/h",1);
    form->addRow("缺省速度",fallback);
    auto costChange=[&] {
        if(service){
            bool time=cost->currentIndex()==1;
            budget->setSuffix(time?" 分钟":" 米");budget->setValue(time?10:500);
        }
        form->setRowVisible(speed,cost->currentIndex()==1);
        form->setRowVisible(reverseSpeed,cost->currentIndex()==1);
        form->setRowVisible(fallback,cost->currentIndex()==1);
    };
    connect(cost,&QComboBox::currentIndexChanged,&dialog,costChange);costChange();
    auto* radius=spin(150,0,1e7," m",1);form->addRow("选点吸附半径",radius);
    auto* tolerance=spin(.01,0,100," m",3);form->addRow("节点连接容差",tolerance);
    auto* crossing=new QCheckBox("连接同层交叉口（适用于未打断的平面路网）");form->addRow(crossing);
    auto* level=box();form->addRow("高架层级",level);
    level->setToolTip("层级不同的路段中间点不会相连，完全重合的道路端点仍可相接。");
    form->addRow(divider());
    auto* direction=box();form->addRow("通行方向",direction);
    auto* codePanel=panel();auto* codes=new QFormLayout(codePanel);codes->setContentsMargins(0,0,0,0);
    auto* forward=new QLineEdit;auto* reverse=new QLineEdit;auto* both=new QLineEdit;auto* closed=new QLineEdit;
    codes->addRow("顺着线方向",forward);codes->addRow("逆着线方向",reverse);
    codes->addRow("双向",both);codes->addRow("禁止通行",closed);
    auto* unknown=new QCheckBox("空值和未列出的方向码按双向处理");codes->addRow(unknown);
    auto* hint=text("多个编码用逗号分隔。请对照道路数据说明核对方向。","muted",true);
    codes->addRow(hint);form->addRow(codePanel);
    connect(direction,&QComboBox::currentIndexChanged,&dialog,[&] {
        bool enabled=direction->currentData().toInt()>=0 &&direction->currentIndex()>=0;
        form->setRowVisible(codePanel,enabled);
        unknown->setChecked(false);
        if(!enabled)return;
        RouteOptions defaults;
        if(direction->currentText().compare("directionality",Qt::CaseInsensitive)==0) {
            defaults.forward={"0"};defaults.reverse={"1"};defaults.both={"2"};
        }
        forward->setText(defaults.forward.join(", "));reverse->setText(defaults.reverse.join(", "));
        both->setText(defaults.both.join(", "));closed->setText(defaults.closed.join(", "));
    });

    auto* note=text({},"muted",true);body->addWidget(note);
    auto refresh=[&] {
        const auto& l=requireLayer(project,source->currentData().toUuid());
        auto& data=l.data;
        for(auto* c:{direction,speed,reverseSpeed,level}) {
            c->clear();
            c->addItem(c==direction?"所有道路双向通行":c==level?"不区分层级":c==reverseSpeed?"与速度字段相同":"使用缺省速度",-1);
            for(int i=0;i<data.fields.size();++i)c->addItem(data.fields[i].name,i);
        }
        int field=findField(data,{"oneway","directionality","单行","方向"});
        int unknowns=0;
        if(field>=0)for(const auto& f:data.features)if(f.values.value(field).toString().trimmed().isEmpty())++unknowns;
        bool missing=field>=0 &&unknowns==data.features.size();
        if(!missing)choose(direction,field);
        choose(speed,findField(data,{"maxspeed:forward","maxspeed","speed","速度","限速"}));
        choose(reverseSpeed,findField(data,{"maxspeed:backward","speed_ba","逆向速度"}));
        choose(level,findField(data,{"layer","level","层级"}));
        crossing->setChecked(false);
        form->setRowVisible(only,!l.selected.isEmpty());only->setChecked(false);
        form->setRowVisible(motor,findField(data,{"fclass"})>=0);motor->setChecked(false);
        note->setText((missing?"方向字段全部为空，已按双向路网设置。\n":QString())+
            (service?QString("按路程或时间截取可达的道路。用面内代表点评估地块，未吸附和路网不通会单独标记。"):QString("选点时按住 Shift 添加途经点。"))+
            "距离从吸附位置算起，未计入点到道路的距离。工具不判断转弯禁令、交通状况或实际通行许可。");
    };
    connect(source,&QComboBox::currentIndexChanged,&dialog,refresh);refresh();
    body->addStretch();scroll->setWidget(panelBody);root->addWidget(scroll,1);
    root->addWidget(divider());
    auto* foot=row(nullptr,14,9);
    auto* no=button("取消");auto* pick=button(service?"计算可达范围":"到地图选起终点",service?"play":"pointer","primary");
    foot->addStretch();foot->addWidget(no);foot->addWidget(pick);root->addLayout(foot);
    connect(no,&QPushButton::clicked,&dialog,&QDialog::reject);
    connect(pick,&QPushButton::clicked,&dialog,&QDialog::accept);
    dialog.resize(550,std::min(int(panelBody->sizeHint().height()+145),std::max(420,screen()->availableGeometry().height()-110)));
    if(!dialog.exec())return;
    routeLayer=source->currentData().toUuid();
    routeSelection=only->isChecked();routeMotor=motor->isChecked();
    routing=RouteOptions{};
    routing.direction=direction->currentData().toInt();
    routing.forward=splitCodes(forward);routing.reverse=splitCodes(reverse);
    routing.both=splitCodes(both);routing.closed=splitCodes(closed);
    routing.unknownAsBoth=unknown->isChecked();
    routing.connectCrossings=crossing->isChecked();routing.level=level->currentData().toInt();
    routing.fastest=cost->currentIndex()==1;routing.speed=speed->currentData().toInt();routing.reverseSpeed=reverseSpeed->currentData().toInt();
    routing.fallbackSpeed=fallback->value();routing.snapRadius=radius->value();
    routing.joinTolerance=tolerance->value();
    if(service){
        calculateService(facilities->currentData().toUuid(),locations->currentData().toUuid(),
             limitSites->isChecked(),limitTargets->isChecked(),flow->currentIndex()==0,budget->value());
        return;
    }
    if(!requireLayer(project,routeLayer).visible) {
        auto next=project;
        for(auto& l:next.layers)if(l.id==routeLayer)l.visible=true;
        commit(std::move(next),"显示道路图层");
    }
    setMode(Mode::Route);
    notify("先点起点，再点终点。按住 Shift 可添加途经点。",6500);
}


void MainWindow::finishRoute(const QPolygonF& stops) {
    const auto& source=requireLayer(project,routeLayer);
    VectorData network;
    auto crs=project.crs;
    auto options=routing;
    RouteResult result;
    const bool only=routeSelection,motor=routeMotor;
    if(!tryTask(this,"计算路网路径",[&] {
        network=transportNetwork(source,only,motor);
        result=shortestPath(network,stops,crs,options);
    })) {
        hint("请重新选点，或按 Esc 退出路径分析。");return;
    }
    auto next=project;
    auto routeTitle=options.fastest?"时间最少路径":"最短路径";
    auto distance=result.meters>=1000?QString("%1 千米").arg(result.meters/1000,0,'f',3):
                                      QString("%1 米").arg(result.meters,0,'f',1);
    QString summary=QString("%1   ·   %2").arg(routeTitle,distance);
    if(options.fastest)summary+=QString("   ·   约 %1 分钟").arg(result.minutes,0,'f',1);
    QStringList details;
    details<<QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss")+"   "+summary;
    details<<QString("输入道路  %1%2%3").arg(source.name,only?"（仅选择）":"",motor?"（按 fclass 筛选）":"");
    details<<QString("使用 %1 条道路记录   ·   路网 %2 个节点，%3 段").arg(result.traversed.size()).arg(result.nodes).arg(result.segments);
    details<<QString("方向字段  %1    连接交叉口  %2    容差 %3 m").arg(options.direction<0?"全部双向":network.fields[options.direction].name,
                 options.connectCrossings?"是":"否").arg(options.joinTolerance);
    for(int i=0;i<stops.size();++i)
        details<<QString("点 %1  %2, %3  (%4)    吸附偏移 %5 m").arg(i+1).arg(stops[i].x(),0,'g',13)
                 .arg(stops[i].y(),0,'g',13).arg(crsId(crs)).arg(result.offsets[i],0,'f',2);
    if(result.unknown)details<<QString("全网 %1 条方向未知，按双向处理。").arg(result.unknown);
    if(options.fastest)details<<QString("缺省速度 %1 km/h，%2").arg(options.fallbackSpeed)
         .arg(options.speed<0&&options.reverseSpeed<0?"全部路段采用缺省速度。":QString("全网 %1 条缺速记录使用缺省速度。").arg(result.fallback));
    Layer path;path.data=std::move(result.path);path.embedded=true;path.name=QString(routeTitle)+" · "+distance;
    path.symbol.color=QColor("#d03875");path.symbol.outline=4.6;
    auto* line=path.data.features.first().geom->toLineString();
    Layer ends;ends.name="起终点 · "+distance;ends.embedded=true;
    ends.data.crs=path.data.crs;ends.data.geometryType=wkbPoint;ends.data.fields={{"位置",OFTString}};
    ends.symbol.pointSize=5.8;ends.symbol.color=QColor("#852951");ends.symbol.labelField=0;
    for(int i:{0,1}) {
        int index=i?line->getNumPoints()-1:0;
        ends.data.features.append({owned(new OGRPoint(line->getX(index),line->getY(index))),{i?"终点":"起点"},i+1});
    }
    next.active=path.id;
    next.layers.prepend(std::move(path));next.layers.prepend(std::move(ends));
    next.history<<details.join("\n");if(next.history.size()>200)next.history.removeFirst();
    setMode(Mode::Explore);
    commit(std::move(next),routeTitle);
    notify(summary+"\n起终点已吸附到道路，详情见「历史」。",9000);
}
void MainWindow::calculateService(QUuid facilities,QUuid locations,bool limitSites,bool limitTargets,
                                  bool inbound,double budget){
    const auto& source=requireLayer(project,routeLayer);
    const auto& origin=requireLayer(project,facilities);
    const auto* target=locations.isNull()?nullptr:&requireLayer(project,locations);
    bool asPoints=target&&serviceGeometry(*target)==2;
    ServiceResult result;
    const bool only=routeSelection,motor=routeMotor;
    const auto options=routing;
    if(!tryTask(this,"路网可达范围",[&]{
        auto network=transportNetwork(source,only,motor);
        auto starts=limitSites?subset(origin.data,origin.selected):origin.data;
        VectorData demand;
        if(target){
            demand=limitTargets?subset(target->data,target->selected):target->data;
            if(asPoints){
                auto locationsOnly=analyzeVector("surface",demand);
                if(locationsOnly.features.size()!=demand.features.size())problem("部分地块没有有效几何。请检查数据，或先单独运行「内部代表点」。");
                demand=std::move(locationsOnly);
            }
        }
        result=serviceNetwork(network,starts,budget,inbound,options,target?&demand:nullptr);
    }))return;
    const auto distance=QString::number(budget,'g',10)+(options.fastest?" 分钟":" 米");
    const auto length=QString::number(result.streetMeters/1000.,'f',2)+" 千米";
    QString flow=inbound?"前往最近设施":"从设施出发";
    const auto n=result.facilities.features.size();
    QString summary=QString("可达路段 %1　·　已吸附设施 %2 / %3").arg(length).arg(result.attached).arg(n);
    QStringList details;
    details<<QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss")+"   路网可达范围   "+flow+"   "+distance;
    details<<summary<<QString("道路  %1%2%3").arg(source.name,only?"（仅选中）":"",motor?"（按 fclass 筛选）":"");
    details<<"设施  "+origin.name+(limitSites?"（仅选中）":"");
    details<<QString("路网节点 %1，限额内节点 %2。吸附半径 %3 米，连接容差 %4 米。")
             .arg(result.nodes).arg(result.reached).arg(options.snapRadius).arg(options.joinTolerance);
    auto field=[&](int i,QString fallback){return i<0?fallback:source.data.fields.at(i).name;};
    details<<QString("方向 %1　层级 %2　同层交叉口连接 %3　未知码按双向 %4 条")
        .arg(field(options.direction,"全部双向"),field(options.level,"不区分"),options.connectCrossings?"是":"否").arg(result.unknown);
    if(options.fastest)details<<QString("速度 %1　逆向 %2　缺省 %3 km/h　缺速 %4 条")
        .arg(field(options.speed,"缺省"),field(options.reverseSpeed,"同速度字段")).arg(options.fallbackSpeed).arg(result.fallback);
    details<<"按吸附位置计算，未计入点到道路距离与转弯限制。路段几何从低成本端至高成本端绘制，同一路段双向覆盖只计一次。";
    auto next=project;
    Layer markers;markers.embedded=true;markers.name="设施 · "+origin.name;
    markers.data=std::move(result.facilities);
    markers.symbol.color=QColor("#2b4166");markers.symbol.pointSize=4.7;
    const auto roadColor=QColor("#087f79");
    Layer roads;roads.embedded=true;roads.name="路网可达 · "+distance;
    roads.data=std::move(result.streets);
    roads.symbol.color=roadColor;roads.symbol.outline=3.7;
    roads.symbol.classifyField=5;roads.symbol.scheme="interval";
    roads.symbol.breaks={budget*.25,budget*.50,budget*.75};
    roads.symbol.palette={QColor("#036859"),QColor("#03a08a"),QColor("#e1a63b"),QColor("#da6544")};
    if(!roads.data.features.isEmpty()){
        next.active=roads.id;next.layers.prepend(std::move(roads));
    }else{
        next.active=markers.id;details<<"没有可达路段，请检查方向、限额和点的位置。";
    }
    if(target){
        Layer assessed;assessed.embedded=true;
        assessed.name=(asPoints?"面内点 · ":"评估点 · ")+target->name;
        assessed.data=std::move(result.locations);assessed.symbol.pointSize=3.2;
        classify(assessed.symbol,assessed.data,int(assessed.data.fields.size())-1,"category",5,0,false);
        for(int i=0;i<assessed.symbol.categories.size();++i){
            auto label=assessed.symbol.categories[i];
            assessed.symbol.palette[i]=QColor(label=="范围内"?"#148874":label=="超出范围"?"#cb5731":"#7d8393");
        }
        QString amountSummary=QString("%1%2　限额内 %3 / %4").arg(assessed.name,limitTargets?"（仅选中）":"")
            .arg(result.within).arg(assessed.data.features.size());
        details<<amountSummary<<"绿色在范围内，橙色超出范围，灰色为无位置、无法吸附或沿路不可达。";
        summary+="\n"+amountSummary;
        next.layers.prepend(std::move(assessed));
    }
    next.layers.prepend(std::move(markers));
    next.history<<details.join("\n");if(next.history.size()>200)next.history.removeFirst();
    setMode(Mode::Explore);commit(std::move(next),"路网可达范围");
    notify(summary+"\n详情见「历史」，不含点到道路的距离。",9500);
}
} // namespace mygis
