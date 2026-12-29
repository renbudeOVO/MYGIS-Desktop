#pragma once
#include "map/layout.h"

namespace mygis {
// A template has no bound layers or maps. Text boxes are numbered slots.
struct LayoutTemplate {
    Layout style;
    QString insetKind;
    bool subtitle=false,description=false;
};
QJsonObject makeLayoutTemplate(const Layout& layout);
LayoutTemplate readLayoutTemplate(const QJsonObject& document);
LayoutTemplate loadLayoutTemplate(const QString& path);
void saveLayoutTemplate(const Layout& layout,const QString& path);
Layout applyTemplate(const Layout& current,const LayoutTemplate& layoutTemplate,
                     QUuid map={},bool terrain=false,bool showInset=true);
} // namespace mygis
