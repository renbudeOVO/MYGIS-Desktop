#include "ui/tool_finder.h"

#include <QRegularExpression>
#include <algorithm>

namespace mygis {
const ToolSpec* findTool(const QString& id) {
    const auto& list=id.startsWith('@')?mapCommands():catalog();
    for(const auto& item:list)if(item.id==id)return &item;
    return nullptr;
}

const QVector<ToolCategory>& toolCategories() {
    static const QVector<ToolCategory> groups{
        {"prepare","导入与坐标","表格上图、投影、配准、乱码","globe","#176f88",
         {"@import","coordinates","@crs","@assign","reproject","rproject","georef","@encoding","@info"}},
        {"find","查找、筛选与测量","查地点、选要素、算面积","target","#096e65",
         {"@find","@bookmark","@query","@queryLocation","@distance","@area","geometry","select","within","disjoint"}},
        {"distance","周边与道路分析","缓冲区、最近距离、可达范围","route","#137763",
         {"buffer","nearby","farther","nearest","route","service","density"}},
        {"overlay","裁剪、叠加与合并","裁边界、相交、擦除、融合","overlap","#907030",
         {"clip","intersection","difference","union","merge","dissolve","rclip","mask","mosaic"}},
        {"data","属性表与统计","连接表格、分组汇总、分区统计","table","#7863a6",
         {"@table","calc","match","summary","join","count","zonal","sample","stats"}},
        {"draw","绘制与几何处理","画点线面、编辑、修复、简化","edit","#a55b36",
         {"@point","@line","@polygon","@vertex","repair","simplify","centroid","surface","hull","convex","envelope","boundary","explode"}},
        {"raster","影像处理与转换","格式、像元大小、波段、矢栅互转","grid","#366aa6",
         {"convert","batch","stack","extract","reorder","align","resample","scale","equalize","compare","rasterize","polygonize"}},
        {"spectral","遥感指数与分类","植被、水体、去云、分类","leaf","#447c3d",
         {"ndvi","ndwi","ndbi","savi","quality","formula","pca","kmeans","reclass"}},
        {"terrain","高程与地形","立体地形、坡度、等高线、插值","mountain","#9e6530",
         {"@relief","profile","hillshade","slope","aspect","contours","TRI","TPI","roughness","idw"}},
        {"design","地图设计与交付","图层、标注、图例、出图与打包","palette","#9c5063",
         {"@mapPalette","@style","@layout","@export","@multiExport","@pack","@newMap","@copyMap","@newGroup","@autoGroup","@history","@sample"}}
    };
    return groups;
}

const QVector<TaskPath>& taskPaths() {
    static const QVector<TaskPath> tasks{
        {"near","哪里离车站远","找覆盖区与盲区","pin","#087a69",
         "直线距离能快速筛出盲区。要估算步行路程，还需要连通的路网。",
         {{"farther","用地块边界到车站的最近直线距离筛选。练习地图设 500 米，得到 553 个地块。"},
          {"buffer","想直观看车站周边？对公交站点建立 500 米缓冲区。"},
          {"surface","可选。若只想保留每块地的一个内部代表点，可单独生成。"},
          {"service","选城市道路、公交站和城市地块。练习地图里路程设 500 米、吸附 150 米，可达 149 个地块代表点，不计接驳距离。"}}},
        {"xy","把表格画成点","Excel、CSV 上图","table","#316fa4",
         "一行表示一个位置。准备两列数字坐标，确认数据提供方采用的坐标系。若表里只有地址，需要先取得坐标。",
         {{"@import","选择表格和工作表。X 选经度或东坐标，Y 选纬度或北坐标，指定真实的源坐标系。"},
          {"@style","按类别给点着色，或选择一列文字作为标注。"},
          {"count","已有行政区边界？选择行政区面和新点图层，统计各区数量。"},
          {"@export","导出为 GeoPackage，保留空间位置和属性。"}}},
        {"clip","按边界裁剪","截取道路或影像","crop","#9e6335",
         "先添加边界面和待裁剪的数据。按输入类型选择下方一种做法。只想保留整条道路时，用「按相交关系提取」。",
         {{"clip","道路或地块选做输入，行政区面选做边界。跨界部分会被切开。"},
          {"mask","卫星影像配行政区面，保留面内像元。核实边界以外的无数据值。"},
          {"rclip","没有边界面时，在画布上直接框出矩形范围。"},
          {"select","选择所有碰到边界面的完整要素，保留原有形状。"}}},
        {"route","两地怎么走","最短路与可达范围","route","#1e7b89",
         "需要连通的道路线图层。练习地图中选择「城市道路」。有单行或速度信息时，在路径参数中设置对应字段。",
         {{"route","设好线网与吸附范围后，在地图上依次点起点、途经点和终点，按回车计算。"},
          {"service","想从多个站点出发？选择设施点与路网，给出米数或分钟数查看覆盖路段。"},
          {"@table","检查结果的距离和时间。模型不含实时路况和道路以外的接驳。"}}},
        {"design","做一张打印地图","调色、图例与 PDF","palette","#985775",
         "先在地图中调好可见图层和显示范围。需要多套配色时，先复制地图，在副本中试色。",
         {{"@copyMap","在同一工程中保留一份独立副本，原图不受后续样式调整影响。"},
          {"@mapPalette","选一套地图配色。可以先试灰度预览，或把新配色用在副本上。"},
          {"@style","选中要表达的图层，调整色带、标注内容和字号。底图可降低不透明度。"},
          {"@layout","选择纸张和主题，编辑标题、图例与比例尺，预览后导出 PDF 或图片。"}}},
        {"terrain","看立体地形","高程、坡度与剖面","mountain","#8c702e",
         "用像元值表示海拔的 DEM。练习地图已备好高程数据，普通照片无法提供高度。",
         {{"@relief","选高程波段，确认高度单位，旋转观察山峰与谷地。夸张倍率只影响显示。"},
          {"hillshade","要给平面地图增加阴影？设置太阳方位角和高度角，生成明暗图层。"},
          {"slope","用原始 DEM 计算每个像元的坡度，区分度和百分比。"},
          {"profile","在 DEM 上指定一条线，查看沿途真实海拔变化。"}}},
        {"satellite","找植被和水域","多光谱影像与指数","leaf","#497a42",
         "需要带近红外波段的多光谱数据。练习影像中，红光为波段 1、绿光为 2、近红外为 4。真实影像请查传感器说明。",
         {{"stack","多个单波段文件可先合成。网格不一致时先对齐，已是多波段可跳过。"},
          {"ndvi","选择近红外和红光计算植被指数，高值一般表示植被较密。"},
          {"ndwi","改用绿光与近红外突出水域。阈值需要结合实际影像验证。"},
          {"zonal","以行政区面为分区，统计每个区域的指数均值等指标。"}}},
        {"align","图层对不上","坐标、投影与配准","globe","#6358a0",
         "先查清原始坐标系。缺定义、坐标值需要换算、没有定位信息的图片，分别用不同工具处理。不要猜测坐标系。",
         {{"@info","检查范围、坐标系与分辨率，核实元数据。"},
          {"@assign","只有原始定义丢失或错误时才使用。它不改变坐标值。"},
          {"reproject","矢量数据换成另一个坐标系，换算坐标并生成新图层。"},
          {"rproject","栅格投影转换时同时选择像元大小与重采样方法。"},
          {"georef","扫描图没有位置时，使用已知位置的对应点进行影像配准。"}}},
        {"count","各区有多少个站点？","按位置计数、按字段汇总","table","#15736a",
         "有边界和站点位置，用空间计数。表格里已有区名或编号，可直接按字段统计。",
         {{"count","选择分区面和站点，计算各区内的点数。边界上的站点按所选空间关系处理。"},
          {"summary","按相同区名或编号分组，求和或计数。"},
          {"join","想把站点的其他属性汇总到面上？用空间连接，并核对一对多关系。"},
          {"@style","在结果图层选择数量字段，用由浅到深的分级色彩表现差异。"}}},
        {"convert","换一种影像格式","GeoTIFF、ENVI、批量输出","grid","#396fa4",
         "先决定是换文件格式、换坐标系，还是改变像元大小。转换后核对波段顺序和无数据值。",
         {{"convert","选择一种输出格式。保留空间参考和数值精度时，优先试 GeoTIFF。"},
          {"batch","多张栅格统一转格式，使用新的输出目录，便于核对每一份结果。"},
          {"reorder","只想调整 RGB 顺序？按所需次序输入从 1 开始的波段编号。"},
          {"resample","要改变像元大小，分类图优先选最邻近，连续影像可选双线性。"}}}
    };
    return tasks;
}

namespace {
struct Intent {
    QStringList tests;
    QStringList results;
    QString explanation;
};
const QVector<Intent>& intents() {
    // Terms in one clause are alternatives, all clauses have to match. Strong
    // multi-clause cases come before the ambiguous single-word fallbacks.
    static const QVector<Intent> rules{
        {{"按区出图|批量出图|分区打印|每个区县一页|分幅出图|分区出图|各区单独|分区地图集|一地一图|每个区一张|每个面一页|按区县出图|自动出图"},{"@layout","@mapPalette"},"准备面图层，按 Ctrl+P 点「按区出图」。可按名称自动生成标题，在合订前检查每一页。"},
        {{"排版检查|出图检查|检查排版|灰度试看|检查图例|文字重叠|标注重叠|被截断|图例放不下|图例被挡|检查打印|打印前检查"},{"@layout","@style"},"按 Ctrl+P，点画布下方「排版检查」，可定位溢出与遮挡、查看灰度打印效果。"},
        {{"版式模板|套用模板|保存版式|另存模板|复用版式|复用布局|用上次的版式|mylayout"},{"@layout","@copyMap"},"在「制图 → 版式」借用另一张地图的布局，或另存一份模板。新图沿用自己的文字和数据。"},
        {{"合订|地图集|多页|图册|好几张地图|多张地图","地图|出图|一份|打印|pdf|合订|多页|图册"},{"@layout","@copyMap","@newMap"},"先为每张地图设置版式，再到「制图」选择「合订 PDF」并调整页序。"},
        {{"改一个地名|改地名|挪地名|拖动地名|隐藏地名|手工标注|引线|调整标注位置|调标注|挪动标注"},{"@layout","@style"},"先在图层样式中开启标注。在「制图 → 调标注」拖动地名，双击改字，选中后按 Delete 隐藏。"},
        {{"立体|三维|3d|地形|高程","副图|插图|对照图|放到纸上|放进地图|排版|出图|打印"},{"@layout","@relief"},"先保存立体视角，再到「制图」选择「平面与立体地形对照」。"},
        {{"分组|按类别|按类型|按字段|同一类|分类","求和|合计|平均|汇总|统计|中位数"},{"summary","count","zonal"},"按属性类别汇总数值用分组统计。按行政区边界统计则需要位置关系。"},
        {{"扫描图|扫描件|纸质图|老地图|图片没有坐标|照片配准|扫描地图"},{"georef","@assign","align"},"准备带坐标的参考图或控制点，用影像配准放置扫描图。"},
        {{"去云|云层|云影|云遮挡|剔除云|云掩膜|qa_pixel|去掉云"},{"quality","mask"},"使用同景产品的质量波段标记并排除像元，不会补画云下的地物。"},
        {{"波段|单波段|多光谱","合成|拼到一起|合并|叠成|组合"},{"stack","@style","mosaic"},"不同波段写入一个文件用波段合成。如果只想看彩色图，请在样式中选择 RGB。"},
        {{"地块|小面|区块|相邻的面|多个面|多边形","合并成一个|融为一体|合成一个|合为一个|去掉分界|消除边界"},{"dissolve","union","merge"},"一个图层内消除相邻边界用融合。两层的整体范围用合并覆盖范围。"},
        {{"离车站远|离公交站远|离医院远|离学校远|离站点远|离得太远|不在服务范围|没有覆盖|站点覆盖不到"},{"farther","service","nearest"},"按直线距离查盲区时，输入需要评估的图层、设施和距离。按步行距离请准备路网。"},
        {{"最近的|离我最近|距离最近|最近有多远|哪个最近|最近一家|最近一所|最近一个|最近车站"},{"nearest","nearby","route"},"每个位置只找最近的对象用最近距离。找附近全部对象用查找周边，沿路走请用最短路径。"},
        {{"找不到图层|收拾图层|自动分类图层|自动分组|按数据类型整理"},{"@autoGroup","@newGroup"},"左侧搜索框可按图层或组名筛选。自动整理会按相邻数据类型重新分组。"},
        {{"转成面|转矢量|提取面|转面|像元变成面","栅格|分类|像元|斑块|影像|tif"},{"polygonize","reclass","kmeans"},"先把像元变成整数类别，再按相连区域转面。连续影像建议先分类。"},
        {{"贴图|立体显示|山上铺|叠在地形上|看山峰|旋转地形|鸟瞰图"},{"@relief","hillshade","@layout"},"在「立体地形」选择高程波段，再把当前地图或其他影像作为贴图。"},
        {{"影像|栅格|遥感","对齐|网格不一样|像元大小不同|分辨率不一样|像元错位"},{"align","rproject","georef"},"已有坐标但像元网格不同，请选参考栅格对齐。扫描图需要先配准。"},
        {{"导图|排版|海报|指北针|可编辑矢量图|svg|副图|局部放大|格网线|坐标网|放大图|图廓"},{"@layout","@style"},"到制图页编辑图框和文字。SVG 保留矢量图形，地图地名会转换为轮廓。"},
        {{"每个|各区|各县|各街道|每区|按区|各个|各省|区内|每块|各市|每个区","学校|车站|点|医院|门店|多少|数量|家店|几个|计数|公交"},{"count","join","summary"},"面内有多少个点用按位置计数，按字段相加用分组统计。"},
        {{"每个|各区|各县|分区|每块|各市|统计","平均海拔|像元|ndvi|栅格|平均高程|平均温度|均值"},{"zonal","stats"},"想按地块统计像元，请选择边界面和栅格。"},
        {{"表格|excel|csv|xlsx|经纬度|坐标表|xy","地图|变点|上图|点图|画点|导入|导出点|坐标点|显示|落点"},{"@import","coordinates"},"添加表格后，指定 X、Y 字段和源坐标系。"},
        {{"表|属性","挂|关联|连接|join|合并|拼接"},{"match","join","merge"},"有共同编号用按字段连接，按位置匹配用空间连接。"},
        {{"走路|步行|可达|服务区|覆盖范围|通勤|分钟|骑车","多远|能到|范围|可达|服务|步行|分钟|骑车"},{"service","route","buffer"},"沿道路计算可达范围，需要线网和设施点。"},
        {{"远离|太远|之外|以外|超过|盲区|覆盖不到|不到|去不了","公交|站点|车站|学校|医院|服务|米|盲区"},{"farther","nearest","service"},"从边界量直线距离，或从代表点沿道路计算。"},
        {{"怎么走|怎么去|路线|寻路|最短路|最快|导航|路径规划|抄近道|dijkstra"},{"route","service"},"在道路线图层上设置起点、终点或途经点。"},
        {{"找|有几|多少|有哪些|哪些|查询|筛","附近|周边|周围|以内|范围内|方圆"},{"nearby","buffer","count"},"筛选已有要素用查找周边，画出一个新范围用缓冲区。"},
        {{"周围|画圈|方圆|半径|缓冲|hcq|周边|扩张|向外扩|附近|圈出|划个圈"},{"buffer","nearby","farther"},"画出一定距离的范围，或找出范围内外的要素。"},
        {{"拼|合并|接到一起|镶嵌|拼接","影像|卫星|栅格|tif|照片|图片"},{"mosaic","stack","align"},"左右相邻的影像用镶嵌，不同波段合到一起用波段合成。"},
        {{"同类|内部边|溶解|去掉界线|去掉边界|同名","合并|融合|消除|去掉"},{"dissolve","union","merge"},"按属性合并相邻面，融合可以消除内部边界。"},
        {{"热力图|热点分布|点密度|哪里密集|核密度"},{"density","count"},"用点图层生成密度图，或用分区面统计各区点数。"},
        {{"shp|kml|geojson|gpkg|shapefile|矢量","格式|另存|导出|转成|转换成|转为"},{"@export","@multiExport","reproject"},"选中矢量图层导出，指定文件格式和目标坐标系。"},
        {{"合并|拼接|合在一起"},{"merge","dissolve","mosaic","stack","match"},"要追加要素、消除内部边界、拼接影像，还是连接属性表？"},
        {{"影像|栅格|照片|图片|tif|卫星|遥感","切|裁|保留|截取|掩膜|抠"},{"mask","rclip","clip"},"有边界面用按面裁剪，画矩形用按范围裁剪。"},
        {{"裁掉|去掉县界|切掉|裁剪|切割|只保留|裁切|范围外|剪掉|边界内|截取|抠出"},{"clip","mask","rclip","select"},"道路和地块选矢量裁剪，卫星图和高程选影像裁剪。"},
        {{"伪三维|山体立体|立体|3d|三维|2.5d|高度模型|高程显示|地形模型|旋转山|模拟山"},{"@relief","hillshade","profile"},"高程栅格可旋转观察，山体阴影用于平面地图。"},
        {{"山体阴影|晕渲|山影|阴影地形|明暗地形|hillshade"},{"hillshade","@relief","aspect"},"用高程生成平面明暗效果，或在立体地形中调整光照。"},
        {{"剖面|沿线海拔|起伏曲线|海拔变化|高程曲线"},{"profile","@relief"},"用高程栅格绘制一条剖面线，查看沿线海拔。"},
        {{"等高线|等值线"},{"contours","@relief"},"从高程栅格提取指定间距的等值线。"},
        {{"哪里陡|最陡|陡峭|坡有多陡|倾斜度|坡度|陡不陡"},{"slope","aspect","profile"},"请准备带有真实高程值的 DEM。"},
        {{"高程|海拔|地形|dem|山地|山峰"},{"@relief","profile","contours","hillshade","slope"},"旋转看山体用立体地形，看沿线海拔变化用地形剖面。"},
        {{"绿地|植被|长势|绿化|ndvi|植物|绿色多"},{"ndvi","savi","zonal"},"请准备包含近红外和红光波段的影像。"},
        {{"水域|提取水|河流在哪里|水体|ndwi|有水"},{"ndwi","reclass","polygonize"},"先计算水体指数，再按阈值重分类，必要时转为面。"},
        {{"地块|各个面|每个面|每块","算|面积|周长|长度|多少亩"},{"geometry","@area","calc"},"已有面图层用面积与长度，在地图上手绘用测面积。"},
        {{"多大|几亩|测面积|多少亩|量地|量面积|几公顷|有多大"},{"@area","geometry"},"在地图上勾画，双击完成，可切换亩或公顷。"},
        {{"距离有多远|两点距离|量距离|测距|直线多远|量长度"},{"@distance","nearest"},"沿地图单击测距，双击结束。"},
        {{"图例|出图|打印|出版|导图|排版|制图|指北针|比例尺|地图导出|保存图片|导出图片|pdf|海报"},{"@layout","@style"},"制图页可以编辑图例、比例尺与指北针，输出 PDF 或图片。"},
        {{"美化|好看|整图|主题|底色|背景|暗色|黑白|调色|配色|换个风格"},{"@mapPalette","@style","@layout"},"整图统一配色用主题，只改一个图层用图层样式。"},
        {{"改颜色|改色|标注|注记|调字体|透明|色带|标签|上色|颜色|显示名字"},{"@style","@mapPalette","@layout"},"选中左侧图层设置颜色与文字，再到制图页排版。"},
        {{"图层太多|分组|整理图层|文件夹"},{"@newGroup","@autoGroup","@newMap"},"一张地图内用图层组，独立的制图方案可复制地图。"},
        {{"一图多用|地图副本|另一套配色|复制地图|两套方案|复制一张|复制当前地图"},{"@copyMap","@mapPalette","@newMap"},"复制地图可分别设置样式、视野和布局，外部文件路径可以共用。"},
        {{"多地图|另一张图|新建地图|多个地图|地图切换|再建一张|空白地图"},{"@newMap","@copyMap"},"同一份工程可以包含多张独立的地图。"},
        {{"错位|对不上|偏移|重合不了|没有坐标|缺少投影"},{"@info","@assign","georef","@crs"},"先检查数据原始坐标系，未定位的图片需要配准。"},
        {{"定义投影|指定坐标系|定义坐标系"},{"@assign","@info"},"源定义丢失时才需要指定坐标系。"},
        {{"栅格|影像|遥感|tif","投影|换坐标"},{"rproject","align","@crs"},"栅格投影转换可同时指定像元大小和重采样方法。"},
        {{"矢量|要素|shp","投影|换坐标"},{"reproject","@crs"},"将矢量要素的坐标值换算到另一坐标系。"},
        {{"经纬度|坐标|投影","转|换|定位|度分秒"},{"coordinates","reproject","rproject","@crs"},"单点换算、一整个图层重投影、仅更改地图显示，这三种操作有区别。"},
        {{"envi|tif|栅格|img|遥感","转换|格式|转成|导出|转为|另存|转tif|转envi"},{"convert","batch","rproject"},"单张选格式转换，多个文件选批量转换。"},
        {{"地块有误|修复|自相交|无效几何"},{"repair","simplify"},"修复前建议保留源数据副本。"},
        {{"发给别人|带走|打包|换电脑|分享工程|工程搬家"},{"@pack","@export"},"打包可带上工程和所需数据，分享前核实授权。"}
    };
    return rules;
}
QString compact(const QString& s) {
    static const QRegularExpression gaps("[\\s，。、！？?!：:；;]+");
    return s.left(256).normalized(QString::NormalizationForm_KC).toCaseFolded().remove(gaps);
}
const Intent* intent(const QString& query) {
    const auto q=compact(query);
    for(const auto& rule:intents()){
        bool fits=true;
        for(const auto& clause:rule.tests){
            const auto terms=clause.split('|');
            if(std::none_of(terms.begin(),terms.end(),[&](const QString& word){return q.contains(word);})){
                fits=false;break;
            }
        }
        if(fits)return &rule;
    }
    return nullptr;
}
}
QString intentHint(const QString& q) {
    auto* rule=intent(q);
    return rule?rule->explanation:QString{};
}
QVector<const ToolSpec*> matchingTools(const QString& query) {
    const auto q=query.left(256).simplified();
    const auto* rule=intent(q);
    QVector<QPair<int,const ToolSpec*>> hits;
    for(const auto* list:{&catalog(),&mapCommands()})for(const auto& t:*list){
        int rank=relevance(q,t.name,t.keywords+" "+t.id,t.description);
        const int index=rule?int(rule->results.indexOf(t.id)):-1;
        if(index>=0)rank=std::max(rank,12000-500*index);
        if(rank>=0)hits.append({rank,&t});
    }
    std::stable_sort(hits.begin(),hits.end(),[](const auto& a,const auto& b){return a.first>b.first;});
    QVector<const ToolSpec*> ordered;
    for(auto hit:hits)ordered<<hit.second;
    return ordered;
}
} // namespace mygis
