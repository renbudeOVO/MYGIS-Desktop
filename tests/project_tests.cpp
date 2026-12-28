#include "check.h"
#include "core/project.h"
#include "core/vector_io.h"
#include "raster_fixture.h"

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
    c.opacity=.52;c.rasterStyle.mode="pseudo";c.rasterStyle.red=2;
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
    CHECK(loaded.layers[2].rasterStyle.red==2 && loaded.layers[2].opacity==.52);
    CHECK(loaded.history==p.history);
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
