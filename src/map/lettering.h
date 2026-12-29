#pragma once
#include "core/model.h"
#include "map/label_edit.h"
#include <QFontMetricsF>
#include <QTransform>
class QPainter;
namespace mygis {
struct Label {
    QString text;
    QPointF anchor;
    QRectF glyphs;
    const Symbol* symbol=nullptr;
    double opacity=1,rotation=0;
    bool point=false;
    QFont font;
    QString key,revision,original;
    LabelEdit edit;
};
QFont labelFont(const Lettering& type,double scale);
bool letteringVisible(const Lettering& type,double denominator);
QString labelText(const Symbol& style,const Feature& feature);
void queueLabel(QVector<Label>& queue,const Feature& feature,const Symbol& style,const QTransform& tx,
                const QFont& font,const QFontMetricsF& metrics,double opacity,const LabelEdit& edit);
int drawLabels(QPainter& painter,QVector<Label>& labels,double scale,QSize size,const QVector<QRectF>& reserved,LabelReport& report,bool collect);
}
