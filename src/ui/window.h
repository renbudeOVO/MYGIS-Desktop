#pragma once
#include "core/model.h"
#include "core/navigation.h"
#include <QElapsedTimer>
#include "analysis/route.h"
#include "ui/canvas.h"
#include <QMainWindow>
#include <QLockFile>
#include <QAction>
#include <QPointer>
#include <QTimer>
#include <QUndoStack>
#include <QToolButton>
#include <functional>

class QSplitter;
class QLabel;
class QPushButton;
class QMenu;
class QVBoxLayout;
class QHBoxLayout;
class QShortcut;
class QTabBar;

namespace mygis {
class LayersPane;
class Toolbox;
class AttributePane;
class HistoryCommand;
class MainWindow final: public QMainWindow {
    Q_OBJECT
    friend class HistoryCommand;
    Project project;
    QString filename;
    QByteArray savedRevision;
    bool demo=false;
    bool viewChanged=false;
    ViewTrail viewTrail;
    QElapsedTimer trailClock;
    bool walking=false;
    void findOnMap();
    void bookmark(int replace=-1);
    void travel(int delta);
    void resetTrail();
    QString recoveryFile;
    QString recoveredFrom;
    std::unique_ptr<QLockFile> sessionLock;
    bool writingDraft=false;
    QTimer autosave;
    QUndoStack undo;
    QUuid routeLayer;
    RouteOptions routing;
    bool routeSelection=false;
    bool routeMotor=false;
    void planRoute(bool service=false);
    void calculateService(QUuid facilities,QUuid locations,bool limitSites,bool limitTargets,bool inbound,double budget);
    void finishRoute(const QPolygonF& stops);
    QUuid clipSource;
    QString clipDestination;
    LayersPane* layers=nullptr;
    Toolbox* tools=nullptr;
    QSplitter* horizontal=nullptr;
    QSplitter* vertical=nullptr;
    QToolButton* toolboxToggle=nullptr;
    QToolButton* layersToggle=nullptr;
    QTabBar* mapTabs=nullptr;
    AttributePane* table=nullptr;
    Canvas* canvas=nullptr;
    QWidget* welcome=nullptr;
    QWidget* inspector=nullptr;
    QLabel* title=nullptr;
    QLabel* coords=nullptr;
    QLabel* status=nullptr;
    QLabel* scale=nullptr;
    QLabel* notification=nullptr;
    QToolButton* reference=nullptr;
    QToolButton* saveAction=nullptr;
    QTimer toastTimer;
    QHash<Mode,QToolButton*> modes;
    QVector<QToolButton*> toolbar;
    QMenu* recent=nullptr;
    QString lastError;

    void setupHeader(QVBoxLayout* layout);
    void setupToolbar(QVBoxLayout* layout);
    void setupBody(QVBoxLayout* layout);
    QWidget* mapPanel();
    void syncTabs();
    void changeMap(int index);
    bool mapCommand(const QString& action);
    void groupAction(QString action,QUuid group,QVector<QUuid> ids,int mapIndex);
    void setupFooter(QVBoxLayout* layout);
    void signalsAndKeys();
    void menuActions(QMenu* menu,const QVector<QStringList>& actions);
    void updateRecent();
    void notify(const QString& message,int ms=4000);
    void hint(const QString& message);
    void updateTitle();
    void refresh(bool reset=false);
    void setMode(Mode mode);
    void showTools(bool visible);
    void updateFloating();
    void showValues(const QString& name,const QVector<QPair<QString,QString>>& rows);
    void inspectPixel(QUuid id,QPointF location);
    void select(QUuid layer,QVector<int> rows,bool toggle=false,bool inspect=false);
    void setActive(QUuid id);
    Layer* active();
    int activeRow() const;
    void commit(Project next,const QString& label,int merge=-1,bool changeView=false);
    void restore(const Project& next,const Project& from,bool changeView);
    void changeLayer(const QString& label,const std::function<void(Layer&)>& mutate,int merge=-1);

    bool approveReplace();
    bool save(bool as=false);
    void pack();
    bool load(const QString& path,bool recovery=false);
    void recoverIfNeeded();
    void autosaveDraft();
    void clearDraft();
    void recordRecent(const QString& path);
    void chooseData();
    void chooseProject();
    void addData(const QStringList& files);
    void newProject(bool sample=false);
    void exportData();
    void exportMap();
    void mapCrs();
    void coordinates();
    void georeference();
    void assignCrs();
    void encoding();
    void info();
    void style();
    void showHistory();
    void help();
    void openTool(const QString& id);
    void tableToggle(bool force=false);
    void process(const QString& id,const QRectF& clip={});
    void command(const QString& action);
    void beginDraw(Mode mode);
    void newFeature(Geometry g);
    void editVertex(QPointF point,double radius,bool insert);
    void moveVertex(QPointF from,QPointF to,double radius);
    void deleteSelection();
    void selectByCondition(bool spatial);
    void editField(QUuid layer,int row,int col,QVariant value);
    void addField();
    void attributeTool(const QString& id);
    void zoomSelection();

protected:
    void resizeEvent(QResizeEvent*) override;
    void closeEvent(QCloseEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    bool eventFilter(QObject*,QEvent*) override;
public:
    explicit MainWindow();
    void start(const QStringList& files={},bool checkDraft=true);
    const Project& state() const {return project;}
    Canvas* map() const {return canvas;}
};
}
