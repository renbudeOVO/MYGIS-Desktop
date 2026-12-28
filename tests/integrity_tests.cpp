#include "raster_fixture.h"
#include "analysis/raster_internal.h"
using namespace mygis;
using namespace mygis::raster_detail;
using namespace fixture;

namespace {
RasterInfo makeData(const QString& path,bool mask) {
    auto* driver=GetGDALDriverManager()->GetDriverByName("GTiff");
    Dataset ds(driver->Create(path.toUtf8(),100,100,1,GDT_UInt16,nullptr));
    CHECK(ds);
    double gt[]{500001.5,10,0,3300003.5,0,-12};
    auto crs=parseCrs("32650");
    CHECK(ds->SetGeoTransform(gt)==CE_None && ds->SetSpatialRef(&crs)==CE_None);
    QVector<quint16> raw(10000);
    for(int i=0;i<raw.size();++i)raw[i]=quint16(1000+i);
    raw[0]=0; raw[1]=65535;raw[2]=1;raw[3]=65000;raw[4]=1595;
    auto& band=getBand(*ds,1);
    CHECK(band.SetNoDataValue(65535)==CE_None);
    CHECK(band.RasterIO(GF_Write,0,0,100,100,raw.data(),100,100,GDT_UInt16,0,0)==CE_None);
    if(mask) {
        CHECK(ds->CreateMaskBand(GMF_PER_DATASET)==CE_None);
        auto* m=band.GetMaskBand();CHECK(m);
        QVector<quint8> usable(raw.size(),255);usable[4]=0;
        CHECK(m->RasterIO(GF_Write,0,0,100,100,usable.data(),100,100,GDT_Byte,0,0)==CE_None);
    }
    ds.reset();
    return readRaster(path);
}

void run() {
    QTemporaryDir temp(QDir::tempPath()+"/无效值与精度 XXXXXX");
    CHECK(temp.isValid());
    auto input=makeData(temp.filePath("原始.tif"),false);
    auto masked=makeData(temp.filePath("带掩膜.tif"),true);
    CHECK(rasterStats(input,1).count==9999);
    CHECK(rasterStats(masked,1).count==9998);
    auto bytes=read(input.path);
    RasterJob job; job.op="convert";
    auto emitFile=[&](const RasterInfo& src,const QString& name) {
        job.output=temp.filePath(name);
        runRaster(src,job);
        return readRaster(job.output);
    };
    auto at=[](const RasterInfo& a,int i){return sampleRaster(a,{500006.5+10*i,3299997.5})[0];};
    auto jp=emitFile(input,"整型.jp2");
    CHECK(jp.type==input.type && sameGrid(jp,input));
    CHECK(at(jp,0)==0 && at(jp,3)==65000);
    CHECK(std::isnan(at(jp,1)) && rasterStats(jp,1).count==9999);
    job.scaleToByte=true;
    for(int i=0;i<2;++i) {
        const auto& src=i?masked:input;
        auto out=emitFile(src,QString("拉伸%1.tif").arg(i));
        CHECK(sameGrid(src,out) && out.type=="Byte");
        printf("byte values: %.3f %.3f %.3f %.3f %.3f\n",at(out,0),at(out,1),at(out,2),at(out,3),at(out,4));
        CHECK(at(out,0)==1 && std::isnan(at(out,1)));
        CHECK(at(out,2)==1 && at(out,3)==255);
        CHECK(rasterStats(out,1).count==9999-i);
        auto png=emitFile(src,QString("展示%1.png").arg(i));
        CHECK(at(png,0)==1 && std::isnan(at(png,1)) && at(png,3)==255);
        CHECK(rasterStats(png,1).count==9999-i);
    }
    job.scaleToByte=false;job.assignNoData=true;job.noData=-9999;
    FAILS(emitFile(input,"负整数.tif"));
    CHECK(!QFileInfo::exists(job.output));
    job.dataType="Float32";
    auto floating=emitFile(input,"替换.tif");
    CHECK(at(floating,0)==0 && std::isnan(at(floating,1)) && floating.noData[0]==-9999);
    CHECK(at(floating,3)==65000);
    auto floatMask=emitFile(masked,"替换掩膜.tif");
    CHECK(std::isnan(at(floatMask,4)) && rasterStats(floatMask,1).count==9998);
    FAILS(emitFile(input,"浮点.jp2"));
    job.noData=0;
    FAILS(emitFile(input,"冲突.tif"));
    job=RasterJob{};job.op="convert";job.noData=0;job.assignNoData=true;job.tagNoDataOnly=true;
    auto retagged=emitFile(input,"仅标记.tif");
    CHECK(std::isnan(at(retagged,0)) && at(retagged,1)==65535);
    job=RasterJob{};job.op="subtract";job.scale=.0001;
    job.independentB=true;job.scaleB=.0001;job.offsetB=-.1;
    auto diff=emitFile(input,"独立定标.tif");
    CHECK(std::abs(at(diff,3)-.1)<1e-7 && std::isnan(at(diff,1)));
    job=RasterJob{};job.op="mask";job.mask.crs=input.crs;
    job.mask.features.append(Feature{geometry("POLYGON((500005 3300001,500067 3300001,500067 3299959,500005 3299959,500005 3300001))"),{},0});
    auto cut=emitFile(input,"不对齐的边界.tif");
    CHECK(cut.width==7 && cut.height==4 && cut.bounds.left()==input.bounds.left());
    CHECK(cut.bounds.bottom()==input.bounds.bottom() && cut.pixelHeight==12 && cut.pixelWidth==10);
    CHECK(at(cut,0)==0 && std::isnan(at(cut,1)) && at(cut,3)==65000);
    CHECK(at(cut,6)==1006);
    CHECK(read(input.path)==bytes);
}
}
GIS_TESTS(run)
