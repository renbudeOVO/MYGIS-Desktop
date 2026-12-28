#include "core/context.h"
#include "ui/window.h"
#include "ui/widgets.h"
#include "ui/jobs.h"
#include <QApplication>
#include <QTranslator>
#include <QLibraryInfo>
#include <QDir>
#include <QFileInfo>
#include <QScreen>
#include <QSettings>
#include <QLocale>

namespace mygis { int selfTest(QApplication& app,const QString& report); }

int main(int argc,char** argv) {
    QApplication app(argc,argv);
    QCoreApplication::setOrganizationName("MYGIS");
    QCoreApplication::setApplicationName("MYGIS Desktop");
    QCoreApplication::setApplicationVersion(MYGIS_VERSION);
    QApplication::setApplicationDisplayName("MYGIS 2.0");
    QLocale::setDefault(QLocale(QLocale::Chinese,QLocale::China));
    QTranslator chinese;
    QStringList folders{QCoreApplication::applicationDirPath()+"/translations",
        QLibraryInfo::path(QLibraryInfo::TranslationsPath)};
    const QString sdk=qEnvironmentVariable("MYGIS_SDK");
    if(!sdk.isEmpty())folders<<sdk+"/Library/share/qt6/translations";
    for(const auto& folder:folders)if(chinese.load("qtbase_zh_CN",folder)) {
        app.installTranslator(&chinese);break;
    }
    mygis::initializeGis();
    mygis::theme();
    auto args=app.arguments().mid(1);
    if(args.value(0)=="--self-test")return mygis::selfTest(app,args.value(1));
    const bool blank=args.removeAll("--empty")>0;
    QStringList files;
    for(const auto& file:args)if(!file.isEmpty()&&!file.startsWith("--"))
        files<<QFileInfo(file).absoluteFilePath();
    mygis::MainWindow window;
    if(window.screen()->availableGeometry().width()<=1440 || window.screen()->availableGeometry().height()<=820)
        window.showMaximized();
    else window.show();
    if(!blank||!files.isEmpty())mygis::guard(&window,[&]{window.start(files,true);});
    return app.exec();
}
