#include "raster_fixture.h"
#include <QJsonDocument>
using namespace mygis;
using namespace fixture;
namespace {
void test(const QDir& dir) {
    auto a=grid(dir.filePath("影像.tif"),2);
    auto path=dir.filePath("质量.tif");
    auto qa=grid(path,1);
    {
        GDALDatasetUniquePtr ds(GDALDataset::Open(path.toUtf8(),GDAL_OF_RASTER|GDAL_OF_UPDATE));
        CHECK(ds);
        std::vector<int> codes(64,64);
        for(int bit=0;bit<8;++bit)codes[bit+1]=1<<bit;
        codes[9]=0;codes[10]=4;codes[11]=5;codes[12]=6;
        CHECK(ds->GetRasterBand(1)->RasterIO(GF_Write,0,0,8,8,codes.data(),8,8,GDT_Int32,0,0)==CE_None);
    }
    RasterJob j;j.op="quality";j.otherPath=qa.path;j.qualityMode="landsat89";
    j.output=dir.filePath("筛选.tif");runRaster(a,j);
    auto result=readRaster(j.output);
    CHECK(result.analysis["count"].toInt()==53&&result.analysis["kept"].toInt()==54);
    CHECK(rasterStats(result,2).count==53);
    j.output=dir.filePath("筛选2.tif");j.qualityMode="scl";FAILS(runRaster(a,j));CHECK(!QFileInfo::exists(j.output));
    j.qualityMode="keep";j.qualityValues={4,5,6};runRaster(a,j);
    CHECK(rasterStats(readRaster(j.output),1).count==4);
    j.output=dir.filePath("筛选3.tif");j.qualityMode="reject";runRaster(a,j);
    CHECK(rasterStats(readRaster(j.output),1).count==58);
    j.output=dir.filePath("不含定标.tif");j.calibrate=true;
    FAILS(runRaster(a,j));CHECK(!QFileInfo::exists(j.output));
    j.calibrate=false;j.otherPath=grid(dir.filePath("错位.tif"),1,510000).path;
    j.output=dir.filePath("错位结果.tif");FAILS(runRaster(a,j));
    j.alignQuality=true;FAILS(runRaster(a,j));CHECK(!QFileInfo::exists(j.output));
    j.otherPath=grid(dir.filePath("右移.tif"),1,500010).path;
    runRaster(a,j);
    CHECK(rasterStats(readRaster(j.output),1).count==55);
}
void real(const QDir& dir){
    if(!qEnvironmentVariableIsSet("MYGIS_PUBLIC_FIXTURES"))return;
    QDir root(qEnvironmentVariable("MYGIS_PUBLIC_FIXTURES")+"/S2");
    auto src=readRaster(root.filePath("sentinel_c1.tif"));
    RasterJob j;j.op="quality";j.otherPath=root.filePath("c1_scl.tif");j.qualityMode="scl";
    j.output=dir.filePath("东湖_保留定标参数.tif");
    FAILS(runRaster(src,j));
    j.alignQuality=true;runRaster(src,j);
    auto masked=readRaster(j.output);
    auto ref=QJsonDocument::fromJson(read(root.filePath("c1ref.json"))).object();
    auto n=ref["valid_count"].toInteger();
    CHECK(n==1041744);
    CHECK(masked.analysis["count"].toInteger()==n&&masked.analysis["aligned"].toBool());
    CHECK(masked.type=="Float32"&&masked.scales[0]==.0001&&masked.offsets[0]==-.1);
    j.calibrate=true;j.output=dir.filePath("东湖_筛选并定标.tif");
    runRaster(src,j);
    auto scaled=readRaster(j.output);
    CHECK(scaled.bands==4&&scaled.type=="Float64"&&scaled.scales[0]==1&&scaled.offsets[0]==0);
    CHECK(sameGrid(src,scaled)&&rasterStats(scaled,4).count==quint64(n));
    RasterJob nd;nd.op="ndvi";nd.band=4;nd.otherBand=1;nd.output=dir.filePath("东湖_筛选后NDVI.tif");
    runRaster(scaled,nd);
    auto ndInfo=readRaster(nd.output);
    CHECK(ndInfo.analysis.value("outside").toInt()==2&&!ndInfo.warnings.isEmpty());
    auto out=rasterStats(ndInfo,1);
    CHECK(out.count==quint64(n)&&std::abs(out.mean-ref["ndvi_mean"].toDouble())<1e-8);
    CHECK(std::abs(out.minimum-ref["ndvi_min"].toDouble())<1e-6);
    CHECK(std::abs(out.maximum-ref["ndvi_max"].toDouble())<1e-6);
    fprintf(stdout,"SCL->10m valid %lld rejected %lld mean %.12f min %.8f max %.8f\n",
        n,1048576-n,out.mean,out.minimum,out.maximum);
}
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);initializeGis();QTemporaryDir dir;
    try {
        CHECK(dir.isValid());test(QDir(dir.path()));
        auto args=app.arguments();QDir output(args.size()==2?args[1]:dir.path());
        CHECK(output.mkpath("."));real(output);fprintf(stdout,"OK\n");
    }catch(const std::exception& ex){fprintf(stderr,"%s\n",ex.what());return 1;}
}
