#include "check.h"
#include "core/demo.h"
#include "analysis/route.h"
#include "analysis/raster.h"
#include "analysis/operation.h"
using namespace mygis;
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    initializeGis();
    try {
        QTemporaryDir tmp;
        auto p=sampleProject(tmp.path());
        auto find=[&](const QString& name)->const Layer&{
            for(const auto& l:std::as_const(p.layers)) if(l.name==name)return l;
            throw std::runtime_error("Missing sample layer");
        };
        const auto& roads=find("城市道路").data;
        const auto& water=find("水系与湖泊").data;
        const auto& buildings=find("建筑轮廓").data;
        const auto& blocks=find("城市地块");
        const auto& stations=find("公交站点");
        for(const auto& l:std::as_const(p.layers)) {
            if(l.raster)continue;
            CHECK(!l.data.features.isEmpty());
            for(const auto& f:l.data.features) {
                CHECK(present(f.geom));
                CHECK(f.geom->IsValid());
                CHECK(f.values.size()==l.data.fields.size());
            }
        }
        for(const auto& f:buildings.features) {
            auto i=f.values[0].toInt()-1;
            CHECK(i>=0&&i<blocks.data.features.size());
            CHECK(blocks.data.features[i].geom->Contains(f.geom.get()));
        }
        int crossing=0;
        for(const auto& f:roads.features) for(const auto& w:water.features) {
            if(!f.geom->Intersects(w.geom.get()))continue;
            if(f.values[1]!="桥梁")fprintf(stderr,"unexpected crossing %s / %s\n", qPrintable(f.values[0].toString()),qPrintable(w.values[0].toString()));
            CHECK(f.values[1]=="桥梁");++crossing;
        }
        CHECK(crossing==5);
        QVector<QPointF> via;
        for(const auto& f:stations.data.features) {
            auto* pt=f.geom->toPoint();via<<QPointF(pt->getX(),pt->getY());
        }
        RouteOptions options;options.snapRadius=1;options.speed=2;
        auto route=shortestPath(roads,via,stations.crs(),options);
        CHECK(route.meters>10000&&route.offsets.size()==via.size());
        for(double d:route.offsets)CHECK(d<.01);
        for(const auto& f:find("公交线路").data.features) {
            auto* bus=f.geom->toLineString();
            for(int j=1;j<bus->getNumPoints();++j) {
                OGRLineString edge;
                edge.addPoint(bus->getX(j-1),bus->getY(j-1));
                edge.addPoint(bus->getX(j),bus->getY(j));
                CHECK(std::any_of(roads.features.cbegin(),roads.features.cend(),[&](const Feature& road) {
                    return road.geom->Contains(&edge);
                }));
            }
        }
        auto& image=find("多光谱 RGB + 近红外").image;
        auto& dem=find("高程 DEM").image;
        CHECK(image.bands==4 && dem.bands==1 && sameGrid(image,dem));
        auto ndvi=[&](QPointF local) {
            auto pixel=sampleRaster(image,local+QPointF(500000,3300000));
            return (pixel[3]-pixel[0])/(pixel[3]+pixel[0]);
        };
        CHECK(ndvi({-1810,1450})<-.2);
        CHECK(ndvi({2170,-1535})<-.2);
        CHECK(ndvi({320,-76})<-.2);
        CHECK(ndvi({-2710,2370})>.55);
        Operation req;req.id="farther";req.first=blocks.id;req.second=stations.id;req.parameter=500;
        auto result=execute(p,req);
        CHECK(!result.layer.data.features.isEmpty());
        fprintf(stdout,"stations %d  separated parcels %d/%d  crossings %d  route %.2fm\n",
            int(via.size()),int(result.layer.data.features.size()),int(blocks.data.features.size()),crossing,route.meters);
        return 0;
    } catch (const std::exception& e) {fprintf(stderr,"%s\n",e.what());return 1;}
}
