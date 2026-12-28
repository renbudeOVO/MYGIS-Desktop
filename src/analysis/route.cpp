#include "analysis/network_p.h"
#include "core/context.h"
#include <queue>

namespace mygis {
void network::Network::travel(int a,int b,bool fastest,RouteResult& result,OGRLineString& output) const {
        using Item=std::pair<double,int>;
        std::priority_queue<Item,std::vector<Item>,std::greater<Item>> queue;
        std::vector<double> distance(nodes.size(),std::numeric_limits<double>::infinity());
        std::vector<std::pair<int,int>> parent(nodes.size(),{-1,-1});
        distance[a]=0;queue.emplace(0,a);
        int visits=0;
        while(!queue.empty()) {
            if(++visits%1024==0)progress();
            const auto [cost,at]=queue.top();queue.pop();
            if(at==b)break;
            if(cost>distance[at])continue;
            const auto& edges=nodes[at].edges;
            for(int i=0;i<int(edges.size());++i) {
                const auto& edge=edges[i];
                double candidate=cost+(fastest?edge.seconds:edge.meters);
                if(candidate>=distance[edge.to])continue;
                parent[edge.to]={at,i};
                distance[edge.to]=candidate;queue.emplace(candidate,edge.to);
            }
        }
        if(!std::isfinite(distance[b]))problem("两点之间没有可通行的路径。请检查路段是否断开、单向限制是否正确。若平面路口未打断，可勾选「连接同层交叉口」。");
        std::vector<std::pair<int,int>> path;
        for(int v=b;v!=a;v=parent[v].first)path.push_back(parent[v]);
        if(!output.getNumPoints())output.addPoint(nodes[a].xy.x(),nodes[a].xy.y());
        for(auto it=path.rbegin();it!=path.rend();++it) {
            auto [from,index]=*it;
            const auto& edge=nodes[from].edges[index];
            result.meters+=edge.meters;result.minutes+=edge.seconds/60;
            if(result.traversed.isEmpty()||result.traversed.last()!=edge.source)
                result.traversed.append(edge.source);
            auto xy=nodes[edge.to].xy;
            output.addPoint(xy.x(),xy.y());
        }
    }

RouteResult shortestPath(const VectorData& lines,const QVector<QPointF>& stops,
                         const QString& stopCrs,const RouteOptions& o) {
    if(stops.size()<2)problem("请指定起点和终点。");
    RouteResult result;
    auto net=network::prepare(lines,stops,stopCrs,o,result);
    const auto& ids=net.ids;
    auto route=std::make_unique<OGRLineString>();
    for(int k=1;k<ids.size();++k) {
        if(ids[k]<0 || ids[k-1]<0)problem("无法将输入点加入道路网络。");
        progress(.90+.09*(k-1)/(ids.size()-1),"计算最小代价路径");
        net.travel(ids[k-1],ids[k],o.fastest,result,*route);
    }
    if(route->getNumPoints()<2)problem("起终点吸附到了同一位置，请选择两个不同的位置。");
    result.path.crs=lines.crs;
    result.path.geometryType=wkbLineString;
    result.path.fields={{"长度_m",OFTReal},{"路段数",OFTInteger},{"起点偏移_m",OFTReal},{"终点偏移_m",OFTReal}};
    QVector<QVariant> values{result.meters,int(result.traversed.size()),result.offsets.first(),result.offsets.last()};
    if(o.fastest) {
        result.path.fields.append({"预计分钟",OFTReal});
        values.append(result.minutes);
    }
    Transform back(net.crs,parseCrs(lines.crs));
    result.path.features.append({back(owned(route.release())),values,1});
    progress(1,"路径计算完成");
    return result;
}
} // namespace mygis
