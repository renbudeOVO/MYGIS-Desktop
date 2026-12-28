#include "ui/catalog.h"
#include "ui/widgets.h"
#include "core/context.h"
#include <QButtonGroup>
#include <QLineEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QPainter>
#include <QKeyEvent>
#include <algorithm>

namespace mygis {
const QVector<ToolSpec>& catalog() {
    using enum Domain;
    static const QVector<ToolSpec> tools{
        {"farther","查找服务盲区","哪些地块离最近的车站超过 500 米？","point",Vector,"最近距离 公交 远离 可达性",
            "按几何边界之间的最短直线距离筛选。站点落在地块内部时距离为 0，这个结果不等同于步行路程。"},
        {"buffer","缓冲区","在点、线、面周围划出指定距离","buffer",Vector,"周边 范围 buffer",
            "每个要素生成一个独立缓冲区。若要去掉重叠部分，可对结果再运行「融合」。负距离仅用于面向内收缩。"},
        {"clip","裁剪矢量","仅保留边界内的部分","crop",Vector,"裁剪 遮罩 clip","将第二图层作为裁剪边界，输出保留第一图层属性。"},
        {"route","最短路径","在道路上找最短距离或最少时间","route",Vector,"路网 交通 寻路 导航 途经点 Dijkstra shortest path 行驶 距离"},
        {"service","路网可达范围","计算几百米或几分钟内能到达的路段","route",Vector,"步行距离 步行范围 时间圈 服务区 覆盖范围 到达 设施 最短路 网络分析 多源 寻路 最近设施 service area isochrone",
            "按多源最短路径截取可达路段，设施也可作为终点。可选评估点或地块面内代表点，比较到最近设施的成本。吸附偏移单独记录，不含点到道路的距离和转弯限制。"},
        {"nearest","最近距离","为每条记录找到最近的要素","target",Vector,"near distance 邻近",
            "增加 near_fid 和 near_m 两列，分别表示最近要素的源编号和最短直线距离（米）。"},
        {"nearby","查找周边要素","找出距离不超过指定米数的要素","point",Vector,"半径 范围 near"},
        {"geometry","面积与长度","给属性表增加面积和长度字段","ruler",Vector,"geometry 面积 测量 周长",
            "使用 WGS 84 椭球。长度以米计，面积以平方米计。面周长包括内环，面积扣除孔洞。"},
        {"calc","字段计算器","用字段和面积、长度生成新列","formula",Vector,"属性计算 表达式 计算字段 人口密度 field calculator",
            "用 [字段名] 引用数值。$area 为椭球面积（平方米），$length 为椭球长度或周长（米）。$x、$y 是单点在原图层坐标系中的坐标。结果随工程保存，可撤销。"},
        {"match","按字段连接表格","按编号把 Excel、CSV 等表格连到地图","table",Vector,"属性连接 连接表 关联 左连接 join xlsx key 编码",
            "为每条要素匹配一行属性。连接表的匹配值必须唯一，空值互不匹配。新的列随工程保存，表格更新后需要重新连接。"},
        {"summary","分组统计","按类别统计合计、平均数和中位数","stats",Vector,"汇总 统计表 导出 CSV 标准差 group summarize",
            "统计数值字段，平均值和总体标准差只使用有效数值。分类字段可选，留空时汇总所有参与记录。"},
        {"intersection","相交分析","取交集并连接双方属性","overlap",Vector,"overlay 叠加 intersection",
            "每对相交要素生成记录，第二图层的字段加 b_ 前缀。边界相接可能生成线或点，可用 GeoPackage 保存混合结果。"},
        {"difference","擦除","从第一图层中扣除重叠部分","overlap",Vector,"erase 差集 difference"},
        {"union","合并覆盖范围","将两个图层融合成一个整体","layers",Vector,"union 汇总",
            "先合并所有几何再消除内部边界。结果存为一个要素，保留来源要素数量。"},
        {"merge","合并矢量图层","追加多个同类图层，保留各自属性","layers",Vector,"merge append 合并图层 拼接 追加",
            "把各个图层的要素按顺序放在一起。同名字段会合并，其他字段保留。每条结果都附有来源图层和原始编号。"},
        {"dissolve","融合","按字段分组，消除组内边界","layers",Vector,"合并 dissolve",
            "不指定字段时融合整个图层。指定字段时，每个不同值生成一个结果。"},
        {"select","按相交关系提取","提取与另一个图层相交的完整要素","select",Vector,"空间选择 相交 筛选"},
        {"within","按包含关系提取","只保留完全位于另一个要素内的对象","select",Vector,"空间选择 包含 within"},
        {"disjoint","提取不相交要素","保留与另一图层没有交集的对象","select",Vector,"空间选择 不相交"},
        {"join","空间连接","按位置匹配，给记录追加字段","table",Vector,"spatial join 属性",
            "每对匹配记录输出一行，保留第一图层的几何。第二图层字段使用 b_ 前缀。"},
        {"count","按位置计数","统计各区域内相交的要素数量","stats",Vector,"点计数 相交 count",
            "同一对象可以与多个区域相交。生成 n_hits 字段，边界相接也会计入。"},
        {"centroid","质心","生成几何重心点","target",Vector,"中心 centroid",
            "凹多边形或有内环的面，其质心可能在面外。需要面内点时，请选择「内部代表点」。"},
        {"surface","内部代表点","为面生成一个位于内部的点","point",Vector,"面内点 point on surface"},
        {"hull","整体凸包","生成包住所有要素的最小凸形","polygon",Vector,"convex hull 凸包"},
        {"convex","逐要素凸包","分别为各个要素计算凸包","polygon",Vector,"convex hull"},
        {"envelope","外包矩形","沿坐标轴取最小外接范围","area",Vector,"包络 矩形 envelope"},
        {"boundary","面转边界","提取面要素的内外边界线","line",Vector,"polygon line 面转线"},
        {"explode","拆分多部件","将多部件拆成独立要素","layers",Vector,"单部件 multipart"},
        {"simplify","简化几何","减少节点并保留单个几何的拓扑","line",Vector,"simplify 抽稀",
            "容差单位为米。相邻面的公共边界可能出现缝隙，不适合直接简化宗地权属数据。"},
        {"repair","修复几何","检查并修正自交等无效几何","check",Vector,"makevalid 拓扑 自交",
            "仅生成修复副本。自交可能被拆成多个部件，必要时请核对面积、边界与要素类型。"},
        {"reproject","矢量坐标转换","转换为另一个坐标参考系","globe",Vector,"投影 CRS EPSG reproject",
            "转换实际坐标，源文件保持不变。若缺少坐标系，请先在图层菜单中指定源坐标系。"},
        {"compare","卷帘对比","滑动查看两幅影像或地图的差异","swap",Raster,"图层对比 变化 卷帘 透明度 对比图 波段 滑块 swipe compare"},
        {"georef","影像配准","点选同名点，把扫描图放到地图上","target",Raster,"地理配准 扫描图 同名点 纠正 控制点 仿射 georeferencing GCP"},
        {"convert","栅格格式转换","GeoTIFF、ENVI、IMG、PNG 等互转","swap",Raster,"转换 格式 ENVI dat hdr tif tiff img png jpg jp2 asc",
            "默认保持原始精度。显示拉伸不会改变分析值。ENVI 的 .hdr 需与数据文件放在一起，PNG 和 JPEG 适合展示。"},
        {"stack","多文件波段合成","把多幅单波段影像合成多波段文件","layers",Raster,"波段叠加 stack 合并 真彩 假彩 ENVI",
            "按列表从上到下合成每个文件的第一波段。要求网格、精度与 NoData 一致。需要查看真彩色时可按红、绿、蓝排序。"},
        {"ndvi","植被指数 NDVI","用近红外和红光计算植被指数","leaf",Raster,"NDVI 植被 指数 遥感",
            "公式为 (近红外 − 红光) / (近红外 + 红光)。先检查产品的缩放系数和偏移量。分母接近零时输出 NoData。"},
        {"formula","栅格计算器","组合波段、阈值判断或自定义公式","formula",Raster,"波段运算 band math 加减乘除 计算器",
            "使用 A、B 表示所选波段。支持 + − * / ^、比较、abs、sqrt、log、exp、min、max、if，例如 if(A>100,1,0)。"},
        {"rclip","按范围裁剪影像","用当前视野或手绘矩形裁剪","crop",Raster,"clip 栅格裁剪 范围",
            "保留与裁剪框相交的原始像元，旋转影像按像元中心判断。需要自选矩形时，先点「地图框选」，在地图上拖动鼠标。"},
        {"mask","按面裁剪影像","沿行政区或地块边界提取像元","polygon",Bridge,"mask 掩膜 按矢量裁剪 遮罩",
            "确保面图层坐标系正确。按像元中心判断是否在面内，保留原图的有效区、像元大小和旋转角。"},
        {"rproject","栅格投影转换","将影像转为指定坐标系","globe",Raster,"投影 坐标 reproject EPSG",
            "重投影会生成新像元网格。分类数据用最近邻或众数，连续影像可用双线性。"},
        {"align","对齐到参考栅格","匹配已有影像的像元、范围和投影","target",Raster,"像元对齐 配准 align",
            "用于两个已配准栅格之间的网格匹配。输出将采用参考图层的范围、分辨率和坐标系。"},
        {"resample","重采样","按目标像元大小调整分辨率","grid",Raster,"分辨率 resample",
            "像元大小采用原始坐标系的单位。经纬度单位是度，需要按米设置时请先投影。"},
        {"mosaic","影像镶嵌","把相邻影像拼成一张图","overlap",Raster,"拼接 mosaic",
            "以首幅的投影和像元大小为基准，后面影像的有效像元覆盖前面。请核对波段顺序，统一类型、单位、定标参数和无效值。"},
        {"extract","提取波段","将指定波段另存为独立影像","layers",Raster,"单波段 拆分 extract"},
        {"reorder","波段重排","按需要自由调整或筛选波段","swap",Raster,"真彩 假彩 波段组合 RGB"},
        {"ndwi","水体指数 NDWI","用绿光与近红外识别水体","leaf",Raster,"水体 指数 NDWI",
            "采用 (绿光 − 近红外) / (绿光 + 近红外)，结果受地表类型、云和阴影影响。"},
        {"ndbi","建筑指数 NDBI","短波红外与近红外的归一化差值","grid",Raster,"NDBI 建成区 指数"},
        {"savi","土壤调节植被指数","降低裸露土壤对植被指数的影响","leaf",Raster,"SAVI",
            "先转换至真实反射率，调整因子 L 为 0.5。"},
        {"scale","波段定标","应用乘数和偏移量，另存为浮点影像","formula",Raster,"scale offset 辐射定标",
            "输出 = 原始像元 × 乘数 + 偏移量。参数请以对应产品的元数据为准。"},
        {"quality","质量波段筛选","用 SCL 或 QA_PIXEL 排除云影等像元","check",Raster,"去云 去阴影 遥感 掩膜 掩码 质量控制 哨兵二号 Sentinel-2 Landsat 8 9 质量标记 无效值",
            "另存多波段浮点影像，未通过筛选的像元记为无数据。SCL 与 QA_PIXEL 采用不同编码，请确认产品与采集日期一致。若质量影像分辨率不同，可以用最近邻对齐。"},
        {"pca","主成分分析 PCA","将多波段信息集中到少数几个分量","layers",Raster,"降维 波段 变换 旋转 统计 ENVI 多光谱 principal component",
            "使用所有选中波段共同有效的像元和样本协方差矩阵。默认用原始数值，勾选标准化后各波段按标准差缩放。结果按解释方差从高到低排列，打开详情查看贡献率和系数。"},
        {"kmeans","非监督分类","用 K-means 对像元按光谱分组","grid",Raster,"分类 聚类 K均值 波段 地物 土地覆盖 遥感 ENVI 无监督",
            "用固定随机种子抽取最多 32768 个有效像元训练，再按最近中心对整幅影像分类。编号从 1 开始，0 为无数据。类别需对照原图判读，不能直接当作地物名称。"},
        {"reclass","重分类","按照数值区间生成类别编号","grid",Raster,"分类 重分类 reclass",
            "从类别 1 开始，等于分界值的像元归入右侧区间。NoData 保持为空。"},
        {"equalize","直方图均衡化","增强单波段显示对比度","stats",Raster,"增强 直方图 equalize",
            "生成 0–255 的增强值，适合显示。定量分析请继续使用原始影像。"},
        {"stats","像元统计与直方图","查看有效数量、均值和数值分布","stats",Raster,"统计 直方图 histogram"},
        {"profile","地形剖面","沿手绘线或已有折线查看高程起伏","mountain",Raster,"profile 高程曲线 地形剖面 纵断面 DEM 爬升"},
        {"hillshade","山体阴影","从 DEM 生成地形明暗图","mountain",Raster,"dem 晕渲 hillshade"},
        {"slope","坡度","计算地表倾斜角，单位为度","mountain",Raster,"dem slope"},
        {"aspect","坡向","从正北起顺时针计算方位角","mountain",Raster,"dem aspect"},
        {"TRI","地形崎岖度","分析邻域内的地形起伏","mountain",Raster,"dem tri"},
        {"TPI","地形位置指数","计算像元与邻域平均高程之差","mountain",Raster,"dem tpi"},
        {"roughness","粗糙度","估计局部最大高程差","mountain",Raster,"dem roughness"},
        {"contours","提取等高线","依据等高距生成矢量线","line",Bridge,"DEM contour"},
        {"zonal","分区统计","按地块统计栅格像元值","stats",Bridge,"zonal 面统计 平均值",
            "按像元中心是否位于面内判断。增加有效像元数、最小、最大、均值和总和。无有效像元时仅计数为 0。"},
        {"sample","采样点提取","把点所在位置的像元值写入属性","point",Bridge,"extract 栅格采样",
            "输入点位于栅格外或无效值区时，结果属性为空。"},
        {"polygonize","栅格转面","沿分类栅格的像元边缘生成图斑","polygon",Bridge,"polygonize 栅格转矢量 提取边界 图斑 分类区域",
            "按整数值提取连通区域，保留类别 value 和像元数 pixels。四邻域按公共边连接，八邻域还包括对角。连续影像请先重分类。"},
        {"idw","反距离加权插值","用测站数据估算周边连续数值","grid",Bridge,"IDW 插值 温度 空间内插 散点 高程 地表",
            "距离越近影响越大。同址观测取均值，像元中心落在测站上时保留观测值。邻点不足处留空。适用于连续量，结果是估计值。"},
        {"density","核密度热力图","查找点位或客流的集中区域","target",Bridge,"核密度 点密度 热点 KDE heatmap 热力图",
            "每个点在半径内平滑分摊到周边，按每平方公里显示点数或权重。零值默认透明。边界外没有观测时，边缘密度可能偏低。"},
        {"rasterize","矢量转栅格","按参考影像网格填充几何和属性","grid",Bridge,"rasterize 栅格化",
            "未选字段时为有要素的像元赋值 1，其余为 NoData。重叠要素的值以后写入者为准。"},
        {"coordinates","坐标换算与定位","经纬度、度分秒与投影坐标互转","target",Workflow,"地理坐标 投影 坐标系 EPSG 定位 经纬度 查找 坐标转换 UTM 高斯"},
        {"batch","批量转换","多个文件一次选好，逐个导出","swap",Workflow,"批处理 格式批量 影像 矢量"}
    };
    return tools;
}
const ToolSpec& spec(const QString& id) {
    for (const auto& t:catalog()) if(t.id==id) return t;
    problem("未找到工具。");
}


// Menu commands are offered for keyword searches but are not analysis operations.
// The prefix keeps e.g. the sample project separate from raster sampling.
const QVector<ToolSpec>& mapCommands() {
    using enum Domain;
    static const QVector<ToolSpec> actions{
        {"@distance","测距","沿图上折线测量地表距离","ruler",Workflow,"测量距离 测量长度 量距离 量长度 直线距离 米 千米 海里 英尺 ruler"},
        {"@area","测面积","勾画边界，查看面积和周长","area",Workflow,"测面 测量面积 量面积 量地 亩 公顷 平方米 周长"},
        {"@import","添加数据","打开本地地图、影像或坐标表格","plus",Workflow,"打开文件 加载 导入表格 导入数据 经纬度坐标表 Excel xlsx ods csv tsv wkt 导入点 xy shp geojson tif gpkg"},
        {"@sample","打开练习地图","在青屿湾试用所有工具","layers",Workflow,"教程 案例 练习数据 示例 演示 青屿湾"},
        {"@find","查找要素与书签","跨图层查找名称，跳转到收藏位置","search",Workflow,"查找地名 定位 搜索要素 书签 查找地块 站名 Ctrl+F"},
        {"@bookmark","收藏当前位置","给当前地图范围添加书签","target",Workflow,"添加书签 位置收藏 Ctrl+D"},
        {"@query","按属性选择","多条件筛选、并入、排除、取交集","search",Workflow,"筛选属性 选择要素 多条件 属性查询 条件选择 选择集 Ctrl+Shift+F"},
        {"@queryLocation","按空间位置选择","相交、包含、距离等条件选择现有要素","select",Workflow,"空间选择 位置选择 按位置选择 空间关系 按距离选择 按图层选择"},
        {"@table","属性表","查看要素字段或图像的像元统计","table",Workflow,"筛选属性 属性查询 按条件选择 查询表 筛选数据 F6"},
        {"@export","导出当前图层","选择字段、格式、坐标系和保存位置","export",Workflow,"导出数据 另存图层 格式转换 矢量转格式 保存选中要素 导出表格 x y csv shp geojson gpkg geopackage kml fgb"},
        {"@multiExport","多个图层存入 GeoPackage","把多份矢量数据集中到同一文件","layers",Workflow,"打包矢量 多图层导出 多个矢量图层存入 gpkg"},
        {"@pack","打包工程与数据","复制工程和所需数据，方便迁移","folder",Workflow,"打包项目 带走工程 分享数据 迁移工程 复制工程"},
        {"@layout","地图排版与输出","制作带图例、比例尺和指北针的地图","print",Workflow,"制图 打印 导出地图 导出图片 地图输出 pdf png geotiff 世界文件 排版"},
        {"@style","图层样式","更改配色、符号、标注或波段显示","edit",Workflow,"改颜色 渲染 配色 分级设色 分类样式 标签 标注 符号化 RGB 拉伸 真彩色"},
        {"@info","图层详情","查看数据来源、范围、字段和坐标系","info",Workflow,"图层信息 元数据 数据源 投影信息 分辨率 坐标系信息"},
        {"@crs","地图显示坐标系","更改地图显示投影，保留原始数据","globe",Workflow,"显示坐标系 地图坐标系 工程坐标系 动态投影 EPSG"},
        {"@assign","指定源坐标系","为坐标数值指定正确的原始定义","globe",Workflow,"定义投影 缺少投影 无坐标系 指定坐标系 prj CRS"},
        {"@encoding","重新选择编码","尝试修正源数据中的文字乱码","swap",Workflow,"乱码 中文编码 文字不对 gbk gb18030 utf-8 shp"},
        {"@point","新建点图层","在地图上画点，填写属性","point",Workflow,"标点 绘制点 新建图层"},
        {"@line","新建线图层","沿地图绘制线条","line",Workflow,"画线 画折线 描边 绘制线 新建图层"},
        {"@polygon","新建面图层","沿范围边界勾画多边形","polygon",Workflow,"画面 画多边形 绘制面 画地块 新建图层"},
        {"@vertex","编辑顶点","移动、添加或移除要素顶点","edit",Workflow,"编辑节点 节点编辑 修改形状 捕捉 吸附"},
        {"@history","分析历史","查看处理参数和操作记录","clock",Workflow,"工具历史 记录 历史记录 处理过程"}
    };
    return actions;
}

int relevance(const QString& query,const QString& title,const QString& keywords,const QString& body) {
    auto normalize=[](const QString& s){return s.normalized(QString::NormalizationForm_KC).toCaseFolded().simplified();};
    const QString q=normalize(query);
    if(q.isEmpty())return 0;
    auto name=normalize(title);
    if(name==q)return 100000;
    const QString tags=normalize(keywords);
    const QString detail=normalize(body);
    int score=name.startsWith(q)?2500:name.contains(q)?2000:0;
    for(const auto& term:q.split(' ')) {
        if(name.contains(term))score+=100;
        else if(tags.contains(term))score+=60;
        else if(detail.contains(term))score+=10;
        else return -1;
    }
    return score;
}
QVector<const ToolSpec*> matchingTools(const QString& query) {
    QVector<QPair<int,const ToolSpec*>> hits;
    for(const auto* list:{&catalog(),&mapCommands()})for(const auto& t:*list) {
        int rank=relevance(query,t.name,t.keywords+" "+t.id,t.description);
        if(rank>=0)hits.append({rank,&t});
    }
    std::stable_sort(hits.begin(),hits.end(),[](const auto& a,const auto& b){return a.first>b.first;});
    QVector<const ToolSpec*> ordered;
    for(auto hit:hits)ordered<<hit.second;
    return ordered;
}

namespace {
class Tile final : public QAbstractButton {
    const ToolSpec& def;
public:
    explicit Tile(const ToolSpec& t):def(t) {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setMinimumHeight(59);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setAccessibleName(def.name);setToolTip(def.name+"\n"+def.description);
        setObjectName("action-"+def.id);
    }
    void keyPressEvent(QKeyEvent* event)override{
        if(event->key()==Qt::Key_Return||event->key()==Qt::Key_Enter)click();
        else QAbstractButton::keyPressEvent(event);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        if (underMouse() || isDown() || hasFocus()) {
            p.setPen(Qt::NoPen);p.setBrush(isDown()?QColor("#deeee9"):QColor("#f0f7f5"));
            p.drawRoundedRect(rect().adjusted(0,1,-1,-1),7,7);
        }
        bool raster=def.domain==Domain::Raster, bridge=def.domain==Domain::Bridge;
        bool special=def.domain==Domain::Workflow;
        auto fg=raster?"#356aab":bridge?"#735ca4":special?"#b26828":"#087869";
        auto bg=raster?"#eaf2fd":bridge?"#f2edfc":special?"#fff2df":"#e1f4ef";
        p.setBrush(QColor(bg));p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRect(8,12,35,35),9,9);
        mygis::icon(def.icon,fg).paint(&p,QRect(15,19,21,21));
        QFont f=font();f.setPixelSize(13);f.setWeight(QFont::DemiBold);p.setFont(f);
        p.setPen(QColor("#1d3943"));
        int w=width()-77;
        p.drawText(QRect(54,9,w,20),Qt::AlignVCenter,p.fontMetrics().elidedText(def.name,Qt::ElideRight,w));
        f.setPixelSize(11);f.setWeight(QFont::Normal);
        p.setPen(QColor("#627782"));p.setFont(f);
        p.drawText(QRect(54,30,w+6,18),Qt::AlignVCenter,p.fontMetrics().elidedText(def.description,Qt::ElideRight,w+6));
        mygis::icon("right","#8ba3ab").paint(&p,QRect(width()-21,22,15,15));
    }
};
}

Toolbox::Toolbox() {
    setObjectName("panel");setMinimumWidth(244);setMaximumWidth(450);
    auto* body=column(this,0,0);
    auto* top=column(nullptr,14,10);
    auto* title=row();
    title->addWidget(text("分析工具","heading"));title->addStretch();
    auto* close=tool("remove",{},"收起工具箱");close->setFixedSize(26,26);
    title->addWidget(close);top->addLayout(title);
    connect(close,&QToolButton::clicked,this,&Toolbox::closePane);
    search=new QLineEdit;search->setPlaceholderText("查找工具，如裁剪、NDVI");search->setObjectName("search");
    search->setClearButtonEnabled(true);search->addAction(icon("search","#66818a"),QLineEdit::LeadingPosition);
    top->addWidget(search);
    auto* segments=row(nullptr,0,4);
    filters=new QButtonGroup(this);
    int idx=0;
    for(auto name:{"常用","矢量","栅格","全部"}) {
        auto* b=button(name,{},"segment");b->setCheckable(true);
        filters->addButton(b,idx++);segments->addWidget(b,1);
    }
    filters->button(0)->setChecked(true);
    top->addLayout(segments);body->addLayout(top);body->addWidget(divider());
    auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* content=panel();cards=column(content,8,1);
    scroll->setWidget(content);body->addWidget(scroll,1);
    connect(filters,&QButtonGroup::idClicked,this,[this,scroll]{
        search->clear();rebuild();scroll->verticalScrollBar()->setValue(0);
    });
    connect(search,&QLineEdit::textChanged,this,[this,scroll]{rebuild();scroll->verticalScrollBar()->setValue(0);});
    connect(search,&QLineEdit::returnPressed,this,[this] {
        for(int i=0;i<cards->count();++i)
            if (auto* b=qobject_cast<QAbstractButton*>(cards->itemAt(i)->widget())) {b->click();break;}
    });
    rebuild();
}
void Toolbox::rebuild() {
    while(auto* item=cards->takeAt(0)) {
        if(item->widget()) {item->widget()->hide();item->widget()->deleteLater();}
        delete item;
    }
    int group=filters->checkedId();
    auto q=search->text().trimmed();
    auto header=[&](QString t){
        auto* label=text(t,"group");label->setContentsMargins(8,7,0,6);cards->addWidget(label);
    };
    int count=0;
    auto entry=[&](const ToolSpec& t) {
        auto* b=new Tile(t);++count;
        connect(b,&QAbstractButton::clicked,this,[this,id=t.id]{emit open(id);});cards->addWidget(b);
    };
    if(!q.isEmpty()) {
        auto found=matchingTools(q);
        if(!found.isEmpty())header(QString("工具与操作   %1").arg(found.size()));
        for(auto* hit:found)entry(*hit);
    }else if(group==0) {
        header("常用分析");
        for(auto id:{"farther","buffer","route","clip","geometry","coordinates"}) entry(spec(id));
        header("遥感与转换");
        for(auto id:{"convert","stack","rclip","ndvi","formula","batch"}) entry(spec(id));
    } else {
        int section=-1;
        for(const auto& t:catalog()) {
            {
                if (group==1 && t.domain==Domain::Raster) continue;
                if (group==2 && t.domain==Domain::Vector) continue;
                if (int(t.domain)!=section) {
                    section=int(t.domain);
                    if (section==0) header("矢量分析");
                    if (section==1) header("遥感与地形");
                    if (section==2) header("矢量和栅格联用");
                    if (section==3) header("工作流程");
                }
            }
            entry(t);
        }
    }
    if (!count) cards->addWidget(text("没有匹配的工具。试试「投影」「距离」或「波段」。","muted",true));
    cards->addStretch();
}
void Toolbox::focusSearch() {search->setFocus();search->selectAll();}
void Toolbox::showGroup(int index) {filters->button(index)->click();}
} // namespace mygis
