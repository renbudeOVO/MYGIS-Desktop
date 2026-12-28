#include "check.h"
#include "core/project.h"
#include "core/vector_io.h"
#include "raster_fixture.h"
#include "core/validation.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <cpl_string.h>

using namespace fixture;
using namespace mygis;
void run() {
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    QDir work(tmp.path());
    CHECK(work.mkdir("工程 A"));
    QDir folder(tmp.filePath("工程 A"));
    auto path=folder.filePath("地图, 01.mygis");
    QString source=folder.filePath("街区,甲.gpkg");
    exportVector(parcels(),source);
    auto raster=grid(folder.filePath("卫星,图.tif"));
    auto before=read(source);
    Project p;
    auto a=openLayer(source,false);
    auto b=a;b.id=QUuid::createUuid();b.embedded=true;b.visible=false;
    auto c=openLayer(raster.path,true);
    b.data.features.removeLast();
    b.data.features.first().values[0]=QString("新名字");
    b.data.fields.append({"raw",OFTBinary});
    b.data.features.first().values.append(QByteArray("A\0B",3));
    a.symbol.labelField=0;a.symbol.pointSize=13;
    c.opacity=.52;c.rasterStyle.mode="pseudo";c.rasterStyle.red=2;c.rasterStyle.ramp="thermal";c.rasterStyle.hideZero=true;c.rasterStyle.reversed=true;
    p.layers={a,b,c};p.active=b.id;p.crs=a.crs();
    p.view={114.1,30.1,.3,.2};
    p.history={"test","demo"};
    saveProject(p,path);
    CHECK(read(source)==before);
    CHECK(!read(path).contains(folder.absolutePath().toUtf8()));
    CHECK(work.rename("工程 A","新 位置"));
    folder=QDir(tmp.filePath("新 位置"));
    path=folder.filePath("地图, 01.mygis");
    auto loaded=readProject(path);
    CHECK(loaded.layers.size()==3 && loaded.active==b.id && loaded.view==p.view);
    CHECK(!loaded.layers[1].visible && loaded.layers[1].embedded && loaded.layers[1].data.features.size()==1);
    CHECK(loaded.layers[0].name==loaded.layers[1].name && loaded.layers[0].id!=loaded.layers[1].id);
    CHECK(loaded.layers[0].symbol.pointSize==13);
    CHECK(loaded.layers[1].data.features[0].values[0].toString()=="新名字");
    CHECK(loaded.layers[1].data.features[0].values[1].toLongLong()==9007199254740993LL);
    CHECK(loaded.layers[1].data.features[0].values[4].toByteArray()==QByteArray("A\0B",3));
    CHECK(loaded.layers[1].data.features[0].geom->Equals(b.data.features[0].geom.get()));
    CHECK(loaded.layers[2].rasterStyle.ramp=="thermal"&&loaded.layers[2].rasterStyle.hideZero&&loaded.layers[2].rasterStyle.reversed);
    CHECK(loaded.layers[2].rasterStyle.red==2 && loaded.layers[2].opacity==.52);
    CHECK(loaded.history==p.history);
    QByteArray originalRevision;
    auto windowOne=readProject(path,{},&originalRevision);
    QByteArray secondRevision;
    auto windowTwo=readProject(path,{},&secondRevision);
    CHECK(originalRevision==secondRevision&&originalRevision==projectRevision(path));
    windowOne.description="第一窗口的编辑";
    auto newVersion=saveProject(windowOne,path,originalRevision);
    CHECK(newVersion!=originalRevision&&projectRevision(path)==newVersion);
    windowTwo.description="第二窗口的编辑";
    bool conflict=false;
    try{saveProject(windowTwo,path,secondRevision);}catch(const ProjectConflict&){conflict=true;}
    CHECK(conflict&&readProject(path).description==windowOne.description);
    FAILS(saveProject(windowTwo,path,QByteArray{}));
    QLockFile competing(path+".mygis-lock");CHECK(competing.tryLock());
    FAILS(saveProject(windowTwo,path,newVersion));competing.unlock();
    auto copy=folder.filePath("另存工程.mygis");
    auto copyRevision=saveProject(windowTwo,copy,QByteArray{});
    CHECK(copyRevision==projectRevision(copy));
    CHECK(readProject(copy).description==windowTwo.description);
    CHECK(readProject(path).description==windowOne.description);
    auto root=QJsonDocument::fromJson(read(copy)).object();
    auto edits=root.value("layers").toArray()[1].toObject();
    auto snapshot=edits["snapshot"].toObject();
    auto feature=snapshot.value("features").toArray().at(0).toArray();
    auto invalid=[&](QJsonArray wrong) {
        auto records=snapshot;
        records.insert("features",QJsonArray{QJsonValue(wrong)});
        auto data=edits;data["snapshot"]=records;
        auto test=root;test["layers"]=QJsonArray{data};
        auto bad=folder.filePath("损坏.mygis");
        write(bad,QJsonDocument(test).toJson());
        FAILS(readProject(bad));
    };
    auto wrong=feature;wrong[0]="no number";invalid(wrong);
    wrong=feature;wrong[1]="";auto fields=feature[2].toArray();fields[1]="wrong type";wrong[2]=fields;invalid(wrong);
    wrong=feature;wrong[1]=QString::fromLatin1((QByteArray::fromBase64(feature[1].toString().toLatin1())+"tail").toBase64());invalid(wrong);
    wrong=feature;wrong[1]="bad base64";invalid(wrong);
    fields=feature[2].toArray();fields[4]="%%%";wrong=feature;wrong[2]=fields;invalid(wrong);
    FAILS(requireLocalFileName("https://example.invalid/"));
    FAILS(requireLocalFileName("//server/share"));
    FAILS(requireLocalFileName("NUL"));
    requireLocalFileName("E:/local/影像.vrt");
    CHECK(!GetGDALDriverManager()->GetDriverByName("WMS"));
    auto prefixes=VSIGetFileSystemsPrefixes();
    CHECK(CSLFindString(prefixes,"/vsicurl/")==-1);CSLDestroy(prefixes);
    auto src=folder.filePath("街区,甲.gpkg"), other=folder.filePath("replaced.gpkg");
    CHECK(QFile::rename(src,other));FAILS(readProject(path));
    auto restored=readProject(path,{{src,other}});
    CHECK(restored.layers.size()==3);
    auto legacy=folder.filePath("v1.txt");
    write(legacy,"replaced.gpkg,2,1,2,3\n卫星,图.tif,1\n");
    auto old=readProject(legacy);CHECK(old.layers.size()==2 && old.layers.first().symbol.color==QColor(1,2,3));
    auto saved=read(path);
    FAILS(saveProject(p,source));
    Task t;t.stop=true;TaskScope scope(&t);
    FAILS(saveProject(p,path));CHECK(read(path)==saved);
}
GIS_TESTS(run)
