#include "check.h"
#include "analysis/route.h"
#include "analysis/vector.h"
#include "core/project.h"
#include "core/demo.h"
#include <QJsonArray>
#include <QJsonDocument>

using namespace mygis;
using namespace fixture;
namespace {
VectorData sites(const QVector<QPointF>& positions,const QString& crs="32631"){
    VectorData layer;layer.crs=crs;layer.geometryType=wkbPoint;
    for(auto p:positions)layer.features.append({owned(new OGRPoint(p.x(),p.y())),{},100+layer.features.size()});
    return layer;
}
void checkPartitions(const ServiceResult& result,double limit){
    double sum=0;
    for(const auto& f:result.streets.features){
        CHECK(f.values[3].toDouble()>0&&f.values[4].toDouble()>=0);
        CHECK(f.values[5].toDouble()<=limit+1e-7&&f.values[4].toDouble()<=f.values[5].toDouble());
        CHECK(!f.geom->IsEmpty()&&f.geom->IsValid());
        sum+=f.values[3].toDouble();
    }
    CHECK(std::abs(sum-result.streetMeters)<1e-7);
    double assigned=0;
    for(const auto& f:result.facilities.features)assigned+=f.values[f.values.size()-2].toDouble();
    CHECK(std::abs(assigned-sum)<1e-6);
}
void synthetic(){
    VectorData lines;lines.crs="32631";lines.geometryType=wkbLineString;
    auto road=geometry("LINESTRING(500000 0,500100 0)");
    lines.fields={{"dir",OFTString},{"ab",OFTReal},{"ba",OFTReal}};
    lines.features={{road,{"F",.6,.3},32}};
    const QPointF a(500000,0),b(500100,0),mid(500050,0);
    RouteOptions o;o.direction=0;o.snapRadius=10;
    auto origins=sites({a,b});
    auto queries=sites({{500030,0},{500090,1},{500200,100}});
    queries.features.append({{}, {},444});
    auto from=serviceNetwork(lines,origins,60.,false,o,&queries);
    auto to=serviceNetwork(lines,origins,60.,true,o,&queries);
    checkPartitions(from,60);checkPartitions(to,60);
    CHECK(std::abs(from.streetMeters-60)<1e-7&&std::abs(to.streetMeters-60)<1e-7);
    CHECK(from.attached==2&&from.within==1&&to.within==1);
    CHECK(from.streets.features.first().values[0]==1&&to.streets.features.first().values[0]==2);
    CHECK(from.locations.features[1].values.last()=="超出范围"&&from.locations.features[1].values[3].toDouble()>90);
    CHECK(to.locations.features[1].values.last()=="范围内"&&to.locations.features[1].values[3].toDouble()>10);
    CHECK(to.locations.features[2].values.last()=="超出吸附半径"&&to.locations.features[2].values[3].isNull());
    CHECK(to.locations.features[3].values.last()=="无位置");
    auto single=sites({mid});
    auto endpoints=sites({a,b});
    auto outgoing=serviceNetwork(lines,single,30,false,o,&endpoints);
    auto incoming=serviceNetwork(lines,single,30,true,o,&endpoints);
    CHECK(outgoing.locations.features[0].values.last()=="沿路不可达");
    CHECK(incoming.locations.features[1].values.last()=="沿路不可达");
    CHECK(outgoing.streets.features[0].geom->toLineString()->getX(1)>500079.9);
    CHECK(incoming.streets.features[0].geom->toLineString()->getX(1)<500020.1);
    lines.features[0].values[0]="B";
    auto same=sites({mid,mid,{500050,2},{500050,20}});
    auto repeated=serviceNetwork(lines,same,30,false,o);
    CHECK(repeated.attached==3&&repeated.streets.features.size()==2&&std::abs(repeated.streetMeters-60)<.00001);
    CHECK(repeated.facilities.features[1].values.last().toString().contains("同址"));
    for(const auto& f:repeated.streets.features)CHECK(f.values[0].toInt()==1);
    checkPartitions(repeated,30);
    auto left=sites({a,b});
    auto gap=serviceNetwork(lines,left,40,false,o);
    CHECK(gap.streets.features.size()==2&&std::abs(gap.streetMeters-80)<.00001);
    CHECK(gap.streets.features[0].geom->toLineString()->getX(1)<500040.01&&
          gap.streets.features[1].geom->toLineString()->getX(1)>500059.99);
    o.fastest=true;o.speed=1;o.reverseSpeed=2;
    auto both=serviceNetwork(lines,origins,8,false,o);
    auto reverse=serviceNetwork(lines,origins,8,true,o);
    checkPartitions(both,8);checkPartitions(reverse,8);
    CHECK(both.streetMeters>100&&both.streetMeters<100.1&&std::abs(reverse.streetMeters-both.streetMeters)<1e-7);
    CHECK(std::abs(both.streets.features[0].geom->toLineString()->getX(1)-500066.666667)<.0001);
    CHECK(std::abs(reverse.streets.features[0].geom->toLineString()->getX(1)-500033.333333)<.0001);
    auto ab=shortestPath(lines,{a,b},"32631",o);
    auto ba=shortestPath(lines,{b,a},"32631",o);
    CHECK(std::abs(ab.minutes*2.-ba.minutes)<1e-9&&ab.minutes>10.&&ab.minutes<10.01);
    lines.features[0].values[2]=0;
    auto fallback=serviceNetwork(lines,left,8,false,o);CHECK(fallback.fallback==1);
    FAILS(serviceNetwork(lines,left,0,false,o));
    FAILS(serviceNetwork(lines,sites({{0,0}}),1,false,o));
    FAILS(serviceNetwork(lines,parcels(),1,false,o));
    // Start exactly at a shared endpoint. The inward and outward frontiers are distinct.
    o.fastest=false;
    lines.features={{geometry("LINESTRING(500000 0,500050 0)"),{"F",1,1},100},
                    {geometry("LINESTRING(500050 0,500100 0)"),{"F",1,1},101}};
    auto forward=serviceNetwork(lines,single,30,false,o);
    auto backward=serviceNetwork(lines,single,30,true,o);
    CHECK(forward.streets.features.size()==1&&forward.streets.features[0].values[2].toInt()==101);
    CHECK(backward.streets.features.size()==1&&backward.streets.features[0].values[2].toInt()==100);
    auto off=sites({{500050,.001}});
    CHECK(std::abs(serviceNetwork(lines,off,30,false,o).streetMeters-30)<1e-7);
    Task cancel;cancel.stop=true;TaskScope scope(&cancel);FAILS(serviceNetwork(lines,single,30,true,o));
}
void external(){
    if(!qEnvironmentVariableIsSet("MYGIS_PUBLIC_FIXTURES"))return;
    QDir root(qEnvironmentVariable("MYGIS_PUBLIC_FIXTURES"));
    auto cases=QJsonDocument::fromJson(read(root.filePath("service.json"))).array();
    CHECK(cases.size()==3);
    for(const auto& entry:cases){
        auto test=entry.toObject();
        auto network=openLayer(root.filePath(test["path"].toString()),false,test["layer"].toString());
        QVector<QPointF> from;
        for(auto xy:test["origins"].toArray())from<<QPointF(xy.toArray().at(0).toDouble(),xy.toArray().at(1).toDouble());
        auto facilities=sites(from,"4326");
        RouteOptions options;options.joinTolerance=0;
        for(int i=0;i<network.data.fields.size();++i)if(network.data.fields[i].name=="oneway")options.direction=i;
        CHECK(test["tests"].toArray().size()==4);
        for(const auto& q:test["tests"].toArray()){
            double limit=q.toObject()["bound"].toDouble();
            auto result=serviceNetwork(network.data,facilities,limit,q.toObject()["inbound"].toBool(),options);
            const auto expected=q.toObject()["meters"].toDouble();
            printf("NetworkX %s %d nodes %.6f m. MYGIS %d nodes %.6f m.\n",qPrintable(network.name),
                   q.toObject()["nodes"].toInt(),expected,result.reached,result.streetMeters);
            CHECK(std::abs(expected-result.streetMeters)<.001);
            CHECK(result.attached==5&&result.reached==q.toObject()["nodes"].toInt());
            checkPartitions(result,limit);
        }
    }
}
void run(){
    synthetic();external();
    QTemporaryDir dir;CHECK(dir.isValid());
    auto sample=sampleProject(dir.path());
    auto find=[&](QString name)->const VectorData&{
        for(const auto& l:sample.layers)if(l.name==name)return l.data;
        problem("练习图层缺失。");
    };
    auto places=analyzeVector("surface",find("城市地块"));
    RouteOptions o;o.connectCrossings=true;o.snapRadius=150;
    auto result=serviceNetwork(find("城市道路"),find("公交站点"),500,true,o,&places);
    checkPartitions(result,500);
    printf("Practice map: %d attached facilities, %d locations within 500 m, %.2f m reachable roads.\n",
           result.attached,result.within,result.streetMeters);
    CHECK(result.attached==34&&result.within>0&&result.within<810);
    auto file=dir.filePath("覆盖路网.gpkg");
    exportVector(result.streets,file);
    auto loaded=openLayer(file,false);
    CHECK(loaded.data.features.size()==result.streets.features.size());
}
}
GIS_TESTS(run)
