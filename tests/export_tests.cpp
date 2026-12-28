#include "check.h"
#include "core/vector_io.h"
#include "core/vector_export.h"
#include "core/table.h"
#include "core/project.h"
#include <QFileInfo>
#include <limits>
using namespace mygis;
using namespace fixture;

namespace {
Layer source(){
    Layer l;l.name="采样点";
    auto& v=l.data;v.crs="4326";
    v.geometryType=wkbPoint;
    v.fields={{"长长的中文字段甲",OFTString},{"长长的中文字段乙",OFTString},{"FID",OFTInteger64},
        {"GEOM",OFTReal},{"日期",OFTDate},{"状态",OFTString}};
    v.features={{geometry("POINT(114 30)"),{"汉口","甲",qint64(9007199254740993LL),1.e-9,"2026/04/15","保留"},2},
                {geometry("POINT(114.2 30.6)"),{"汉口","乙",qint64(0),-7.5625,QVariant(),QVariant()},9},
                {geometry("POINT(114.1 30.4)"),{"武昌","丙",qint64(3),1.23,"2024/02/29","NULL"},16}};
    l.selected={0,2};
    return l;
}
void run(){
    QTemporaryDir temp;CHECK(temp.isValid());
    Layer layer=source();
    for(const QString format:{"shp","gpkg"}){
        auto target=temp.filePath("中文测试."+format);
        exportVector(layer.data,target);
        auto read=readVector(target);
        CHECK(read.fields.size()==6&&read.features.size()==3);
        CHECK(read.features[0].values.at(2).toLongLong()==9007199254740993LL);
        CHECK(!read.features[1].values[5].isValid()&&read.features[2].values[5].toString()=="NULL");
        CHECK(std::abs(read.features[0].values.at(3).toDouble()-1e-9)<1e-21);
        if(format=="shp"){
            auto names=actualFieldNames(layer.data.fields,"shp");
            CHECK(names[0]!=names[1]&&names[0].toUtf8().size()<=10&&names[1].toUtf8().size()<=10);
            CHECK(read.fields[0].name==names[0]&&read.fields[1].name==names[1]);
        }
    }
    auto test=layer.data;
    test.features[2].values[2]=std::numeric_limits<qint64>::max();
    auto longName=temp.filePath("长编号.shp");
    FAILS(exportVector(test,longName));
    CHECK(!QFileInfo::exists(longName));
    ExportPlan plan;plan.selectedOnly=true;plan.addId=true;plan.targetCrs="32650";
    plan.fields={{2,"编号",true},{0,"标签",false}};
    auto longLayer=layer;longLayer.data=test;
    exportPlanned(longLayer,plan,longName);
    auto subset=readVector(longName);
    CHECK(sameCrs(subset.crs,"32650")&&subset.features.size()==2);
    CHECK(subset.features[1].values.at(0).toString()=="9223372036854775807");
    CHECK(subset.features[1].values.at(2).toLongLong()==16&&subset.features.at(0).values.at(1).toString()=="汉口");
    test=layer.data;test.features[2].values[3]=1.e-27;
    FAILS(exportVector(test,temp.filePath("极小值.shp")));
    test.features[2].values[3]=-9.79e25;
    FAILS(exportVector(test,temp.filePath("极大值.shp")));
    test=layer.data;
    test.features[1].values[0]=QString(88,QChar(0x6d4b));
    FAILS(exportVector(test,temp.filePath("太宽.shp")));
    test=layer.data;
    test.features[0].values[5]=QStringLiteral("");
    test.features[1].values[5]=" ";
    test.features[2].values[5]=QVariant{};
    auto emptyName=temp.filePath("空字符串.gpkg");exportVector(test,emptyName);
    auto empty=readVector(emptyName);
    CHECK(!empty.features[0].values[5].isNull()&&empty.features[0].values[5].toString().isEmpty());
    CHECK(empty.features[1].values[5].toString()==" "&&empty.features[2].values[5].isNull());
    plan.pointXY=true;
    auto xy=temp.filePath("坐标.csv");
    exportPlanned(longLayer,plan,xy);
    auto rows=tableRows(xy,{});
    auto mapping=suggestedMapping(rows);
    CHECK(mapping.x>=0&&mapping.y>=0);
    CHECK(QFileInfo::exists(temp.filePath("坐标.prj"))&&QFileInfo::exists(temp.filePath("坐标.csvt")));
    CHECK(sameCrs(mapping.crs,"32650"));
    auto points=locateRows(rows,mapping);
    CHECK(points.features[0].geom->Distance(subset.features[0].geom.get())<.001);
    ExportPlan wkt;
    wkt.fields={{2,"长编号",true},{3,"海拔",false}};
    auto savedWkt=temp.filePath("几何表.csv");
    exportPlanned(layer,wkt,savedWkt);
    TableRead declared;declared.readSchema=true;
    auto raw=tableRows(savedWkt,declared);
    auto automatic=suggestedMapping(raw);automatic.inferNumbers=false;
    CHECK(automatic.wkt>=0&&sameCrs(automatic.crs,layer.crs()));
    auto wktPoints=locateRows(raw,automatic);
    CHECK(wktPoints.fields[1].type==OFTString&&wktPoints.fields[2].type==OFTReal);
    CHECK(wktPoints.features.first().values[1].toString()=="9007199254740993");
    plan.fields[0].name="X";
    FAILS(exportPlanned(layer,plan,temp.filePath("重复.csv")));
    plan.fields[1].name="x";
    FAILS(prepareExport(layer,plan));

    auto mixed=layer;mixed.data=parcels();
    auto reserved=layer;reserved.name="gpkg_contents";reserved.data=project(layer.data,parseCrs("32650"));
    auto d3=layer;d3.name="三维";d3.data.features[0].geom=geometry("POINT ZM(114 30 5 10)");
    auto layers=Layers{layer,mixed,reserved,d3};
    const auto names=packageLayerNames(layers);
    CHECK(names[1]!=names[0]&&names[2]!="gpkg_contents");
    auto one=temp.filePath("多图层.gpkg");exportPackage(layers,one);
    auto existing=read(one);FAILS(exportPackage(layers,one));CHECK(read(one)==existing);
    auto list=vectorLayers(one);CHECK(list.size()==4);
    for(auto name:names)CHECK(list.contains(name));
    CHECK(sameCrs(readVector(one,{names[2]}).crs,"32650"));
    auto parcel=readVector(one,{names[1]});
    CHECK(parcel.features.size()==2&&parcel.features[0].values[0].toString()=="汉口, A");
    auto first=readVector(one,{names[3]}).features[0].geom;
    CHECK(first->Is3D()&&first->IsMeasured()&&first->toPoint()->getM()==10);
    auto incomplete=temp.filePath("未完成.gpkg");
    mixed.data.features[0].values.clear();
    FAILS(exportPackage({layer,mixed},incomplete));CHECK(!QFileInfo::exists(incomplete));
    auto kml=source().data;
    kml.fields[0].name="Name";kml.fields[1].name="Description";
    auto filename=temp.filePath("地标.kml");
    exportVector(kml,filename);
    auto landmarks=readVector(filename);
    CHECK(landmarks.features.size()==3);
    CHECK(landmarks.features[0].values.contains("汉口")&&landmarks.features[0].values.contains("甲"));
    CHECK(landmarks.features[0].values.contains("9007199254740993"));
    CHECK(landmarks.features[0].values.contains("2026/04/15"));
    kml.fields[0].name="timestamp";kml.fields[1].name="原 始&描述";
    kml.features[0].values[1]="有 & 字符 <水> 与逗号,";
    auto tricky=temp.filePath("保留字.kml");exportVector(kml,tricky);
    auto restored=readVector(tricky);
    CHECK(restored.features.first().values.contains("汉口"));
    CHECK(restored.features.first().values.contains("有 & 字符 <水> 与逗号,"));
}
}
GIS_TESTS(run)
