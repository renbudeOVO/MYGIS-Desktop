#include "analysis/network_p.h"
#include "core/context.h"
#include "core/geo.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <tuple>

namespace mygis {
namespace {
using namespace network;
constexpr double infinity=std::numeric_limits<double>::infinity();
struct Best {
    double cost=infinity;
    int owner=-1;
};

QVector<int> indexPoints(const VectorData& data,const QString& crs,QVector<QPointF>& points) {
    if(data.crs.isEmpty())problem("请先指定点图层坐标系。");
    Transform convert(data.crs,crs);
    QVector<int> indices;
    for(const auto& f:data.features){
        progress();
        if(!present(f.geom)){indices<<-1;continue;}
        if(wkbFlatten(f.geom->getGeometryType())!=wkbPoint)
            problem("设施和待评估位置需要单点。多点图层可先用「拆分多部件」。");
        auto* p=f.geom->toPoint();
        indices<<int(points.size());
        points<<convert(QPointF(p->getX(),p->getY()));
    }
    return indices;
}

// Order by cost, then original facility order. Sites snapped to the same node
// therefore have one deterministic owner, never two copies of the same street.
std::vector<Best> nearestSites(const Network& net,const QVector<int>& sites,
                               double maxCost,bool byTime,ServiceResult& stats){
    using Item=std::tuple<double,int,int>;
    std::priority_queue<Item,std::vector<Item>,std::greater<Item>> queue;
    std::vector<Best> best(net.nodes.size());
    for(int i=0;i<sites.size();++i){
        if(sites[i]<0)continue;
        int at=net.ids[sites[i]];
        if(at<0)continue;
        ++stats.attached;
        if(best[at].owner!=-1)continue;
        best[at]={0,i};queue.emplace(0,i,at);
    }
    if(!stats.attached)problem("设施点均未吸附到道路。请核对坐标系、路网和吸附半径。");
    int steps=0;
    while(!queue.empty()){
        if(steps++%1024==0)progress(.90,"计算沿路到设施的最小代价");
        auto [cost,owner,u]=queue.top();queue.pop();
        if(best[u].cost!=cost||best[u].owner!=owner)continue;
        for(const auto& edge:net.nodes[u].edges){
            const double next=cost+(byTime?edge.seconds/60.:edge.meters);
            if(!std::isfinite(next)||next>maxCost)continue;
            auto& current=best[edge.to];
            if(next>current.cost||(next==current.cost&&owner>=current.owner))continue;
            current={next,owner};
            queue.emplace(next,owner,edge.to);
        }
    }
    return best;
}

void addColumn(VectorData& data,const QString& name,OGRFieldType type=OFTReal){
    data.fields.append({uniqueField(data.fields,name),type});
}
QVariant snapped(const Network& net,const ServiceResult& result,int index){
    return index<0||net.ids[index]<0?QVariant{}:QVariant(result.offsets.at(index));
}
QString status(int index,int node){
    return index<0?"无位置":node<0?"超出吸附半径":"已吸附";
}
}

ServiceResult serviceNetwork(const VectorData& roads,const VectorData& facilities,
                             double limit,bool inbound,const RouteOptions& o,const VectorData* locations){
    if(!std::isfinite(limit)||limit<=0)problem("可达距离或时间必须大于零。");
    if(roads.crs.isEmpty())problem("请先指定道路图层坐标系。");
    ServiceResult result;
    QVector<QPointF> points;
    auto sites=indexPoints(facilities,roads.crs,points);
    if(points.isEmpty())problem("设施点图层中没有有效位置。");
    QVector<int> destinations;
    if(locations)destinations=indexPoints(*locations,roads.crs,points);
    auto net=network::prepare(roads,points,roads.crs,o,result,true,inbound);
    auto best=nearestSites(net,sites,locations?infinity:limit,o.fastest,result);
    for(auto score:best)if(score.cost<=limit)++result.reached;
    const QString unit=o.fastest?"分钟":"m";
    auto& out=result.streets;
    out.crs=roads.crs;out.geometryType=wkbLineString;
    out.fields={{"设施序号",OFTInteger},{"设施FID",OFTInteger64},{"道路FID",OFTInteger64},
                {"长度_m",OFTReal},{"近端_"+unit,OFTReal},{"远端_"+unit,OFTReal}};
    Transform back(net.crs,parseCrs(roads.crs));
    QVector<double> assigned(sites.size(),0.);
    int step=0;
    for(const auto& section:net.sections){
        if(step++%1024==0)progress(.92+.06*step/net.sections.size(),"截取可达路段");
        const double length=section.meters;
        if(length<=1e-9)continue;
        const auto a=section.start,b=section.end;
        double fromA=(section.allowed&forward)?best[a].cost:infinity;
        double fromB=(section.allowed&backward)?best[b].cost:infinity;
        double costA=o.fastest?section.seconds/60.:length;
        double costB=o.fastest?section.reverseSeconds/60.:length;
        if(fromA>=limit&&fromB>=limit)continue;
        if(!(costA>0&&costB>0))problem("路段的单位通行成本过小，请检查速度字段。");
        // Along a section at fraction t the two costs are A + t*costA
        // and B + (1-t)*costB. Clip both at their budget and their crossing.
        double split=std::clamp((fromB-fromA+costB)/(costA+costB),0.,1.);
        auto emitPart=[&](int start,int end,double fraction,double cost){
            if(fraction*length<=1e-8)return;
            auto owner=best[start].owner;
            QPointF p=net.nodes[start].xy,q=net.nodes[end].xy;
            q=p+(q-p)*fraction;
            double partLength=length*fraction;
            double low=best[start].cost,high=low+cost*fraction;
            auto seg=std::make_unique<OGRLineString>();
            seg->addPoint(p.x(),p.y());seg->addPoint(q.x(),q.y());
            QVector<QVariant> row{owner+1,facilities.features.at(owner).fid,
                roads.features.at(section.source).fid,partLength,low,high};
            out.features.append({back(owned(seg.release())),std::move(row),out.features.size()+1});
            result.streetMeters+=partLength;
            assigned[owner]+=partLength;
        };
        if(fromA<limit)emitPart(a,b,std::min(split,(limit-fromA)/costA),costA);
        if(fromB<limit)emitPart(b,a,std::min(1.-split,(limit-fromB)/costB),costB);
    }
    auto& origins=result.facilities;
    origins=facilities;
    addColumn(origins,"设施序号",OFTInteger);
    addColumn(origins,"吸附偏移_m");addColumn(origins,"分配路长_m");
    addColumn(origins,"路网状态",OFTString);
    for(int i=0;i<sites.size();++i){
        progress();
        int index=sites[i],node=index<0?-1:net.ids[index];
        auto state=status(index,node);
        if(node>=0&&best[node].owner!=i)state="同址，归入设施 "+QString::number(best[node].owner+1);
        else if(node>=0&&!assigned[i])state="没有分配到可达路段";
        origins.features[i].values<<i+1<<snapped(net,result,index)<<(node>=0?QVariant(assigned[i]):QVariant{})<<state;
    }
    if(locations){
        auto& dest=result.locations;dest=*locations;
        addColumn(dest,"设施序号",OFTInteger);addColumn(dest,"设施FID",OFTInteger64);
        addColumn(dest,"吸附偏移_m");addColumn(dest,"路网_"+unit);addColumn(dest,"可达状态",OFTString);
        for(int i=0;i<destinations.size();++i){
            progress();
            int index=destinations[i],node=index<0?-1:net.ids[index];
            auto state=status(index,node);
            QVariant owner,id,cost;
            if(node>=0){
                const auto& nearest=best[node];
                state="沿路不可达";
                if(nearest.owner>=0){
                    owner=nearest.owner+1;id=facilities.features[nearest.owner].fid;
                    cost=nearest.cost;
                    if(nearest.cost<=limit){state="范围内";++result.within;}
                    else state="超出范围";
                }
            }
            dest.features[i].values<<owner<<id<<snapped(net,result,index)<<cost<<state;
        }
    }
    progress(1,"路网可达范围计算完成");
    return result;
}
} // namespace mygis
