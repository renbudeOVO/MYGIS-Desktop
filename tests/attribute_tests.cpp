#include "check.h"
#include "analysis/attributes.h"
#include "analysis/formula.h"
#include "core/table.h"
using namespace mygis;
using namespace fixture;
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    initializeGis();
    try {
        auto records=fixture::points();
        records.fields={{"编号",OFTString},{"甲",OFTInteger},{"B]",OFTReal},{"分类",OFTString}};
        records.features[0].values={"01",1,2.,"林地"};
        records.features[1].values={"02",QVariant(),2.,"林地 "};
        records.features[2].values={"03",1,0.,QVariant()};
        auto field=calculateField(records,"比值","[甲] / [B]]]");
        CHECK(field.computed==1&&field.missing==1&&field.undefined==1);
        CHECK(field.data.features[0].values.last().toDouble()==.5);
        CHECK(field.data.features[1].values.last().isNull()&&field.data.features[2].values.last().isNull());
        CHECK(records.fields.size()==4 && field.data.fields.size()==5);
        auto multi=calculateField(records,"表达式","coalesce([甲], 0) + [B]]] + $x + $y + isnull([甲])",{1});
        CHECK(multi.computed==1&&multi.missing==0);
        CHECK(multi.data.features[0].values.last().isNull());
        CHECK(std::abs(multi.data.features[1].values.last().toDouble()-147.02)<1e-10);
        auto maths=calculateField(records,"逻辑","if（[B]]]>0，round(4.7) + (2^3^2) - floor(10.9)，1）");
        CHECK(maths.data.features[0].values.last().toDouble()==507);
        CHECK(maths.data.features[2].values.last().toDouble()==1);
        FAILS(calculateField(records,"编号","3"));
        FAILS(calculateField(records,"逻辑","[编号]*3"));
        FAILS(calculateField(records,"逻辑","[b]]]"));
        FAILS(calculateField(records,"逻辑","A + B"));
        FAILS(calculateField(records,"逻辑","$other"));
        FAILS(calculateField(records,"逻辑","1",{12}));
        FAILS(calculateField(parcels(),"精度","[id64]"));
        FAILS(calculateField(parcels(),"点","$x"));
        FAILS(Formula("[花]+A"));
        FAILS(Formula("A+B+abs("));
        CHECK(std::abs(Formula("A*-B^2").evaluate(2,3)+18)<1e-10);
        auto square=parcels();
        square.features[0].geom=geometry("POLYGON((0 0,1 0,1 1,0 1,0 0))");
        auto g=calculateField(square,"面积_km2","$area/1000000");
        CHECK(std::abs(g.data.features[0].values.last().toDouble()-12308.77836)<.001);
        CHECK(calculateField(square,"周长","$length").data.features[0].values.last().toDouble()>443000);
        VectorData table;
        table.fields={{"代码",OFTString},{"名字",OFTString},{"补助",OFTString}};
        table.features={{{},{"01","西区","10"},1},{{},{"01","东区","20"},2},{{},{" 02 ","南区","30"},3},
                        {{},{"3","北区","0"},4},{{},{QVariant(),"未定位","50"},5}};
        inferTableNumbers(table,0);
        CHECK(table.fields[2].type==OFTInteger64);
        MatchOptions keys{0,0};
        FAILS(matchFields(records,table,keys));
        table.features[1].values[0]="07";
        auto exact=matchFields(records,table,keys);
        CHECK(exact.matched==1 && exact.extraSpaces==1&&exact.unused==4&&exact.emptyKeys==1);
        CHECK(exact.data.features[0].values.last().toLongLong()==10);
        CHECK(exact.data.features[1].values.last().isNull());
        keys.trim=true;
        auto clean=matchFields(records,table,keys);
        CHECK(clean.matched==2&&clean.missing==1&&clean.data.features[1].values.last().toLongLong()==30);
        CHECK(clean.data.features[1].geom==records.features[1].geom&&clean.data.features[1].fid==records.features[1].fid);
        table.features[1].values[0]="02";FAILS(matchFields(records,table,keys));
        auto original=summarize(records,1,3);
        CHECK(original.groups.size()==3 && original.extraSpaces==1);
        CHECK(original.groups.first().key.isNull());
        auto combined=summarize(records,1,3,{},true);
        CHECK(combined.groups.size()==2&&combined.groups[1].total==2&&combined.groups[1].count==1);
        CHECK(combined.groups[1].mean==1 && combined.groups[1].sd==0);
        auto stats=summarize(records,2).groups.first();
        CHECK(stats.median==2&&stats.total==3&&stats.sum==4&&stats.minimum==0&&stats.maximum==2);
        CHECK(std::abs(stats.sd-std::sqrt(8./9))<1e-12);
        CHECK(summarize(records,2,-1,{0,2}).groups.first().median==1.);
        CHECK(summarize(records,1,-1,{1}).groups.first().values().last().isNull());
        QTemporaryDir tmp;
        auto path=tmp.filePath("分组汇总.csv");
        exportSummary(combined,path);
        auto csv=QString::fromUtf8(read(path));CHECK(csv.contains("〈空值〉")&&csv.contains("林地"));
        FAILS(exportSummary(original,path));
        records.features[0].values[3]=" =2*3";
        auto safe=tmp.filePath("防止公式.csv");exportSummary(summarize(records,2,3),safe);
        CHECK(read(safe).contains("' =2*3"));
        fprintf(stdout,"OK\n");
    } catch(const std::exception& ex) {fprintf(stderr,"%s\n",ex.what());return 1;}
}
