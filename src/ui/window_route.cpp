#include "ui/window.h"
#include "ui/jobs.h"
#include "ui/widgets.h"
#include "core/context.h"
#include "core/geo.h"
#include "core/project.h"
#include "analysis/operation.h"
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
QStringList splitCodes(const QLineEdit* field) {
    return field->text().split(QRegularExpression("[,，;；\\s]+"),Qt::SkipEmptyParts);
}
}

void MainWindow::planRoute() {
    if(std::none_of(project.layers.cbegin(),project.layers.cend(),lineLayer)) {
        if(confirm(this,"添加路网","请添加带坐标系的道路中心线，或在练习地图中使用「城市道路」。","添加数据"))chooseData();
        if(std::none_of(project.layers.cbegin(),project.layers.cend(),lineLayer))return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle("最短路径 · MYGIS");
    auto* root=column(&dialog,0,0);
    auto* header=panel();
    auto* head=row(header,18);
    head->addWidget(glyph("route","#087a6d",24));head->addWidget(text("最短路径","title"));head->addStretch();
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
    auto* cost=box();cost->addItems({"路程最短  ·  按椭球距离","时间最少  ·  按速度估算"});form->addRow("路径目标",cost);
    auto* speed=box();form->addRow("速度字段",speed);
    auto spin=[](double value,double min,double max,QString unit,int digits) {
        auto* f=new QDoubleSpinBox;f->setDecimals(digits);f->setRange(min,max);
        f->setValue(value);f->setSuffix(unit);return f;
    };
    auto* fallback=spin(30,.1,1000," km/h",1);
    form->addRow("缺省速度",fallback);
    auto costChange=[&] {
        form->setRowVisible(speed,cost->currentIndex()==1);
        form->setRowVisible(fallback,cost->currentIndex()==1);
    };
    connect(cost,&QComboBox::currentIndexChanged,&dialog,costChange);costChange();
    auto* radius=spin(150,0,1e7," m",1);form->addRow("选点吸附半径",radius);
    auto* tolerance=spin(.01,0,100," m",3);form->addRow("节点连接容差",tolerance);
    auto* crossing=new QCheckBox("连接同层交叉口（适用于未打断的平面路网）");form->addRow(crossing);
    auto* level=box();form->addRow("高架层级",level);
    connect(crossing,&QCheckBox::toggled,&dialog,[&]{form->setRowVisible(level,crossing->isChecked());});
    form->setRowVisible(level,false);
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
        for(auto* c:{direction,speed,level}) {
            c->clear();
            c->addItem(c==direction?"所有道路双向通行":c==level?"不区分层级":"全部使用缺省速度",-1);
            for(int i=0;i<data.fields.size();++i)c->addItem(data.fields[i].name,i);
        }
        int field=findField(data,{"oneway","directionality","单行","方向"});
        int unknowns=0;
        if(field>=0)for(const auto& f:data.features)if(f.values.value(field).toString().trimmed().isEmpty())++unknowns;
        bool missing=field>=0 &&unknowns==data.features.size();
        if(!missing)choose(direction,field);
        choose(speed,findField(data,{"maxspeed","speed","速度","限速"}));
        choose(level,findField(data,{"layer","level","层级"}));
        crossing->setChecked(l.name=="城市道路"&&l.embedded&&l.data.fields.size()==1);
        form->setRowVisible(only,!l.selected.isEmpty());only->setChecked(false);
        form->setRowVisible(motor,findField(data,{"fclass"})>=0);motor->setChecked(false);
        note->setText((missing?"方向字段全部为空，已按双向路网设置。\n":QString())+
            "选点时可按住 Shift 添加途经点。仅计算吸附后的路程，不含点到道路的距离。此工具不判断转弯禁令、交通状况或实际通行许可。");
    };
    connect(source,&QComboBox::currentIndexChanged,&dialog,refresh);refresh();
    body->addStretch();scroll->setWidget(panelBody);root->addWidget(scroll,1);
    root->addWidget(divider());
    auto* foot=row(nullptr,14,9);
    auto* no=button("取消");auto* pick=button("到地图选起终点","pointer","primary");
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
    routing.fastest=cost->currentIndex()==1;routing.speed=speed->currentData().toInt();
    routing.fallbackSpeed=fallback->value();routing.snapRadius=radius->value();
    routing.joinTolerance=tolerance->value();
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
    auto network=source.data;
    auto selected=source.selected;
    auto crs=project.crs;
    auto options=routing;
    RouteResult result;
    const bool only=routeSelection,motor=routeMotor;
    if(!tryTask(this,"计算路网路径",[&] {
        if(only)network=subset(network,selected);
        if(motor) {
            int field=findField(network,{"fclass"});
            const QSet<QString> allowed={"motorway","motorway_link","trunk","trunk_link","primary","primary_link",
                "secondary","secondary_link","tertiary","tertiary_link","residential","living_street","unclassified",
                "service","track","road"};
            network.features.removeIf([&](const Feature& f){return !allowed.contains(f.values.value(field).toString().toLower());});
        }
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
         .arg(options.speed<0?"全部路段采用缺省速度。":QString("全网 %1 条缺速记录使用缺省速度。").arg(result.fallback));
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
} // namespace mygis
