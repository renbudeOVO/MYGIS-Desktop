#include "core/context.h"
#include "core/validation.h"
#include <gdal_priv.h>
#include <ogr_spatialref.h>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace mygis {
namespace { thread_local Task* current = nullptr; }
TaskScope::TaskScope(Task* t) : previous(current) { current = t; }
TaskScope::~TaskScope() { current = previous; }
bool stopped() { return current && current->stop.load(); }
void progress(double value, const QString& detail) {
    if (stopped()) throw Cancelled();
    if (current && current->notify && (value >= 0 || !detail.isEmpty()))
        current->notify(value, detail);
}
int reportGdal(double ratio, const char*, void*) {
    if (stopped()) return 0;
    if (current && current->notify) current->notify(ratio, {});
    return 1;
}
[[noreturn]] void problem(const QString& message, bool gdal) {
    if (stopped()) throw Cancelled();
    QString details = gdal ? QString::fromUtf8(CPLGetLastErrorMsg()) : QString();
    throw std::runtime_error((details.isEmpty() ? message : message + "\n" + details).toUtf8().constData());
}
QString gdalVersion() { return QString::fromLatin1(GDALVersionInfo("RELEASE_NAME")); }
void initializeGis(const QString& runtimeDir) {
    const QDir app(runtimeDir.isEmpty() ? QCoreApplication::applicationDirPath() : runtimeDir);
    // Use the packaged database, even if a different GIS has defined PROJ_LIB.
    for (const auto& d : {app.absoluteFilePath("share"), app.absolutePath(), app.absoluteFilePath("../share")}) {
        const auto proj = QDir::cleanPath(d + "/proj");
        if (!QFileInfo::exists(proj + "/proj.db")) continue;
        const QByteArray path = proj.toUtf8();
        const char* list[] = {path.constData(), nullptr};
        OSRSetPROJSearchPaths(list);
        const auto gdal = QDir::cleanPath(d + "/gdal");
        if (QFileInfo(gdal).isDir()) CPLSetConfigOption("GDAL_DATA",gdal.toUtf8());
        break;
    }
    if (QFileInfo(app.filePath("gdalplugins")).isDir())
        CPLSetConfigOption("GDAL_DRIVER_PATH",app.absoluteFilePath("gdalplugins").toUtf8());
    else if (!qEnvironmentVariableIsSet("MYGIS_SDK"))
        CPLSetConfigOption("GDAL_DRIVER_PATH","disable");
    CPLSetConfigOption("GDAL_FILENAME_IS_UTF8","YES");
    CPLSetConfigOption("OGR_CT_FORCE_TRADITIONAL_GIS_ORDER","YES");
    CPLSetConfigOption("PROJ_NETWORK","OFF");
    CPLSetConfigOption("GDAL_VRT_ENABLE_PYTHON","NO");
    CPLSetConfigOption("GDAL_VRT_ENABLE_RAWRASTERBAND","NO");
    CPLSetConfigOption("OGR_SQLITE_LOAD_EXTENSIONS","");
    CPLSetConfigOption("GDAL_PAM_ENABLED","YES");
    CPLSetConfigOption("GDAL_DISABLE_READDIR_ON_OPEN","TRUE");
    GDALSetCacheMax64(256LL*1024*1024);
    GDALAllRegister();
    constrainReaders();
}
}
