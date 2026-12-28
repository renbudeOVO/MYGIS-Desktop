#include "raster_fixture.h"
#include "map/renderer.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
using namespace mygis;
using namespace fixture;
namespace {
QString save(const RasterInfo& src,RasterJob job,const QDir& out,const QString& id) {
    job.output=out.filePath(id+".tif");runRaster(src,job);return job.output;
}
QPointF at(const RasterInfo& info,int row,int col){
    const auto& gt=info.transform;
    return {gt[0]+gt[1]*(col+.5)+gt[2]*(row+.5),gt[3]+gt[4]*(col+.5)+gt[5]*(row+.5)};
}
void local(const QDir& dir) {
    auto a=grid(dir.filePath("单秩.tif"),3);
    RasterJob p;p.op="pca";
    auto out=readRaster(save(a,p,dir,"成分"));
    CHECK(sameGrid(a,out)&&out.bands==3&&out.type=="Float32");
    CHECK(out.analysis.value("count").toInteger()==63);
    auto roots=out.analysis["eigenvalues"].toArray();
    CHECK(roots.size()==3&&std::abs(roots[0].toDouble()-1008.)<1e-7);
    CHECK(roots[1].toDouble()<1e-9&&roots[2].toDouble()<1e-9);
    auto values=sampleRaster(out,at(out,7,7));
    CHECK(std::abs(values.first()-31*std::sqrt(3.))<1e-4);
    CHECK(rasterStats(out,1).count==63);
    p.components=1;p.standardize=true;
    auto normalized=readRaster(save(a,p,dir,"标准化"));
    CHECK(normalized.bands==1&&std::abs(normalized.analysis["trace"].toDouble()-3)<1e-10);
    p.bandOrder={1,1};FAILS(save(a,p,dir,"重复"));CHECK(!QFileInfo::exists(dir.filePath("重复.tif")));
    p.bandOrder={1};FAILS(save(a,p,dir,"单波段"));
    p.bandOrder={1,2};p.components=3;FAILS(save(a,p,dir,"多出一项"));
    auto constant=grid(dir.filePath("常数.tif"),2);
    {
        GDALDatasetUniquePtr ds(GDALDataset::Open(constant.path.toUtf8(),GDAL_OF_RASTER|GDAL_OF_UPDATE));
        CHECK(ds&&ds->GetRasterBand(2)->Fill(18)==CE_None);
    }
    p.components=2;FAILS(save(constant,p,dir,"常数列"));
    p.standardize=false;
    CHECK(readRaster(save(constant,p,dir,"常数协方差")).bands==2);
    auto f=grid(dir.filePath("两块.tif"),2);
    {
        GDALDatasetUniquePtr ds(GDALDataset::Open(f.path.toUtf8(),GDAL_OF_RASTER|GDAL_OF_UPDATE));CHECK(ds);
        for(int b=1;b<=2;++b) {
            std::vector<double> d(64,b*16.);
            for(int j=0;j<32;++j)d[j]=b*400.;
            d[b]=0;
            CHECK(ds->GetRasterBand(b)->RasterIO(GF_Write,0,0,8,8,d.data(),8,8,GDT_Float64,0,0)==CE_None);
        }
    }
    RasterJob k;k.op="kmeans";k.classes=2;
    auto clusters=readRaster(save(f,k,dir,"聚类"));
    auto counts=clusters.analysis["counts"].toArray();
    auto display=rasterLegend(clusters,{});
    CHECK(display.items.size()==2&&display.items.first().second.name()==clusters.analysis["colors"].toArray().first().toString());
    RasterStyle style;style.mode="pseudo";style.stretch="manual";style.minimum=-1;style.maximum=1;
    auto ramp=rasterLegend(out,style);
    CHECK(ramp.ramp.size()==17&&ramp.caption.contains("-1"));
    CHECK(rasterLegend(a,{}).caption.contains("1 / 2 / 3"));
    CHECK(clusters.categorical&&clusters.noData.first()==0&&clusters.type=="Byte"&&counts.size()==2);
    CHECK(counts[0].toInt()==32&&counts[1].toInt()==30&&rasterStats(clusters,1).count==62);
    CHECK(sampleRaster(clusters,at(f,7,7))[0]==1&&sampleRaster(clusters,at(f,0,0))[0]==2);
    CHECK(readRaster(save(f,k,dir,"重复运算")).analysis==clusters.analysis);
    k.classes=3;FAILS(save(f,k,dir,"过多类别"));
    k.classes=1;FAILS(save(f,k,dir,"过少类别"));
    p.components=0;CHECK(readRaster(save(f,p,dir,"空值交集")).analysis["count"].toInt()==62);
}
void external(const QDir& dir) {
    auto home=qEnvironmentVariable("MYGIS_PUBLIC_FIXTURES");
    if(home.isEmpty())return;
    QDir root(home+"/S2");
    auto input=readRaster(root.filePath("sentinel.tif"));
    auto reference=QJsonDocument::fromJson(read(root.filePath("reference.json"))).object();
    CHECK(input.bands==4&&reference.value("count").toInt()==1048576);
    RasterJob p;p.op="pca";
    auto out=readRaster(save(input,p,dir,"主成分_东湖"));
    CHECK(sameGrid(input,out)&&out.bands==4&&out.analysis["count"]==reference["count"]);
    double worst=0;
    for(int i=0;i<4;++i) {
        auto err=std::abs(out.analysis["eigenvalues"].toArray()[i].toDouble()-reference["eigenvalues"].toArray()[i].toDouble());
        CHECK(err<1e-5);
        worst=std::max(err,worst);
        auto x=out.analysis["components"].toArray()[i].toArray();
        auto y=reference["components"].toArray()[i].toArray();
        for(int b=0;b<4;++b)CHECK(std::abs(x[b].toDouble()-y[b].toDouble())<1e-9);
    }
    for(auto q:reference["samples"].toArray()) {
        auto list=q.toArray();
        auto scores=sampleRaster(out,at(input,list[0].toInt(),list[1].toInt()));
        for(int b=0;b<4;++b)CHECK(std::abs(scores[b]-list[b+2].toDouble())<.001);
    }
    RasterJob nd;nd.op="ndvi";nd.band=4;nd.otherBand=1;
    auto ndvi=readRaster(save(input,nd,dir,"植被指数_东湖"));
    auto stats=rasterStats(ndvi,1);
    CHECK(stats.count==1048576&&std::abs(stats.mean-reference["ndvi_mean"].toDouble())<1e-8);
    RasterJob k;k.op="kmeans";k.classes=6;k.standardize=true;
    auto cl=readRaster(save(input,k,dir,"光谱聚类_东湖"));
    CHECK(cl.analysis["samples"].toInt()==32768&&cl.categorical);
    int total=0;
    for(auto value:cl.analysis["counts"].toArray()){CHECK(value.toInt()>0);total+=value.toInt();}
    CHECK(total==1048576&&rasterStats(cl,1).count==1048576);
    fprintf(stdout,"S2 max eigenvalue deviation %.10g, NDVI %.12f, 6 clusters %d valid pixels, %d iterations\n",
        worst,stats.mean,total,cl.analysis["iterations"].toInt());
}
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);initializeGis();
    try {
        QTemporaryDir temp;CHECK(temp.isValid());local(QDir(temp.path()));
        auto args=app.arguments();QDir folder(args.size()==2?args[1]:temp.path());
        CHECK(QDir().mkpath(folder.absolutePath()));external(folder);
        fprintf(stdout,"OK\n");
    }catch(const std::exception& ex){fprintf(stderr,"%s\n",ex.what());return 1;}
}
