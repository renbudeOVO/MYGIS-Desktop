#include "analysis/network_p.h"
#include "analysis/vector.h"
#include "core/context.h"
#include "core/geo.h"
#include "core/spatial_index.h"
#include <geodesic.h>
#include <QLineF>
#include <QHash>
#include <algorithm>
#include <cmath>
#include <queue>
#include <vector>

namespace mygis::network {
namespace {
constexpr double epsilon=1e-10;
double norm(QPointF v) {return std::hypot(v.x(),v.y());}
double cross(QPointF a,QPointF b) {return a.x()*b.y()-a.y()*b.x();}
double position(QPointF q,QPointF a,QPointF v) {
    return QPointF::dotProduct(q-a,v)/QPointF::dotProduct(v,v);
}
struct Cut {
    double t;
    int stop=-1;
};
struct Link {
    QPointF a,b;
    int source,allowed;
    double speed,reverseSpeed;
    QString level;
    bool start=false,end=false;
    std::vector<Cut> splits;
    void split(double t,int stop=-1) {
        if(t>=-epsilon&&t<=1+epsilon)splits.push_back({std::clamp(t,0.,1.),stop});
    }
};
// Optional planar noding. There is no implied connection between the
// interiors of two crossing roads unless the user explicitly requests one.
void intersect(Link& a,Link& b) {
    if(a.level!=b.level)return;
    auto u=a.b-a.a,v=b.b-b.a,d=b.a-a.a;
    double det=cross(u,v);
    if(std::abs(det)>1e-13*norm(u)*norm(v)) {
        double t=cross(d,v)/det,s=cross(d,u)/det;
        if(t < -epsilon || t > 1+epsilon || s < -epsilon || s > 1+epsilon)return;
        a.split(t);b.split(s);
    }else if(std::abs(cross(u,d))<1e-9*norm(u)) {
        a.split(position(b.a,a.a,u));a.split(position(b.b,a.a,u));
        b.split(position(a.a,b.a,v));b.split(position(a.b,b.a,v));
    }
}

} // namespace
Network::Network(const OGRSpatialReference& sr,double radius):crs(sr),toWgs(sr,parseCrs("4326")),tolerance(radius),exact(1e-7/sr.GetLinearUnits()) {
        geod_init(&earth,6378137.,1./298.257223563);
    }
int Network::node(QPointF xy,bool merge,const QString& level,QPointF extension) {
        double fx=std::floor(xy.x()/tolerance),fy=std::floor(xy.y()/tolerance);
        if(std::abs(fx)>9e18||std::abs(fy)>9e18||!std::isfinite(fx)||!std::isfinite(fy))
            problem("道路出现无效坐标，请检查投影和几何。");
        auto x=qint64(fx),y=qint64(fy);
        if(merge) {
            double best=tolerance;
            int nearId=-1;
            for(int i=-1;i<=1;++i)for(int j=-1;j<=1;++j) {
                auto cell=bins.constFind({x+i,y+j});
                if(cell==bins.cend())continue;
                for(int id:*cell) {
                    double gap=norm(nodes[id].xy-xy);
                    if(gap>best)continue;
                    const auto& prior=nodes[id];
                    const bool endpoints=!extension.isNull()&&!prior.extension.isNull();
                    // Shared endpoints can connect a bridge to its approach. Intermediate
                    // vertices at two different heights must not form an interchange.
                    if(prior.level!=level && !(endpoints&&gap<=exact))continue;
                    if(gap>exact) {
                        if(!endpoints)continue;
                        auto gapVector=(prior.xy-xy)/gap;
                        // Repair end gaps only in the direction of the road. A large
                        // tolerance alone cannot create a lateral U-turn across a divider.
                        auto facing=QPointF::dotProduct(extension,gapVector);
                        auto other=QPointF::dotProduct(prior.extension,-gapVector);
                        if(std::max(facing,other)<.7071||std::min(facing,other)<-.2)continue;
                    }
                    nearId=id;best=gap;
                }
            }
            if(nearId>=0)return nearId;
        }
        int id=int(nodes.size());
        auto ll=toWgs(xy);
        if(!std::isfinite(ll.x())||!std::isfinite(ll.y())||std::abs(ll.y())>90.)
            problem("道路超出坐标系的有效范围。");
        nodes.push_back({xy,ll,{},level,extension});
        if(merge)bins[{x,y}].append(id);
        return id;
    }
void Network::connect(int a,int b,int source,int allowed,double speed,double reverseSpeed,bool keep) {
        if(a==b)return;
        const auto p=nodes[a].lonlat,q=nodes[b].lonlat;
        double length=0;
        geod_inverse(&earth,p.y(),p.x(),q.y(),q.x(),&length,nullptr,nullptr);
        double seconds=length*3.6/speed,back=length*3.6/reverseSpeed;
        if(!std::isfinite(length)||!std::isfinite(seconds)||!std::isfinite(back))problem("道路坐标或速度值无效。");
        if(allowed&forward)nodes[a].edges.push_back({b,source,length,seconds});
        if(allowed&backward)nodes[b].edges.push_back({a,source,length,back});
        if(keep)sections.push_back({a,b,source,allowed,length,seconds,back});
    }
namespace {
QHash<QString,int> codesFor(const RouteOptions& o) {
    QHash<QString,int> map;
    auto add=[&](const QStringList& values,int code) {
        for(auto value:values) {
            value=value.trimmed().toCaseFolded();
            if(value.isEmpty())continue;
            if(map.contains(value)&&map[value]!=code)problem("相同的方向码不能对应不同的通行方向。");
            map.insert(value,code);
        }
    };
    add(o.forward,forward);add(o.reverse,backward);add(o.both,both);add(o.closed,0);
    return map;
}
} // namespace

Network prepare(const VectorData& lines,const QVector<QPointF>& stops,const QString& stopCrs,
                const RouteOptions& o,NetworkStats& result,bool service,bool reverse) {
    if(lines.crs.isEmpty()||stopCrs.isEmpty())problem("道路与起终点都需要明确的坐标系。");
    if(lines.features.isEmpty())problem("道路图层为空。");
    for(int field:{o.direction,o.level,o.speed,o.reverseSpeed})if(field < -1 || field>=lines.fields.size())problem("道路字段不存在。");
    if(!std::isfinite(o.snapRadius)||o.snapRadius<0||!std::isfinite(o.joinTolerance)||o.joinTolerance<0)
        problem("吸附半径和连接容差至少为 0 米。");
    if(!(o.fallbackSpeed>0)||!std::isfinite(o.fallbackSpeed))problem("缺省速度必须大于 0。");
    progress(.01,"检查道路图层");
    auto sr=metricCrs(lines);
    const auto units=sr.GetLinearUnits();
    Transform toPlane(parseCrs(lines.crs),sr);
    Transform fromStops(parseCrs(stopCrs),sr);
    const auto codes=codesFor(o);
    std::vector<Link> links;
    for(int i=0;i<lines.features.size();++i) {
        if(i%256==0)progress(.01+.16*i/lines.features.size(),"解析通行方向与限速");
        auto& f=lines.features.at(i);
        if(!present(f.geom))continue;
        int allowed=both;
        if(o.direction>=0) {
            auto value=f.values.value(o.direction).toString().trimmed().toCaseFolded();
            auto it=codes.constFind(value);
            if(it==codes.cend()) {
                ++result.unknown;
                if(!o.unknownAsBoth)
                    problem(QString("第 %1 条道路的方向值「%2」未定义。请核对字段码，或明确允许空值和未知码双向通行。")
                        .arg(i+1).arg(value.isEmpty()?"空":value.left(60)));
            }else allowed=*it;
        }
        if(!allowed)continue;
        QString level=o.level>=0?f.values.value(o.level).toString().trimmed():QString{};
        bool usedFallback=false;
        auto readSpeed=[&](int field,int direction){
            if(!o.fastest||field<0||!(direction&allowed))return o.fallbackSpeed;
            bool ok=false;
            double value=f.values.value(field).toDouble(&ok);
            if(ok&&std::isfinite(value)&&value>0)return value;
            usedFallback=true;return o.fallbackSpeed;
        };
        double speed=readSpeed(o.speed,forward);
        double reverseSpeed=readSpeed(o.reverseSpeed>=0?o.reverseSpeed:o.speed,backward);
        if(usedFallback)++result.fallback;
        if(reverse){
            allowed=((allowed&forward)?backward:0)|((allowed&backward)?forward:0);
            std::swap(speed,reverseSpeed);
        }
        auto shape=toPlane(f.geom);
        auto visit=[&](auto&& self,const OGRGeometry& geom)->void{
            if(wkbFlatten(geom.getGeometryType())==wkbLineString) {
                auto& line=*geom.toLineString();
                for(int k=1;k<line.getNumPoints();++k) {
                    QPointF a(line.getX(k-1),line.getY(k-1)),b(line.getX(k),line.getY(k));
                    double d=norm(b-a);
                    if(!std::isfinite(d))problem("路网中包含无效坐标。");
                    if(d*units>1e-8)links.push_back({a,b,i,allowed,speed,reverseSpeed,level,k==1,k==line.getNumPoints()-1,{}});
                }
            }else if(OGR_GT_IsSubClassOf(geom.getGeometryType(),wkbGeometryCollection)) {
                const auto& group=*geom.toGeometryCollection();
                for(int k=0;k<group.getNumGeometries();++k)self(self,*group.getGeometryRef(k));
            }else problem("请选择仅包含线或多段线的道路图层。");
        };
        visit(visit,*shape);
    }
    if(links.empty())problem("没有可通行的有效线段。");
    result.segments=int(links.size());
    std::optional<SpatialIndex> index;
    bool indexed=service&&stops.size()>8;
    if(o.connectCrossings||indexed){
        std::vector<OGREnvelope> boxes;
        boxes.reserve(links.size());
        for(const auto& l:links) {
            OGREnvelope e;e.Merge(l.a.x(),l.a.y());e.Merge(l.b.x(),l.b.y());boxes.push_back(e);
        }
        index.emplace(boxes);
        if(o.connectCrossings)for(int i=0;i<result.segments;++i) {
            if(i%256==0)progress(.18+.25*i/result.segments,"在同层路口切分道路");
            for(int other:index->query(boxes[i]))if(i<other)intersect(links[i],links[other]);
        }
    }
    QVector<int> ids(stops.size(),-1);
    for(int k=0;k<stops.size();++k) {
        auto q=fromStops(stops[k]);
        double gap=std::numeric_limits<double>::infinity(),offset=0;
        int best=-1;
        if(k%64==0)progress(.44+.08*k/stops.size(),"将位置吸附到最近的可通行路段");
        QVector<int> nearby;
        if(indexed){
            OGREnvelope box;
            double radius=(o.snapRadius+1e-6)/units;
            box.Merge(q.x()-radius,q.y()-radius);box.Merge(q.x()+radius,q.y()+radius);
            nearby=index->query(box);
        }
        const int choices=indexed?int(nearby.size()):result.segments;
        for(int j=0;j<choices;++j){
            if(j%16384==0)progress();
            int i=indexed?nearby[j]:j;
            const auto& l=links[i];
            auto v=l.b-l.a;
            double t=std::clamp(position(q,l.a,v),0.,1.);
            double delta=norm(q-(l.a+t*v))*units;
            if(delta<gap||(delta==gap&&i<best)){gap=delta;offset=t;best=i;}
        }
        if(best<0 || gap>o.snapRadius+1e-6){
            if(service){result.offsets.append(-1.);continue;}
            problem(QString("第 %1 个点距最近的可通行道路 %2 米，超出吸附半径 %3 米。请靠近道路重新选点。")
                   .arg(k+1).arg(gap,0,'f',1).arg(o.snapRadius));
        }
        links[best].split(offset,k);
        result.offsets.append(gap);
    }
    index.reset();
    Network net(sr,std::max(1e-7,o.joinTolerance)/units);
    int i=0;
    for(auto& l:links) {
        if(i++%1024==0)progress(.52+.37*i/result.segments,"建立有向路网");
        l.splits.push_back({0});l.splits.push_back({1});
        std::sort(l.splits.begin(),l.splits.end(),[](auto& a,auto& b){return a.t<b.t;});
        int previous=-1;
        double last=-1;
        for(auto cut:l.splits) {
            if(previous<0||cut.t-last>epsilon) {
                auto xy=l.a+cut.t*(l.b-l.a);
                bool junction=cut.t<=epsilon||cut.t>=1-epsilon||o.connectCrossings;
                QPointF extension;
                if(cut.t<=epsilon&&l.start)extension=(l.a-l.b)/norm(l.a-l.b);
                if(cut.t>=1-epsilon&&l.end)extension=(l.b-l.a)/norm(l.b-l.a);
                int current=net.node(xy,junction,l.level,extension);
                if(previous>=0)net.connect(previous,current,l.source,l.allowed,l.speed,l.reverseSpeed,service);
                last=cut.t;previous=current;
            }
            if(cut.stop>=0)ids[cut.stop]=previous;
        }
    }
    result.nodes=int(net.nodes.size());
    net.ids=std::move(ids);
    net.bins.clear();
    return net;
}
} // namespace mygis::network
