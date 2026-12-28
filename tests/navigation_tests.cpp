#include "check.h"
#include "core/navigation.h"
#include "core/project.h"

using namespace fixture;
using namespace mygis;
void run(){
    ViewTrail trail;
    QRectF a(1,1,10,20),b(2,2,10,20),c(30,45,60,90);
    CHECK(!trail.move(-1));trail.reset(a);trail.visit(b);trail.visit(c,true);
    CHECK(trail.move(-1)==a);CHECK(!trail.move(-1));CHECK(trail.move(1)==c);
    CHECK(trail.move(-1)==a);trail.visit(b,true);
    CHECK(!trail.move(1));CHECK(trail.move(-1)==a);
    trail.reset();CHECK(!trail.move(1));
    Layer x;x.data=points();x.embedded=true;x.name="地铁站";
    Project p;p.layers={x};p.crs="4326";p.active=x.id;
    auto copy=x;copy.name="公交";copy.visible=false;copy.id=QUuid::createUuid();
    p.layers<<copy;
    p.bookmarks={{"南湖","4326",{114.,30.,.08,.05}},{"桥头","3857",{12200000,3555000,60,50}}};
    auto matches=findPlaces(p,"南",SearchScope::All);
    CHECK(matches.results.size()==3&&matches.results.first().bookmark==0);
    CHECK(findPlaces(p,"南",SearchScope::Visible).results.size()==2);
    CHECK(findPlaces(p,"南",SearchScope::All,2).more);
    CHECK(findPlaces(p,"公交 南",SearchScope::All).results.size()==1);
    CHECK(findPlaces(p,"公交 南",SearchScope::Active).results.isEmpty());
    CHECK(findPlaces(p,"",SearchScope::All).results.size()==2);
    auto r=findPlaces(p,"北站",SearchScope::Visible);
    CHECK(r.results.size()==1&&r.results.first().row==0&&r.results.first().layer==x.id);
    QTemporaryDir tmp;CHECK(tmp.isValid());
    auto path=tmp.filePath("查找.mygis");
    saveProject(p,path);auto loaded=readProject(path);
    CHECK(loaded.bookmarks.size()==2&&loaded.bookmarks[1].view==p.bookmarks[1].view);
    CHECK(sameCrs(loaded.bookmarks[1].crs,"3857"));
}
GIS_TESTS(run)
