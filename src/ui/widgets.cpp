#include "ui/widgets.h"
#include <QApplication>
#include <QAbstractSpinBox>
#include <QAbstractScrollArea>
#include <QWheelEvent>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHash>
#include <QMessageBox>
#include <QPainter>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QSvgRenderer>

namespace mygis {
namespace {
// A wheel gesture in a long form must scroll the form without changing a
// projection, a layer or a numeric input as the pointer travels over it.
class FormWheelFilter final : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject* target,QEvent* e) override {
        if(e->type()!=QEvent::Wheel)return false;
        if(!qobject_cast<QComboBox*>(target)&&!qobject_cast<QAbstractSpinBox*>(target))return false;
        auto* box=qobject_cast<QWidget*>(target);
        for(auto* p=box->parentWidget();p;p=p->parentWidget()) {
            if(auto* panel=qobject_cast<QAbstractScrollArea*>(p)){
                QApplication::sendEvent(panel->viewport(),e);
                return true;
            }
            if(p->isWindow())break;
        }
        if(box->hasFocus())return false;
        e->ignore();
        return true;
    }
};
const QHash<QString,QString> strokes{
    {"star","M12 2.6 15 9 22 9.7 17 14.5 18.2 21.2 12 17.9 5.8 21.2 7 14.5 2 9.7 9 9Z"},
    {"cube","M12 2 2.7 7.4V17L12 22 21.3 17V7.4ZM2.7 7.4 12 12.7 21.3 7.4M12 12.7V22M7 4.9 16.6 10.2"},
    {"maps","M2 5 9 2 15 5 22 2V19L15 22 9 19 2 22ZM9 2V19M15 5V22"},
    {"panel","M3 4H21V20H3ZM9 4V20M5.7 8H6.4M5.7 11H6.4"},
    {"palette","M20 13C24 8 18 2 12 2A10 10 0 0 0 12 22C16 22 11 17 15 15Q18 15 20 13ZM7 11H7.2M10 7H10.2M15 7H15.2M18 11H18.2M8 16H8.2"},
    {"group","M2 6V4H10L12 6H22V20H2ZM2 9H22M12 12V17M9.5 14.5H14.5"},
    {"chevron","M6 9 12 15 18 9"},
    {"earth","M2 6 12 2 22 6 12 10ZM2 11 12 15 22 11M2 16 12 21 22 16"},
    {"tune","M3 6H8M13 6H21M3 12H14M19 12H21M3 18H6M11 18H21M8 4H13V8H8ZM14 10H19V14H14ZM6 16H11V20H6Z"},
    {"pin","M12 21C6 16 4 12 4 9A8 8 0 0 1 20 9C20 12 18 16 12 21ZM9.3 9A2.7 2.7 0 1 0 14.7 9A2.7 2.7 0 1 0 9.3 9"},
    {"spark","M10 3Q10 11 2 12Q10 13 10 21Q11.5 13 18 12Q11 11 10 3ZM18 2V8M15 5H21M18 17V22M15.5 19.5H20.5"},
    {"focus","M3 9V3H9M15 3H21V9M21 15V21H15M9 21H3V15M8 12H16M12 8V16"},
    {"compass","M3 12A9 9 0 1 1 21 12A9 9 0 1 1 3 12ZM16.5 7.5 13.5 13.5 7.5 16.5 10.5 10.5Z"},
    {"plus","M12 5v14M5 12h14"},
    {"new","M5 3h10l4 4v14H5zM14 3v6h5M9 14h6M12 11v6"},
    {"folder","M3 19V5h7l2 3h8l1 3M3 19l3-8h16l-3 8H3Z"},
    {"save","M4 3h13l4 4v14H3V3h1M8 3v6h8V3M7 21v-8h10v8"},
    {"export","M12 15V3m-5 5 5-5 5 5M4 14v6h16v-6"},
    {"image","M3 4h18v16H3zM3 16l5-5 4 4 3-3 6 6M14 8h.5"},
    {"help","M21 12a9 9 0 1 1-18 0 9 9 0 0 1 18 0M9 9a3 3 0 1 1 5 2l-2 2v1M12 17h.1"},
    {"book","M12 6Q8 3 3 5V19q5-2 9 1 4-3 9-1V5q-5-2-9 1V20"},
    {"search","M17 10a7 7 0 1 1-14 0 7 7 0 1 1 14 0M15 15l6 6"},
    {"pan","M8 11V5a1.5 1.5 0 0 1 3 0v5-7a1.5 1.5 0 0 1 3 0v7-5a1.5 1.5 0 0 1 3 0v6-3a1.5 1.5 0 0 1 3 0v6c0 5-3 7-7 7s-5-2-8-6L3 12q0-3 3-1l2 2v-2"},
    {"pointer","M5 3l15 9-7 1-4 7zM13 13l6 7"},
    {"select","M4 8V4h4M12 4h2M18 4h2v4M20 12v2M8 20H4v-4M4 12v-1M12 11l9 5-4 1-2 4z"},
    {"route","M5 8a3 3 0 1 0 0-6 3 3 0 1 0 0 6zm14 14a3 3 0 1 0 0-6 3 3 0 1 0 0 6zM8 5h9a3.5 3.5 0 0 1 0 7H7a3.5 3.5 0 0 0 0 7h9"},
    {"ruler","M3 16 16 3l5 5L8 21zM7 12l3 3M10 9l2 2M13 6l3 3"},
    {"area","M4 6l11-3 6 12-9 6-9-5zM8 8l2 2M15 7l-1 3M8 15l3 1"},
    {"layers","m12 3 10 5-10 5L2 8zM2 12l10 5 10-5M2 16l10 5 10-5"},
    {"grid","M3 3h18v18H3zM3 9h18M3 15h18M9 3v18M15 3v18"},
    {"table","M2 4h20v16H2zM2 9h20M2 14h20M10 9v11"},
    {"tools","M3 7h18v13H3zM9 7V4h6v3M3 12h18M10 11v3h4v-3"},
    {"clock","M21 12a9 9 0 1 1-18 0 9 9 0 0 1 18 0M12 7v6l4 2"},
    {"style","M4 5h4M12 5h8M4 12h9M17 12h3M4 19h3M11 19h9M8 3h4v4H8zM13 10h4v4h-4zM7 17h4v4H7z"},
    {"edit","M4 16 16 4l4 4L8 20H4zM13 7l4 4M13 20h8"},
    {"letter","M4 8V5h16v3M12 5v14M8 19h8"},
    {"back","M20 12H4M10 6l-6 6 6 6"},
    {"forward","M4 12h16M14 6l6 6-6 6"},
    {"undo","M4 10l5-5M4 10l5 5M5 10h9q6 0 6 7v2"},
    {"redo","M20 10l-5-5M20 10l-5 5M19 10h-9q-6 0-6 7v2"},
    {"remove","M6 6l12 12M6 18 18 6"},
    {"trash","M3 6h18M9 6V3h6v3M6 7l1 14h10l1-14M10 10v7M14 10v7"},
    {"zoom","M3 9V4h5M16 4h5v5M3 15v5h5M16 20h5v-5M15 12a3 3 0 1 1-6 0 3 3 0 0 1 6 0"},
    {"minus","M5 12h14"},
    {"up","M6 15l6-6 6 6"},
    {"down","M6 9l6 6 6-6"},
    {"right","M9 6l6 6-6 6"},
    {"left","M15 6l-6 6 6 6"},
    {"play","M7 4 20 12 7 20z"},
    {"point","M19 10c0 4-4 8-7 11-3-3-7-7-7-11a7 7 0 0 1 14 0M14 10a2 2 0 1 1-4 0 2 2 0 0 1 4 0"},
    {"line","M3 17h4v4H3zM17 3h4v4h-4zM7 17l3-7 7-3"},
    {"polygon","M4 5l11-2 6 10-8 8-10-5zM8 10l5 5M12 8l4 4"},
    {"buffer","M21 12a9 9 0 1 1-18 0 9 9 0 0 1 18 0M17 12a5 5 0 1 1-10 0 5 5 0 0 1 10 0M12 12h.01"},
    {"overlap","M3 4h12v12H3zM9 9h12v12H9zM10 13l3-3M12 16l3-3"},
    {"crop","M6 3v15h15M3 6h15v15M10 14l4-4"},
    {"swap","M3 8h17l-4-4M21 16H4l4 4"},
    {"globe","M21 12a9 9 0 1 1-18 0 9 9 0 0 1 18 0M3 12h18M12 3q-8 9 0 18M12 3q8 9 0 18"},
    {"mountain","M2 20l8-16 5 10 3-6 5 12zM7 10l3 2 3-2"},
    {"stats","M3 20h18M5 16v-4h3v4M11 16V4h3v12M17 16V8h3v8"},
    {"formula","M4 20q4 2 6-3l3-11q1-4 5-2M7 10h9M15 15l6 6M21 15l-6 6"},
    {"leaf","M4 20l12-12M6 18Q0 7 20 3q-1 20-14 15M12 12v-4M10 14h5"},
    {"print","M6 8V3h12v5M6 17H3V8h18v9h-3M6 13h12v8H6zM17 10h1"},
    {"target","M19 12a7 7 0 1 1-14 0 7 7 0 0 1 14 0M12 2v5M12 17v5M2 12h5M17 12h5M12 12h.1"},
    {"check","M4 12l5 5L20 6"},
    {"more","M5 12h1M11.5 12h1M18 12h1"},
    {"info","M21 12a9 9 0 1 1-18 0 9 9 0 0 1 18 0M12 11v5M12 7.8h.1"},
    {"layout","M3 4h18v16H3zM9 4v16M15 4v16"},
    {"refresh","M4 10a8 8 0 0 1 14-4l2 3M20 4v5h-5M20 14a8 8 0 0 1-14 4l-2-3M4 20v-5h5"}
};
}

void theme() {
    qApp->installEventFilter(new FormWheelFilter(qApp));
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QPalette p=QApplication::style()->standardPalette();
    p.setColor(QPalette::Window,"#f5f7f8");
    p.setColor(QPalette::WindowText,"#203940");
    p.setColor(QPalette::Text,"#203940");
    p.setColor(QPalette::Button,"#ffffff");
    p.setColor(QPalette::Base,"#ffffff");
    p.setColor(QPalette::ButtonText,"#203940");
    p.setColor(QPalette::Highlight,"#0c8478");
    p.setColor(QPalette::HighlightedText,Qt::white);
    p.setColor(QPalette::Link,"#06776c");
    p.setColor(QPalette::PlaceholderText,"#85959c");
    p.setColor(QPalette::Disabled,QPalette::Text,"#91a0a6");
    QApplication::setPalette(p);
    QFont font("Microsoft YaHei UI");font.setPixelSize(13);
    QApplication::setFont(font);
    QFile style(":/style.qss");
    if(style.open(QIODevice::ReadOnly)) qApp->setStyleSheet(QString::fromUtf8(style.readAll()));
    qApp->setWindowIcon(QIcon(":/brand.svg"));
}
QIcon icon(const QString& name,const QString& color) {
    if (name.isEmpty()) return {};
    static QHash<QString,QIcon> icons;
    QString key=name+color;
    if(icons.contains(key)) return icons[key];
    const QByteArray svg=QString("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' width='24' height='24'>"
        "<path d='%1' stroke='%2' fill='none' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'/></svg>")
        .arg(strokes.value(name,strokes.value("layers")),color).toUtf8();
    QSvgRenderer renderer(svg);
    QIcon out;
    for(int side:{16,18,20,24,32,36,40,48,64}) {
        QPixmap pixmap(side,side);pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);renderer.render(&p);p.end();
        out.addPixmap(pixmap);
    }
    icons.insert(key,out);return out;
}
QLabel* text(const QString& title,const char* role,bool wrap) {
    auto* label=new QLabel;
    label->setTextFormat(Qt::PlainText);
    label->setText(title);label->setObjectName(role);label->setWordWrap(wrap);
    return label;
}
QLabel* glyph(const QString& name,const QString& color,int size) {
    auto* l=new QLabel;
    l->setPixmap(icon(name,color).pixmap(QSize(size,size),qApp->devicePixelRatio()));
    l->setFixedSize(size,size);return l;
}
QPushButton* button(const QString& title,const QString& name,const char* role) {
    auto* b=new QPushButton(title);b->setObjectName(role);b->setCursor(Qt::PointingHandCursor);
    b->setAutoDefault(false);
    if (!name.isEmpty()) b->setIcon(icon(name,QByteArray(role)=="primary"?"#ffffff":"#28605f"));
    b->setIconSize({17,17});
    return b;
}
QToolButton* tool(const QString& name,const QString& title,const QString& tip,const char* role) {
    auto* b=new QToolButton;
    b->setObjectName(role);b->setText(title);b->setToolTip(tip.isEmpty()?title:tip);b->setAccessibleName(b->toolTip());
    b->setIcon(icon(name,QByteArray(role)=="nav"?"#ddf1f0":"#304b55"));
    b->setIconSize({18,18});b->setCursor(Qt::PointingHandCursor);
    b->setToolButtonStyle(title.isEmpty()?Qt::ToolButtonIconOnly:Qt::ToolButtonTextBesideIcon);
    return b;
}
QFrame* divider(bool vertical) {
    auto* line=new QFrame;line->setObjectName("divider");
    if(vertical) line->setFixedSize(1,20);else line->setFixedHeight(1);
    return line;
}
QHBoxLayout* row(QWidget* host,int margin,int gap) {
    auto* l=host?new QHBoxLayout(host):new QHBoxLayout;
    l->setContentsMargins(margin,margin,margin,margin);l->setSpacing(gap);return l;
}
QVBoxLayout* column(QWidget* host,int margin,int gap) {
    auto* l=host?new QVBoxLayout(host):new QVBoxLayout;
    l->setContentsMargins(margin,margin,margin,margin);l->setSpacing(gap);return l;
}
QWidget* panel(const char* role) {
    auto* w=new QFrame;w->setObjectName(role);return w;
}
void choose(QComboBox* box,const QVariant& data) {
    auto i=box->findData(data);if(i>=0) box->setCurrentIndex(i);
}
void warn(QWidget* parent,const QString& message,const QString& title) {
    QMessageBox box(QMessageBox::Warning,title,{},QMessageBox::NoButton,parent);
    box.setTextFormat(Qt::PlainText);box.setText(message);
    box.addButton("知道了",QMessageBox::AcceptRole);box.exec();
}
bool confirm(QWidget* parent,const QString& title,const QString& message,const QString& yes) {
    QMessageBox box(QMessageBox::Question,title,{},QMessageBox::NoButton,parent);
    box.setTextFormat(Qt::PlainText);box.setText(message);
    auto* accept=box.addButton(yes,QMessageBox::AcceptRole);
    auto* no=box.addButton("取消",QMessageBox::RejectRole);
    box.setDefaultButton(no);box.exec();return box.clickedButton()==accept;
}
QString suggestFile(const QString& stem,const QString& extension,const QString& folder) {
    auto dir=folder.isEmpty()?QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation):folder;
    QString name=stem.trimmed();
    name.replace(QRegularExpression("[<>:\"/\\\\|?*]"),"_");
    if(name.isEmpty()) name="MYGIS";
    name=name.left(96);
    for(int i=1;;++i) {
        auto path=QDir(dir).filePath(name+(i==1?"":"_"+QString::number(i))+"."+extension);
        if(!QFileInfo::exists(path))return path;
    }
}
QString newFile(QWidget* parent,const QString& caption,const QString& suggestion,const QString& filters) {
    QString picked;
    auto filename=QFileDialog::getSaveFileName(parent,caption,suggestion,filters,&picked,QFileDialog::DontConfirmOverwrite);
    if (filename.isEmpty()) return {};
    if(QFileInfo(filename).suffix().isEmpty()) {
        auto suffix=QRegularExpression("\\*\\.([a-zA-Z0-9]+)").match(picked).captured(1);
        if (!suffix.isEmpty()) filename+="."+suffix;
    }
    if (QFileInfo::exists(filename)) {
        warn(parent,"目标已存在。为保护原数据，请使用新的文件名。");
        return {};
    }
    return filename;
}
}
