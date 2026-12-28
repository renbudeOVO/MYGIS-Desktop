#pragma once
#include "map/renderer.h"

namespace mygis {
struct Layout {
    QString title;
    QString byline;
    QString annotation;
    bool portrait=false;
    bool legend=true;
    bool scale=true;
    bool north=true;
    bool labels=true;
    bool selected=false;
    bool plain=false;
    bool coordinates=false;
    int theme=0;
    int dpi=240;
};
QImage layoutPreview(const Project& scene,const Layout& layout,int longest=940);
QStringList writeLayout(const Project& scene,const Layout& layout,const QString& target);
}
