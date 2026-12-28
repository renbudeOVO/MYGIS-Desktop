#include "check.h"
#include "analysis/route.h"
#include "analysis/vector.h"
#include "core/project.h"
#include <QJsonArray>
#include <QJsonDocument>
using namespace mygis;
using namespace fixture;

void synthetic() {
    VectorData lines;
    lines.crs="EPSG:32631";lines.geometryType=wkbLineString;
    lines.fields={{"oneway",OFTString},{"level",OFTInteger},{"kmh",OFTReal}};
    lines.features={
        {geometry("LINESTRING(500000 0,500100 0)"),{"F",0,10},1},
        {geometry("LINESTRING(500100 0,500100 100,500000 100,500000 0)"),{"B",0,80},2}};
    RouteOptions o;o.direction=0;
    auto solve=[&](QVector<QPointF> stops){return shortestPath(lines,stops,lines.crs,o);};
    auto direct=solve({{500020,5},{500090,-3}});
    CHECK(direct.meters>70&&direct.meters<70.04&&direct.traversed==QVector<int>{0});
    CHECK(direct.offsets==QVector<double>({5.,3.}));
    CHECK(solve({{500090,-3},{500020,5}}).meters>330);
    CHECK(solve({{500020,5},{500090,0},{500025,5}}).meters>400);
    FAILS(solve({{500020,5},{500020,5}}));
    FAILS(solve({{500020,5},{501090,0}}));
    o.fastest=true;o.speed=2;
    auto fast=solve({{500000,0},{500100,0}});
    CHECK(fast.traversed==QVector<int>{1} && fast.minutes>.225 && fast.minutes<.226);
    o.fastest=false;lines.features.removeLast();
    FAILS(solve({{500090,0},{500020,0}}));
    lines.features[0].values[0]="T";
    CHECK(solve({{500090,0},{500020,0}}).meters<71);
    FAILS(solve({{500020,0},{500090,0}}));
    lines.features[0].values[0]=QVariant();
    FAILS(solve({{500020,0},{500090,0}}));
    o.unknownAsBoth=true;
    CHECK(solve({{500020,0},{500090,0}}).unknown==1);
    lines.features[0].values[0]="B";
    lines.features.append({geometry("LINESTRING(500050 -100,500050 100)"),{"B",1,30},3});
    QVector<QPointF> turn{{500000,0},{500050,100}};
    FAILS(solve(turn));
    o.connectCrossings=true;o.level=1;
    FAILS(solve(turn));
    lines.features[1].values[1]=0;
    auto across=solve(turn);
    CHECK(across.meters>150 && across.meters<150.1);
    auto measured=analyzeVector("geometry",across.path);
    CHECK(std::abs(measured.features[0].values[4].toDouble()-across.meters)<1e-5);
    lines.features[1].geom=geometry("MULTILINESTRING((500100.05 0,500100 100),(500100 100,500050 100))");
    o.connectCrossings=false;FAILS(solve(turn));
    o.joinTolerance=.1;
    CHECK(solve(turn).meters>250);
    o.both={"F"};FAILS(solve(turn));
    o=RouteOptions{};o.joinTolerance=15;o.level=1;
    lines.features[0].geom=geometry("LINESTRING(500000 0,500050 0,500100 0)");
    lines.features[1].geom=geometry("LINESTRING(500100 12,500050 12,500000 12)");
    FAILS(solve({{500020,0},{500080,12}}));
    lines.features[1].geom=geometry("LINESTRING(500050 -100,500050 0,500050 100)");
    lines.features[1].values[1]=1;
    o.connectCrossings=true;
    FAILS(solve(turn));
    lines.features[1].values[1]=0;
    CHECK(solve(turn).meters>150);
}

void external() {
    QDir base(qEnvironmentVariable("MYGIS_PUBLIC_FIXTURES"));
    if(!qEnvironmentVariableIsSet("MYGIS_PUBLIC_FIXTURES"))return;
    auto cases=QJsonDocument::fromJson(read(base.filePath("routes.json"))).array();
    CHECK(cases.size()>=3);
    for(const auto& entry:cases) {
        const auto test=entry.toObject();
        auto layer=openLayer(base.filePath(test["path"].toString()),false,test["layer"].toString());
        auto& lines=layer.data;
        CHECK(lines.features.size()==test["features"].toInt());
        RouteOptions o;o.joinTolerance=0;
        if(test["oneway"].toBool()) {
            for(int i=0;i<lines.fields.size();++i)if(lines.fields[i].name=="oneway")o.direction=i;
            CHECK(o.direction>=0);
        }
        for(const auto& v:test["queries"].toArray()) {
            auto q=v.toObject();
            auto pt=[&](QString key){auto xy=q[key].toArray();return QPointF(xy[0].toDouble(),xy[1].toDouble());};
            auto result=shortestPath(lines,{pt("from"),pt("to")},"EPSG:4326",o);
            double meters=q["meters"].toDouble();
            printf("NetworkX reference %s: %.9f m. MYGIS: %.9f m. Vertices: %d/%d\n",
                   qPrintable(layer.name),meters,result.meters,result.nodes,test["nodes"].toInt());
            CHECK(std::abs(result.meters-meters)<.001);
            CHECK(result.unknown==0);
        }
    }
}
void run(){synthetic();external();}
GIS_TESTS(run)
