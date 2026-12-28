#include "raster_fixture.h"
#include "core/project.h"
#include <QTextStream>

using namespace mygis;
using namespace fixture;
namespace {
void run() {
    QTemporaryDir work;
    CHECK(work.isValid());
    auto a=grid(work.filePath("整型.tif"),1,500000,GDT_UInt16,128);
    RasterJob job;job.op="convert";job.format="JP2OpenJPEG";job.output=work.filePath("整型.jp2");
    runRaster(a,job);
    auto out=readRaster(job.output);
    CHECK(sameGrid(a,out) && rasterStats(a,1).count==rasterStats(out,1).count);
    if(!qEnvironmentVariableIsSet("MYGIS_PUBLIC_FIXTURES"))return;
    QDir samples(qEnvironmentVariable("MYGIS_PUBLIC_FIXTURES")+"/GDAL");
    QTextStream log(stdout);log.setEncoding(QStringConverter::Utf8);
    int pass=0,bad=0;
    auto files=samples.entryList({"*.hdf","*.h5","*.nc","*.jp2"},QDir::Files);
    CHECK(files.size()==11);
    for(const auto& name:files) {
        auto path=samples.filePath(name);
        auto parts=subdatasets(path);int n=std::max(1,int(parts.size()));
        log<<name<<" "<<n<<" datasets\n";log.flush();
        for(int i=0;i<n;++i) {
            try {
                auto l=openLayer(path,true,parts.isEmpty()?QString{}:QString::number(i));
                auto& info=l.image;
                log<<"  "<<i<<" "<<info.driver<<" "<<info.width<<"x"<<info.height<<"x"<<info.bands
                   <<" "<<info.type<<" "<<crsId(l.crs()).left(45)<<" ";
                log.flush();
                if(name=="ll.jp2")CHECK(info.warnings.join("").contains("坐标轴顺序"));
                if(name=="orog_CRCM1.nc" && i<2)CHECK(info.locationArray&&sameCrs(info.crs,"4326"));
                auto stats=rasterStats(info,1);
                log<<"n="<<stats.count<<" mean="<<stats.mean<<" ";
                auto shown=renderRaster(info,{},info.crs,info.bounds,{128,128});
                CHECK(!shown.isNull());
                Project project;project.crs=info.crs;project.layers={l};
                auto saved=work.filePath(name+QString::number(i)+".mygis");saveProject(project,saved);
                auto p=readProject(saved);
                CHECK(p.sourceWarnings.isEmpty()&&p.layers[0].image.path==info.path);
                RasterJob j;j.op="convert";j.format="GTiff";j.output=work.filePath(name+QString::number(i)+".tif");
                runRaster(info,j);
                auto copy=readRaster(j.output);
                auto after=rasterStats(copy,1);
                CHECK(after.count==stats.count&&after.mean==stats.mean);
                CHECK(copy.type==info.type&&copy.bands==info.bands);
                CHECK(sameGrid(copy,info));
                log<<"OK\n";++pass;
            }catch(const std::exception& e){log<<"FAIL "<<QString::fromUtf8(e.what()).left(145)<<"\n";++bad;}
            log.flush();
        }
    }
    log<<"Subdatasets passed "<<pass<<" failed "<<bad<<Qt::endl;
    CHECK(bad==0);
}
}
GIS_TESTS(run)
