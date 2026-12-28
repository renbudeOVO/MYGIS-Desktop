#include "analysis/raster_internal.h"

namespace mygis::raster_detail {
void verifySamples(const RasterInfo& before,const RasterInfo& after) {
    RasterInput a(before),b(after);
    if(before.width!=after.width||before.height!=after.height||before.bands!=after.bands||before.type!=after.type)
        problem("新影像网格或波段发生变化。");
    auto pixelIsPoint=[](GDALDataset& ds) {
        const char* value=ds.GetMetadataItem(GDALMD_AREA_OR_POINT);
        return value&&EQUAL(value,GDALMD_AOP_POINT);
    };
    if(pixelIsPoint(*a)!=pixelIsPoint(*b))problem("新影像像元基准发生变化。");
    auto equal=[](double x,double y){return x==y||(std::isnan(x)&&std::isnan(y));};
    auto sameBlock=[](Band& x,Band& y,Tile t,GDALDataType type) {
        QByteArray left(t.w*t.h*GDALGetDataTypeSizeBytes(type),Qt::Uninitialized);
        QByteArray right(left.size(),Qt::Uninitialized);
        auto read=[&](Band& band,QByteArray& values) {
            check(band.RasterIO(GF_Read,t.x,t.y,t.w,t.h,values.data(),t.w,t.h,type,0,0),
                "无法读取待核验的影像。");
        };
        read(x,left);read(y,right);return left==right;
    };
    for(int i=0;i<before.bands;++i) {
        auto& from=getBand(*a,i+1);
        auto& to=getBand(*b,i+1);
        if (from.GetRasterDataType()!=to.GetRasterDataType())
            problem("输出波段的像元类型发生变化。");
        auto* ct=from.GetColorTable();
        auto* result=to.GetColorTable();
        if(ct){
            if(!result || ct->GetColorEntryCount()>result->GetColorEntryCount())
                problem("栅格颜色表丢失，请检查输出格式。");
            for(int j=0;j<ct->GetColorEntryCount();++j) {
                auto* c=ct->GetColorEntry(j);auto* d=result->GetColorEntry(j);
                if(!c||!d||c->c1!=d->c1||c->c2!=d->c2||c->c3!=d->c3||c->c4!=d->c4)
                    problem("栅格颜色表或透明度无法无损保存为 GeoTIFF。");
            }
        }
        int srcND=0,dstND=0;
        auto x=from.GetNoDataValue(&srcND);auto y=to.GetNoDataValue(&dstND);
        if(srcND!=dstND||(srcND&&!equal(x,y))||!equal(before.scales[i],after.scales[i])||
           !equal(before.offsets[i],after.offsets[i])||QString::fromUtf8(from.GetUnitType())!=QString::fromUtf8(to.GetUnitType()))
            problem(QString("输出的第 %1 波段的定标参数、单位或无效值变化。").arg(i+1));
        bool masks=!(from.GetMaskFlags()&GMF_ALL_VALID) || !(to.GetMaskFlags()&GMF_ALL_VALID);
        Band* mask1=masks?from.GetMaskBand():nullptr;
        Band* mask2=masks?to.GetMaskBand():nullptr;
        if(masks&&(!mask1||!mask2))problem("新影像掩膜不可读。");
        progress(-1,QString("逐块核验原始像元与掩膜   %1 / %2").arg(i+1).arg(before.bands));
        forTiles(*a,[&](Tile t) {
            if(!sameBlock(from,to,t,from.GetRasterDataType())||(masks&&!sameBlock(*mask1,*mask2,t,GDT_Byte)))
                problem(QString("第 %1 波段的像元或掩膜不一致，已取消写入。").arg(i+1));
        });
    }
}
}
