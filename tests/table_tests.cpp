#include "check.h"
#include "core/table.h"
#include "core/vector_io.h"
#include <ogrsf_frmts.h>
#include <QStringEncoder>
#include <cpl_string.h>
using namespace mygis;
using namespace fixture;
namespace {
void workbook(const QString& path,const char* name) {
    auto* driver=GetGDALDriverManager()->GetDriverByName(name);CHECK(driver);
    GDALDatasetUniquePtr ds(driver->Create(path.toUtf8(),0,0,0,GDT_Unknown,nullptr));CHECK(ds);
    auto* sheet=ds->CreateLayer("门店",nullptr,wkbNone);CHECK(sheet);
    for(const char* title:{"分店名称","longitude","纬度","编号"}) {
        OGRFieldDefn field(title,OFTString);CHECK(sheet->CreateField(&field)==OGRERR_NONE);
    }
    OGRFeature f(sheet->GetLayerDefn());f.SetField(0,"中央店");f.SetField(1,"114.25");f.SetField(2,"30.5");f.SetField(3,"0001");
    CHECK(sheet->CreateFeature(&f)==OGRERR_NONE);
    CHECK(ds->Close()==CE_None);
}
void validate(VectorData rows) {
    CHECK(rows.features.size()==4&&rows.fields.size()==5);
    auto map=suggestedMapping(rows);CHECK(map.x==1&&map.y==2);
    map.crs="4326";
    auto d=locateRows(rows,map);
    CHECK(d.features.size()==4&&d.warnings.size()==1&&d.fields.size()==6);
    CHECK(d.features[0].values[0]=="汉口,店"&&d.features[0].values[3].toString()=="0012");
    CHECK(d.features[0].values[4].toLongLong()==9007199254740993LL);
    CHECK(d.features[1].geom->toPoint()->getX()==-7.5);
    CHECK(d.features[1].geom->toPoint()->getY()==43.75);
    CHECK(d.features[2].geom==nullptr&&d.features[3].geom==nullptr);
    CHECK(!d.features[2].values.last().toString().isEmpty());
    map.y=map.x;FAILS(locateRows(rows,map));
}
void run(){
    QTemporaryDir tmp;
    QString text="名字,经度,纬度,编码,流水号\r\n\"汉口,店\",114.25,30.3,0012,9007199254740993\r\n店2,7 30 W,43 45 N,0065,42\r\n店3,,15,66,32\r\n店4,110,400,11,22\r\n";
    auto path=tmp.filePath("坐标 表.csv");write(path,text.toUtf8());
    CHECK(tableRows(path,{},2).features.size()==2);
    validate(tableRows(path,{}));
    QStringEncoder encoder(QStringConverter::Utf16,QStringConverter::Flag::WriteBom);
    auto wide=tmp.filePath("Unicode 表.csv");write(wide,encoder(text));
    CHECK(detectEncoding(wide)=="UTF-16");validate(tableRows(wide,{}));
    auto gb=tmp.filePath("旧表.csv");auto* encoded=CPLRecode(text.toUtf8(),"UTF-8","GB18030");
    CHECK(encoded);write(gb,QByteArray(encoded));CPLFree(encoded);
    CHECK(detectEncoding(gb)=="GB18030");validate(tableRows(gb,{}));
    auto wkt=tmp.filePath("几何.csv");write(wkt,"name;WKT\n甲;POINT(110 45)\n乙;POINT(114 30)\n");
    TableRead rules;rules.delimiter="SEMICOLON";
    auto data=tableRows(wkt,rules);auto map=suggestedMapping(data);CHECK(map.wkt==1);
    map.crs="4326";CHECK(locateRows(data,map).features.size()==2);
    auto tsv=tmp.filePath("无表头.tsv");write(tsv,"101\t114.25\t30\n102\t114.2\t29\n");
    rules.delimiter="TAB";rules.header=false;
    CHECK(tableRows(tsv,rules).features.size()==2);
    for(auto format:{"XLSX","ODS"}) {
        printf("testing %s\n",format);
        auto file=tmp.filePath("外业."+QString(format).toLower());workbook(file,format);
        TableRead sheet;sheet.sheet="门店";
        auto rows=tableRows(file,sheet);
        auto mapping=suggestedMapping(rows);mapping.crs="4326";
        auto points=locateRows(rows,mapping);
        CHECK(points.features.size()==1&&points.features[0].geom->toPoint()->getX()==114.25);
        CHECK(points.features[0].values[3].toString()=="0001");
    }
}
}
GIS_TESTS(run)
