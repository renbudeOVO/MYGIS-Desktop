#pragma once
#include "map/relief.h"
#include "map/renderer.h"
#include "map/legend.h"
#include <QMap>
namespace mygis {
// Geometry is in layout units with a long edge of 1200. Conversion to
// millimetres, preview and output pixels is shared by editor and renderer.
struct TextFormat {
    QString family="Microsoft YaHei UI";
    double size=14;
    QColor color;
    int alignment=0;
    bool bold=false,background=false;
};
struct LayoutNote {
    QString key,text;
};
struct Layout {
    QString title,byline,annotation,subtitle,legendTitle="图例";
    bool portrait=false,legend=true,scale=true,north=true;
    bool labels=true,selected=false,plain=false,coordinates=false;
    int theme=0,dpi=300,targetScale=0;
    QString paper="a4",format="pdf",preset="atlas";
    bool inset=false,whole=false,grayscale=false,neatline=true,counts=false,ratio=false;
    bool matchExtent=false,locator=true,fillFrame=false,insetTerrain=false;
    bool wideRamp=true;
    int columns=0,grid=1,northStyle=0,scaleStyle=0;
    int entryCount=-1; // derived from the current map, never saved
    double legendSize=13,legendOpacity=.96,legendGap=1.52;
    double insetZoom=3.;
    QPointF insetCenter{.5,.5};
    QUuid insetMap;
    QString insetTitle;
    QColor accent,paperColor,ink,legendColor;
    QMap<QString,QRectF> positions;
    QMap<QString,TextFormat> fonts;
    LabelEdits labelEdits;
    QStringList hidden;
    QVector<LayoutNote> notes;
    QStringList legendOrder,legendHidden;
    QMap<QString,QString> aliases;
    QRectF fixedView;
    QString fixedCrs;
    Geometry highlight; // transient map-CRS outline, only on area series pages
};
struct LayoutPart {
    QString key,name;
    QRectF bounds;
    bool enabled=true;
};
struct LegendRow {
    QString key;
    QUuid layer;
    LegendEntry entry;
};
enum class CheckLevel { Drawing, Review, Optional };
struct LayoutCheck {
    QString target,message;
    CheckLevel level=CheckLevel::Review;
};
struct LayoutResult {
    QImage image;
    QStringList warnings;
    QVector<LayoutCheck> checks;
    QVector<LegendRow> rows;
    QRectF mapView;
    QVector<LabelSpot> spots;
    double denominator=0;
};
// A cache is scoped to a single editor session with an immutable project.
struct LayoutCache {
    QVector<LegendRow> rows;
    bool haveLegend=false;
    QByteArray primaryKey,secondaryKey;
    Frame primary,secondary;
    QByteArray terrainKey;
    TerrainPlate plate;
};
QSizeF sheetMM(const Layout& opt);
QSizeF sheetSize(const Layout& opt);
QSize outputPixels(const Layout& opt);
QVector<LayoutPart> layoutParts(const Layout& opt);
QRectF containPart(const QString& key,QRectF proposed,const Layout& opt);
bool partVisible(const Layout& opt,const QString& id);
void showPart(Layout& opt,const QString& id,bool on);
QString itemText(const Layout& opt,const QString& key);
void changeItemText(Layout& opt,const QString& key,const QString& value);
TextFormat textFormat(const Layout& opt,const QString& key);
void setPreset(Layout& opt,const QString& id);
QJsonObject layoutJson(const Layout& opt);
Layout readLayout(const QJsonObject& saved,const QString& defaultTitle={});
QVector<LegendRow> layoutRows(const Project& scene);
QVector<LegendRow> arrangeLegend(const QVector<LegendRow>& rows,const Layout& opt,bool includeHidden=false);
LayoutResult layoutSample(const Project& scene,const Layout& opt,int longest=1220,LayoutCache* cache=nullptr);
QImage layoutPreview(const Project& scene,const Layout& layout,int longest=940);
QStringList writeLayout(const Project& scene,const Layout& layout,const QString& target);
inline constexpr int MaxBookPages=120;
struct BookPage {
    int mapIndex=0;
    Layout layout;
    QString caption;
};
QStringList writeMapBook(const Project& project,const QVector<BookPage>& pages,const QString& target);
}
