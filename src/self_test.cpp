#include "core/context.h"
#include "core/demo.h"
#include "core/geo.h"
#include "core/project.h"
#include "core/vector_io.h"
#include "analysis/operation.h"
#include "analysis/selection.h"
#include "analysis/vector.h"
#include "map/layout.h"
#include "ui/window.h"
#include <gdal_priv.h>
#include <geos_c.h>
#include <QApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QElapsedTimer>
#include <QDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QThread>
#include <QScreen>
#include <QSettings>
#include <QDir>

namespace mygis {
int selfTest(QApplication& app,const QString& report) {
    if(report.trimmed().isEmpty())return 2;
    QDir folder(report);
    if(!folder.mkpath(".")||!folder.entryList(QDir::AllEntries|QDir::NoDotAndDotDot).isEmpty())return 2;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,folder.absolutePath());
    QJsonObject status{{"application",app.applicationVersion()},{"Qt",qVersion()},
        {"GDAL",gdalVersion()},{"GEOS",QString::fromLatin1(GEOSversion())},{"platform",app.platformName()}};
    try {
        auto* drivers=GetGDALDriverManager();
        status["driverCount"]=drivers->GetDriverCount();
        QJsonArray available;
        for(auto name:{"GTiff","GPKG","XLSX","ODS","ESRI Shapefile","GeoJSON","CSV","KML","FlatGeobuf","PNG","JPEG","ENVI","HFA",
                       "COG","AAIGrid","JP2OpenJPEG","netCDF","HDF4","HDF5"}) {
            if(!drivers->GetDriverByName(name))problem(QString("未找到 GDAL 驱动 %1").arg(name));
            available.append(name);
        }
        status["drivers"]=available;
        if(!OGRGeometryFactory::haveGEOS())problem("GEOS 不可用。");
        if(!QFile::exists(":/style.qss")||app.windowIcon().isNull())problem("界面资源缺失。");
        auto example=sampleProject(folder.filePath("练习数据"));
        QString projectPath=folder.filePath("示例.mygis");saveProject(example,projectPath);
        auto p=readProject(projectPath);
        status["layers"]=p.layers.size();
        if(p.layers.size()<10||p.active.isNull())problem("示例工程不完整。");
        auto pt=Transform(p.crs,"4326")(p.view.center());
        if(!std::isfinite(pt.x())||!std::isfinite(pt.y()))problem("坐标转换失败。");
        const auto& stops=requireLayer(p,p.active);
        auto vectorPath=folder.filePath("公交站.gpkg");
        exportVector(stops.data,vectorPath);
        if(readVector(vectorPath).features.size()!=stops.data.features.size())problem("矢量回读与原数据不符。");
        Operation buffer;buffer.id="buffer";buffer.first=p.active;buffer.parameter=500;
        auto outcome=execute(p,buffer);
        if(outcome.layer.data.features.isEmpty())problem("缓冲分析结果为空。");
        status["bufferCount"]=outcome.layer.data.features.size();
        auto get=[&](const QString& name)->const Layer&{
            for(const auto& l:p.layers)if(l.name==name)return l;
            problem("练习图层缺失。");
        };
        const auto& parcels=get("城市地块");
        Operation far;far.id="farther";far.first=parcels.id;far.second=p.active;far.parameter=500;
        auto count=execute(p,far).layer.data.features.size();
        status["parcelsBeyond500m"]=count;
        if(count!=553)problem("服务距离自检不符。");
        auto transfers=filterByAttributes(stops.data,{{2,Comparison::Greater,"1700"},{3,Comparison::Equal,"是"}},true);
        if(transfers.size()!=2)problem("按属性选择自检不符。");
        status["transferMatches"]=transfers.size();
        const auto locations=analyzeVector("surface",parcels.data);
        RouteOptions settings;settings.snapRadius=150;
        const auto service=serviceNetwork(get("城市道路").data,stops.data,500,true,settings,&locations);
        if(service.attached!=34||service.within!=149)problem("多源路网分析自检不符。");
        status["networkWithin500m"]=service.within;
        auto stationKml=folder.filePath("公交站.kml");
        exportVector(stops.data,stationKml);
        if(readVector(stationKml).features.size()!=stops.data.features.size())problem("KML 回读有误。");
        QVector<QPointF> points;
        for(const auto& f:stops.data.features) {
            auto station=f.geom->toPoint();points.append({station->getX(),station->getY()});
        }
        auto path=shortestPath(get("城市道路").data,points,p.crs);
        status["routeMeters"]=path.meters;
        if(std::abs(path.meters-30033.29)>.1)problem("道路网络自检不符。");
        for(const auto& l:std::as_const(p.layers))if(l.raster&&l.image.bands==4) {
            Operation ndvi;ndvi.id="ndvi";ndvi.first=l.id;ndvi.second=l.id;
            ndvi.raster.band=4;ndvi.raster.otherBand=1;ndvi.raster.output=folder.filePath("植被指数.tif");
            auto result=execute(p,ndvi);
            auto stats=rasterStats(result.layer.image,1);
            if(!stats.count || stats.minimum<-1.00001 || stats.maximum>1.00001)problem("栅格分析异常。");
            status["ndviCount"]=qint64(stats.count);status["ndviMean"]=stats.mean;
            RasterJob convert;convert.op="convert";convert.format="ENVI";convert.output=folder.filePath("影像.dat");
            runRaster(l.image,convert);
            if(!sameGrid(l.image,readRaster(folder.filePath("影像.hdr"))))problem("ENVI 转换后网格不符。");
        }
        if(!status.contains("ndviCount"))problem("缺少练习影像。");
        Layout opt;opt.title="青屿湾公交站点";opt.dpi=150;
        writeLayout(p,opt,folder.filePath("地图.pdf"));
        QTimer escape;
        QObject::connect(&escape,&QTimer::timeout,&app,[] {
            if(auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                if(dialog->inherits("QMessageBox"))dialog->reject();
            }
        });
        escape.start(300);
        MainWindow window;window.setAttribute(Qt::WA_DontShowOnScreen);
        window.resize(1440,900);window.show();
        window.start({projectPath},false);
        QElapsedTimer elapsed;elapsed.start();
        do {
            app.processEvents(QEventLoop::AllEvents,40);
            QThread::msleep(8);
            if(elapsed.elapsed()>45000)problem("地图绘制超时。");
        }while(!window.map()->idle()||elapsed.elapsed()<220);
        const auto& frame=window.map()->currentFrame();
        if(frame.image.isNull() || !frame.errors.isEmpty())problem("地图绘制失败。"+frame.errors.join("\n"));
        if(!window.grab().save(folder.filePath("主窗口.png")))problem("无法保存窗口快照。");
        window.close();
        QJsonArray opened;
        const auto extra=app.arguments().mid(3);
        for(int i=0;i<extra.size();++i) {
            const auto pathArg=QFileInfo(extra.at(i));
            if(!pathArg.isFile()||pathArg.suffix().compare("mygis",Qt::CaseInsensitive)!=0)
                problem("自检附加参数需要指向有效的 .mygis 工程。");
            const auto scene=readProject(pathArg.absoluteFilePath());
            if(!scene.sourceWarnings.isEmpty())problem(scene.sourceWarnings.join("\n"));
            if(scene.layers.isEmpty())problem("待检工程为空。");
            MainWindow check;check.setAttribute(Qt::WA_DontShowOnScreen);check.resize(1440,900);check.show();
            check.start({pathArg.absoluteFilePath()},false);
            elapsed.restart();
            do {
                app.processEvents(QEventLoop::AllEvents,40);
                QThread::msleep(8);
                if(elapsed.elapsed()>45000)problem("附加工程绘制超时。");
            }while(!check.map()->idle()||elapsed.elapsed()<260);
            const auto& shown=check.map()->currentFrame();
            if(check.state().layers.size()!=scene.layers.size()||shown.image.isNull()||!shown.errors.isEmpty())
                problem("重开附加工程失败。"+shown.errors.join("\n"));
            const auto snap=QString("工程_%1.png").arg(i+1);
            if(!check.grab().save(folder.filePath(snap)))problem("保存工程截图失败。");
            opened<<QJsonObject{{"name",pathArg.fileName()},{"layers",scene.layers.size()},
                               {"snapshot",snap},{"milliseconds",elapsed.elapsed()}};
            check.close();
        }
        status["additionalProjects"]=opened;
        status["ok"]=true;
    }catch(const std::exception& e) {
        status["ok"]=false;status["message"]=QString::fromUtf8(e.what());
    }
    QFile result(folder.filePath("diagnostics.json"));auto content=QJsonDocument(status).toJson();
    if(!result.open(QIODevice::WriteOnly|QIODevice::NewOnly)||result.write(content)!=content.size()||!result.flush())return 2;
    return status["ok"].toBool()?0:1;
}
}
