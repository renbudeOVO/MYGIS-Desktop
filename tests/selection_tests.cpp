#include "check.h"
#include "analysis/selection.h"
#include "analysis/vector.h"
#include "core/demo.h"

using namespace fixture;
using namespace mygis;
using enum Comparison;

static void run(){
    VectorData d;
    d.fields={{"名称",OFTString},{"编码",OFTInteger64},{"面积(㎡)",OFTReal},{"时间",OFTDate},{"编号",OFTString}};
    d.features={
        {{},{QVariant(),qint64(9007199254740992LL),10.25,"2025/02/15","001"}},
        {{},{QString(""),qint64(9007199254740993LL),20.75,"2024/02/29","1"}},
        {{},{"公园",qint64(-1),22.5,QVariant(),"02"}},
        {{},{"中山路",qint64(99),22.5,"2025-01-06","A"}},
        {{},{"中山路 ",qint64(32),0.,"2025-01-06","B"}},
        {{},{"100%绿",qint64(-12),3.5,QVariant(),"C"}}
    };
    auto hit=[&](Criterion c){return filterByAttributes(d,{c},true);};
    CHECK(hit({0,Missing})==QSet<int>{0});
    CHECK(hit({0,Blank})==QSet<int>{1});
    CHECK(hit({0,Present}).size()==5);
    CHECK(hit({0,NotBlank}).size()==4);
    CHECK(hit({0,Equal,"中山路"})==QSet<int>{3});
    CHECK(hit({0,Contains,"100%"})==QSet<int>{5});
    CHECK(hit({0,StartsWith,"100%"})==QSet<int>{5});
    CHECK(hit({0,EndsWith,"路"})==QSet<int>{3});
    CHECK((hit({0,Different,"公园"})==QSet<int>{1,3,4,5}));
    CHECK((hit({0,Excludes,"路"})==QSet<int>{1,2,5}));
    CHECK(hit({4,Equal,"1"})==QSet<int>{1});
    CHECK(hit({4,Equal,"a"})==QSet<int>{3});
    CHECK(hit({1,Equal,"9007199254740993"})==QSet<int>{1});
    CHECK(hit({1,Greater,"9007199254740992"})==QSet<int>{1});
    CHECK(hit({3,Equal,"2024-02-29"})==QSet<int>{1});
    CHECK(hit({3,Less,"2025/01/01"})==QSet<int>{1});
    CHECK(hit({-1,Different,"公园"}).size()==5);
    CHECK(hit({-1,Excludes,"路"}).size()==4);
    FAILS(hit({2,Equal,"inf"}));FAILS(hit({1,Equal,"9223372036854775808"}));
    FAILS(hit({3,Equal,"2025-02-29"}));FAILS(hit({2,Greater,"８０"}));
    FAILS(hit({0,Contains,""}));FAILS(hit({15,Equal,"1"}));
    QVector<Criterion> pair{{2,Greater,"15"},{0,Contains,"路"}};
    CHECK(filterByAttributes(d,pair,true)==QSet<int>{3});
    CHECK((filterByAttributes(d,pair,false)==QSet<int>{1,2,3,4}));
    CHECK(filterByAttributes(d,pair,false,QSet<int>{4,5})==QSet<int>{4});
    CHECK(filterByAttributes(d,pair,true,QSet<int>{}).isEmpty());
    CHECK((combineSelection({1,2},{2,3},SelectionMode::Replace)==QSet<int>{2,3}));
    CHECK((combineSelection({1,2},{2,3},SelectionMode::Add)==QSet<int>{1,2,3}));
    CHECK(combineSelection({1,2},{2,3},SelectionMode::Intersect)==QSet<int>{2});
    CHECK(combineSelection({1,2},{2,3},SelectionMode::Subtract)==QSet<int>{1});
    auto p=points();auto a=parcels();
    p.features.append({geometry("POINT(114 30.01)"),{"边界"},15});
    p.features.append({{},{"缺少位置"},-1});
    CHECK((filterByLocation(p,a,"select")==QSet<int>{0,2,3}));
    CHECK(filterByLocation(p,a,"select",0,QSet<int>{1,2})==QSet<int>{2});
    CHECK(filterByLocation(p,a,"disjoint")==QSet<int>{1});
    CHECK((filterByLocation(p,a,"within")==QSet<int>{0,2}));
    CHECK((filterByLocation(a,p,"contains")==QSet<int>{0,1}));
    CHECK(filterByLocation(p,a,"touches")==QSet<int>{3});
    CHECK(filterByLocation(p,a,"farther",450)==QSet<int>{1});
    CHECK(filterByLocation(p,a,"farther",1000).isEmpty());
    CHECK(filterByLocation(p,a,"nearby",5000).size()==4);
    CHECK(filterByLocation(p,analyzeVector("reproject",a,nullptr,0,"32650"),"within").size()==2);
    FAILS(filterByLocation(a,p,"delete"));FAILS(filterByLocation(a,p,"nearby",-2));
    auto lines=points();lines.features={{geometry("LINESTRING(113.9 30.001,114.1 30.001)"),{"穿过"},-1}};
    CHECK((filterByLocation(a,lines,"crosses")==QSet<int>{0,1}));
    auto b=a;b.fields.clear();b.features={{geometry("POLYGON((113.99 29.99,114.001 29.99,114.001 30.001,113.99 30.001,113.99 29.99))"),{},-1}};
    CHECK(filterByLocation(a,b,"overlaps")==QSet<int>{0});
    Task cancel;cancel.stop=true;
    {TaskScope scoped(&cancel);FAILS(filterByAttributes(d,pair,true));FAILS(filterByLocation(a,p,"contains"));}
    QTemporaryDir dir;CHECK(dir.isValid());
    auto demo=sampleProject(dir.path());
    auto get=[&](const QString& name)->const VectorData&{
        for(const auto& l:demo.layers)if(l.name==name)return l.data;
        problem("练习图层缺失");
    };
    auto& stops=get("公交站点");
    auto selected=filterByAttributes(stops,{{2,Greater,"1700"},{3,Equal,"是"}},true);
    CHECK(!selected.isEmpty()&&selected.size()<19);
    auto far=filterByLocation(get("城市地块"),stops,"farther",500);
    CHECK(far.size()==553);
    fprintf(stdout,"%lld transfer stations with daily traffic > 1700 and %lld parcels over 500 m away\n",
        qint64(selected.size()),qint64(far.size()));
}
GIS_TESTS(run)
