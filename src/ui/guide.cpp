#include "ui/dialogs.h"
#include "ui/catalog.h"
#include "ui/tool_finder.h"
#include "ui/widgets.h"
#include "core/context.h"
#include <QDialog>
#include <QListWidget>
#include <QTextBrowser>
#include <QLineEdit>
#include <QScreen>
#include <QApplication>
#include <QTextDocumentFragment>
#include <QSignalBlocker>
#include <algorithm>

namespace mygis {
namespace {
struct Page {
    QString title,html,symbol,action,keywords,contents;
};
QVector<Page> pages() {
    QVector<Page> result;
    auto intro=[&](QString title,QString bodyHtml,QString symbol="book",QString action={},QString keywords={}) {
        auto plain=QTextDocumentFragment::fromHtml(bodyHtml).toPlainText();
        result.append({title,bodyHtml,symbol,action,keywords,plain});
    };
    intro("第一次用地图",R"(
<h2>从青屿湾开始</h2>
<p>启动时看到的城市是虚构练习数据，可以放心操作。请单击左边的公交站图层，再点地图上的一个站点，就能看到名称、线路和客流。</p>
<p>第二张「地形概览」里可以转动山体。想练习出图，从左边的「第一张打印地图」开始。按 Ctrl+K 搜索目标，按 F1 随时查看帮助。</p>
<h3>看得清</h3>
<p>按住左键拖动平移，滚动鼠标缩放。右侧小工具中，最下面的按钮显示整张地图。双击图层名称可以定位到它。</p>
<h3>做自己的地图</h3>
<p>点「添加数据」或拖入多个文件。未经修改的练习地图会自动让位给你的数据。若已编辑过练习地图，请先用「工程 → 新建空白工程」。</p>
<p>左侧从上到下是叠放顺序。点击色块旁的勾控制显示，拖动名称改变顺序。图层双击定位，右键能导出、改名、指定坐标系。</p>
<p>第一次接触 GIS？矢量是带属性的点、线和面。栅格是一张带位置的像元网格，例如卫星影像或高程。坐标系决定它们在地球上的位置。</p>)","layers","@sample","入门 练习地图 示例 打开地图");
    intro("第一张打印地图",R"(
<h2>用青屿湾做一张公交图</h2>
<p>在地图上方点「公交与街区」。若找不到这张图，可从「工程 → 打开练习地图」重新开始。先保存你自己的工程。</p>
<ol>
<li><b>选内容</b>　在左侧展开「交通与地名」，点「公交线路」旁的色块。选一条线路查看它的分布。关闭图例卡后，点左下「样式与标注」可调整线宽与描边。</li>
<li><b>试配色</b>　点地图上方的「配色」，挑一个主题。用「按住看原图」对比调整前后，点「应用到副本」留住原方案。</li>
<li><b>出图</b>　按 Ctrl+P。选「图册」，输入标题「青屿湾公交线路」，在「图例」页取消与主题无关的条目。选 PDF，点「导出并保存布局」。</li>
</ol>
<p>回到地图按 Ctrl+S 保存工程。排版会跟着这张地图一起保存。再次按 Ctrl+P 可以接着改。</p>
<h3>想从自己的需求出发？</h3>
<p>按 Ctrl+K 输入「表格上图」「我想知道哪些地块离车站远」或「图层对不上」。点「按需求」里的图卡可查看建议做法和适用数据。</p>)","print","@layout","第一次出图 入门 打印 排版 练习 公交 报告");
    intro("怎么找合适的工具",R"(
<h2>不必先记住工具名</h2>
<p>右上「工具箱」或 Ctrl+K 打开搜索。试着写下目标，例如「哪里离车站远」「按边界裁剪」「求每个区有多少个点」。建议来自本地词库，可离线使用。搜不到时，试试更短的地物和动作。</p>
<h3>按需求</h3>
<p>选一张任务卡，看顶部需要哪些数据。点击推荐图层可以切换当前图层。若出现多个候选，请核实名称、属性和坐标。打开工具后，再检查输入与选中范围。</p>
<p>每条说明会指出适用场景。例如道路沿边界切开用「裁剪矢量」，整条保留用「按相交关系提取」。按目标挑选，并非每一步都必须执行。</p>
<h3>工具分类与我的常用</h3>
<p>已知道大概方向时按用途浏览。点击工具右侧星号可收藏。「我的常用」保留收藏与最近使用的工具。选中图层后，首页还会推荐适合当前数据的操作。</p>)","search",{},"按需求 工具分类 我的常用 搜索 星标 收藏 Ctrl+K 工具箱 怎么做");
    intro("多地图与图层分组",R"(
<h2>把图层和地图分开管理</h2>
<p><b>同一张图的内容</b>　按 Ctrl 逐个选或 Shift 连选左侧图层，点「分组」把它们放到一起。分组右侧的勾控制整组显示，箭头只折叠列表。可拖动图层或右击移至其他组。把不相邻的图层归在一起时，请留意遮盖顺序。</p>
<p><b>临时只看几个图层</b>　选好图层后右击「只看所选」，或按住 Alt 点勾选框。观察完点「恢复原状」。点图层名旁的色块可查看分类、数量、改变颜色或选择某一类记录。已隐藏的图层请先打开。</p>
<p><b>不同的成果图</b>　点地图标签旁的 + 新建地图。右击标签可以复制整张地图，双击改名，拖动排序。左侧选中图层后右击可以复制到其他地图。用 Ctrl+Tab 切换。</p>
<p>每张地图分别保留可见层、配色、视野、显示坐标系、地形视角和排版。复制后可独立编辑，外部文件的路径仍可共用。用「在另一张地图查看此范围」一次性对照同一位置。</p>
<p>2.1 工程使用新版文件格式。请给 2.0 工程另存新文件，旧版程序无法打开新版工程。换电脑时用「打包工程与数据」，带走整个文件夹。</p>)","maps","@newGroup","图层太多 组 分组 文件夹 分类图例 图层树 仅显示 恢复原状 地图管理 自动整理 副本 多视图 复制地图");
    intro("整图配色与符号",R"(
<h2>让读者先看到重点</h2>
<p>点地图上方「配色」先确定底色、河流、道路和文字的关系。道路与背景颜色太接近时，在角色设置里调整。已有专题分级或固定线路颜色时，勾选「保留分类色」。可先应用到副本。</p>
<p><b>先分主次</b>　例如突出公交时，让建筑和地块退到浅灰，线路用较深的色，站点加浅描边。勾选「灰度预览」，检查去掉颜色后还能否读懂。重要类别可叠加不同形状、虚线或纹理。</p>
<p><b>精调单层</b>　左下「样式与标注」可调整点形、线宽、描边和面填充。数量字段用分级色带，地类、线路等名称用唯一值。分类表能修改图例显示名、颜色和分级上限。</p>
<p><b>复用</b>　点「另存样式」生成 .mystyle 文件。在相同几何类型的图层里「读取样式」。注意检查字段、分类值和波段是否一致。栅格的拉伸和伪彩色只改变显示。</p>)","palette","@mapPalette","美化 主题 配色 地图颜色 调色 样式 样式文件 填充 虚线 图案 黑白打印 颜色无障碍 分类");
    intro("标注与地名微调",R"(
<h2>先批量设定，再逐个微调</h2>
<p><b>整层文字</b>　在左侧选图层，打开「样式与标注 → 标注」并选择标注字段。地名可用浅色光晕与深色文字，线要素可以沿线。数值可加单位、指定小数位数。数字优先级越高，越早参与自动避让。</p>
<p>没看到文字时，请检查字段是否有值、可见比例尺、分组开关和空间是否足够。缩小字号或放大地图。练习工程「公交与街区」中的「片区地名」已配置好。</p>
<h3>只改出图时的一条地名</h3>
<ol><li>在地图按 Ctrl+P，选择排版格式，保持「标注」已勾选。点工具栏「调标注」。</li>
<li>拖动主图里的文字。选中后用方向键微调，按住 Shift 可移动 10 格。双击或右击可改字、颜色、字号和旋转。移动较远时可以显示引线。</li>
<li>选中后按 Delete 暂时隐藏。点画布下方「手工标注」可找回隐藏项、改字或恢复默认。按 Esc 结束操作。Ctrl+Z 可撤销。</li></ol>
<p>这些修改只属于本页主图，属性表和其他地图保持原样。更换标注字段或更新要素后，请检查失效提示。手动放置优先，导出前请留意重叠和越界。</p>)","letter","@style","手工标注 引线 隐藏 找回 文字 避让 地名 排列 拖动 改字 注记 方向键 恢复");
    intro("排版、图例与副图",R"(
<h2>从屏幕地图到纸面</h2>
<p>Ctrl+P 打开排版。选 PDF、排版 PNG 或 SVG，选择纸张、方向和模板。「图册」预留右侧图例，「大图」突出地图，「报告」留出说明，「双图」适合比较。换模板会重排元素，可以撤销。</p>
<h3>改画面和比例</h3>
<p>拖动图框可挪位置，拉边框可改大小。按住 Alt 暂停吸附。点「调整图内范围」后，在主图拖动平移、滚轮缩放，Esc 退出。需要 1∶25000 时在「出图比例」输入 25000。滚轮缩放会改回自由范围。比例按主图中心估算，打印时请选择实际大小。</p>
<h3>编辑图例与文字</h3>
<p>切到「图例」，勾选需要的条目，拖动排序，给条目改名。还可调整列数、字号、背景和透明度。文字放不下时可拉大图例框或精简条目。改变符号本身请回地图打开「样式与标注」。</p>
<p>文本框可添加多段说明。双击元素编辑，按方向键微调，在「元素」页填写位置和尺寸。标注需单独点顶部「调标注」。</p>
<p>色带可在「图例」中展开，两端显示数值。点击预览下方的「排版检查」，查看图例溢出、文字对比度、标注冲突等提示。点「定位」可直接到相应元素修改。灰度试看只影响检查窗口，正式黑白出图请勾选「灰度输出」。</p>
<h3>插入放大图或对照图</h3>
<p>启用「副图」，在「元素」选副图来源。在主图上选中心可局部放大。选另一张地图可以对照同一地区。已保存立体视角时可点「平面与立体地形对照」，主图比例尺只适用于平面部分。</p>)","layout","@layout","图例 改名 版式 纸张 地图排版与输出 注记 文本框 比例尺 指北针 图廓 格网 地图插图 对照图 放大图");
    intro("复用版式模板",R"(
<h2>让下一张地图沿用这套设计</h2>
<p><b>同一个工程</b>　先在第一张地图排好版并点「保存布局」。切到另一张地图，按 Ctrl+P，选择「套用模板」，选第一张地图。先看示意图，选择副图来源，再点「套用到当前地图」。不满意可按 Ctrl+Z。</p>
<p><b>跨工程</b>　在「版式」点「另存模板」，选择保存位置。把 .mylayout 文件带到下个工程，选择「套用模板 → 打开模板文件」。</p>
<p>模板保存纸张、排布、颜色、字体和文本框的位置。数据、地图范围、署名、标注和图例条目均来自当前地图。新文本框为空，双击可填写。若副图来源改变，请重新检查副图标题、图例和出图比例。</p>
<p>想同时保留图层和文字内容，请复制地图或打包工程。模板只用来复用设计。</p>)","layout","@layout","另存版式 套用模板 复用布局 模板文件 mylayout");
    intro("按区出图",R"(
<h2>每个区县、地块或公园单独出一页</h2>
<p>同一张地图里有多个面，可以按面逐页生成 PDF。若要把不同地图原样装订，用「合订 PDF」。</p>
<ol><li>在练习地图「公交与街区」按 Ctrl+P，选「图册」。点击下方「按区出图」，选择「滨水绿地」与名称字段。实际项目可选区县面图层。</li>
<li>勾选要打印的区域，也可先在地图上框选。筛选名称只影响列表显示，点「只选匹配项」才会替换勾选。一次最多 120 页。</li>
<li>每页标题可用 {名称}、{编号} 和 {图名}。编号指源图层记录顺序。空名称按记录编号命名，遇到重名时会辅助标明记录号。</li>
<li>要看清各区细节，选「每页放大至合适比例」。要直观比较面积，选「全册使用同一比例」，同尺寸纸张打印时不要缩放。分母按各页中心估算。</li>
<li>点「逐页预览」检查页序，拖动排序或取消勾选不需要的页。重点查看副标题、说明、地名和比例。确认后导出 PDF。</li></ol>
<p>每页沿用全图配色与图例。区外淡化仅是视觉效果。原布局里的副图、选择高亮、图例计数和手工标注不会带入分区页，原地图保持原样。</p>)","maps","@layout","分区 分幅 图册 专题图册 连续打印 分区地图集 批量出图 按区县出图 索引图层");
    intro("合订 PDF 与输出格式",R"(
<h2>按用途选择文件</h2>
<p><b>打印和报告</b>　用 PDF。栅格和立体插图的精细程度受 DPI 影响。屏幕试印先选低分辨率，再按交付要求提高。实际打印请关闭「适合纸张」等缩放。</p>
<p><b>多张图放到一份 PDF</b>　每张地图先保存自己的布局，当前页可直接修改。Ctrl+P 点「合订 PDF」，勾选地图、调整页序、逐页预览。可以混用横竖方向和不同纸张。保存工程才能下次接着改。</p>
<p><b>进一步美化</b>　用 SVG。矢量保留图形，地图中的地名转成轮廓，标题与图例文字可继续编辑。影像和立体图嵌为图片。若要改地名内容，优先在 MYGIS 排版里改好。</p>
<p><b>发图片</b>　选「排版图片 · PNG」。用于其他 GIS 叠加时，选纯地图 GeoTIFF 或 PNG 加坐标文件，整套一起复制。纯地图仅输出显示效果，若要保留高程值或原波段，用栅格格式转换。</p>)","book","@layout","合订 PDF SVG 图册 多页 地图集 矢量图 交付 图片 输出格式 GeoTIFF 世界文件");
    intro("立体地形与晕渲",R"(
<h2>让地形起伏可见</h2>
<p>打开练习地图，切换到上方「地形概览」，点「立体地形」。自己的数据请选择像元表示高度的栅格和波段。普通照片、分类编号和颜色通道无法直接提供海拔。出现核对提示时，先看数据说明。要把照片铺在山上，请选 DEM 作高程，在「贴图」里选已定位的照片。</p>
<ol><li>核对单位。文件未写明时，根据数据说明指定米、厘米或英尺等。先看 1×，地势平缓再试「推荐」或手动调大夸张。</li>
<li>左键旋转，右键平移，滚轮缩放。移到地形上读高度。可选择等高线、光照和配色，也能把地图或影像铺在地表上。</li>
<li>点「保存视角」后，可按 Ctrl+P 把它作为副图。也可以直接导出 PNG。想在平面地图上显示明暗起伏，点「加入二维晕渲」。</li></ol>
<p>这里是 2.5D 高程表面。屏幕会降采样，夸张和观察角度改变外观。斜视图不能按平面比例尺量测。要分析起伏，请用原始高程栅格生成剖面、坡度或等高线。</p>)","cube","@relief","地形 山体 高程 高度 伪三维 立体视角 贴图 光照 DEM DSM 3D 2.5D 山体阴影");
    intro("练习 · 公交覆盖",R"(
<h2>哪些地块离公交站超过 500 米？</h2>
<p>打开「工程 → 打开练习地图」。在右侧搜索「盲区」。如果工具箱没显示，按 Ctrl+K。</p>
<ol><li>输入选地块面，参考选公交站点，距离填 500 米。</li>
<li>检查两个图层的选择范围。如果要分析整座城市，取消仅处理选中要素的勾选。</li>
<li>点「运行并添加」，橙色部分是新结果。点左侧「样式」可以调整颜色。</li>
<li>按 F6 查看结果属性。用「导出 → 导出当前图层」保存为 GeoPackage。</li></ol>
<h3>怎么理解结果</h3>
<p>在原始练习地图中应得到 553 个地块。计算地块几何到最近站点的最短距离。站点在地块内部时为零。大于阈值的地块才入选。它衡量空间直线距离，无法代表走路时间、道路绕行或服务质量。</p>
<p>想看所有地块的距离，请改用「最近距离」。若关心地块中心，先用「内部代表点」再计算。</p>)","target","farther","公交站 盲区 查找服务盲区 地块");
    intro("测距与测面积",R"(
<h2>公园有多大，绕一圈有多远？</h2>
<p>在练习地图中找到「榆林公园」。点上方「测面」，在绿地的边界依次单击，最后双击或按回车。无需点回起点，程序会自动闭合。</p>
<h3>读懂结果</h3>
<p>结果框同时显示面积和周长。下拉可切换平方米、公顷、亩和平方千米。点「复制」可粘贴到报告，「存为图层」会把边界和数值一起留在当前工程。</p>
<p>只想量一段路？点「测距」，沿路依次选点。右键可退回一步，Esc 退出。结果采用 WGS 84 椭球上的分段距离，不含山坡高差。缺少坐标系时只能显示原图层单位。</p>
<p>已有面或线数据时，用「面积与长度」能一次给整层计算数值，避免手工描绘误差。</p>)","area","@area","量地 量长度 面积测量 周长 公顷 测量距离");
    intro("练习 · 最短路径",R"(
<h2>沿路从一岸到另一岸</h2>
<ol><li>请先打开练习地图。把「城市道路」选作道路图层，使用「路程最短」。练习地图的路口已经有共同节点，无需勾选「连接同层交叉口」。</li>
<li>点「到地图选起终点」。在江北一条白色道路上单击，再点江南的道路。想绕经某地，可在点终点之前按住 Shift 单击途经点。</li>
<li>看地图上的路径，点「历史」核对路程。改用「时间最少」时，核对速度字段、单位和缺省速度。</li></ol>
<h3>遇到绕路或不连通</h3>
<p>检查点有没有落在平行道路上、单行码含义是否正确，以及路口有没有共用节点。只有确认同层相交即可通行时才启用交叉口连接，有高架或隧道时需核对层级。</p>
<p>计算基于道路线上吸附后的位置，以 Dijkstra 算法求各段路径。选点到路网的距离未计入，不处理转弯禁令、实时交通和实际通行许可。仅供分析练习。</p>)","route","route","路网 途经点 Dijkstra 寻路 时间最少 导航");
    intro("练习 · 路网可达范围",R"(
<h2>从小区沿路走 500 米能到站吗？</h2>
<ol><li>在练习地图选「城市道路」和「公交站点」。行进方向选「前往最近设施」。评估图层选「城市地块」，每个面取一个内部代表点。</li>
<li>路径目标用路程最短，上限 500 米，吸附半径 150 米。使用全部道路和站点，路口连接保持默认。点击「计算可达范围」。</li>
<li>原图中 34 个站点均成功吸附。810 个地块代表点中，149 个在限额内。选中「面内点」结果，按 F6 查看每个点的最近设施、路长和吸附偏移。</li></ol>
<p>道路上由绿至橙表示每段远端的最小成本逐渐增加。代表点绿色为范围内，橙色为超出范围，灰色需查看具体状态。没有连通路径和无法吸附会单独标记。</p>
<h3>为什么结果和直线距离不同？</h3>
<p>服务盲区工具按地块到车站的最近直线距离判断。路网分析从代表点吸附到道路后再沿路计算，不含道路以外的接驳。应优先使用真实入口点，留意河流与路网断点。按时间计算时要核对正反方向的速度字段和缺省值。</p>)","route","service","步行范围 服务区 路网分析 最近设施");
    intro("经纬度和投影互转",R"(
<h2>把一个经纬度转换成米</h2>
<p>按 Ctrl+G。来源选 WGS 84 地理坐标系（EPSG:4326）。在经度 / X 处填 114.25，纬度 / Y 处填 30.5。点击「按位置选 WGS 84 / UTM」并换算。此处在北半球 50 带，可用「反向换算」核对原值。</p>
<p>坐标可以是十进制度或度分秒。经度在前、纬度在后。投影坐标按东向 X 和北向 Y 输入。部分测量表把北坐标记作 X，请先核对字段。</p>
<p>点「定位并标点」可添加一个点。在坐标系搜索框可输入 EPSG 数字，或组合关键词「CGCS2000 三度带 114」。请确认中央经线、带宽、带号是否写入横坐标。</p>
<h3>一整批坐标怎么办？</h3>
<p>把表格添加为点图层，再用「矢量坐标转换」。导出 CSV 时带上点坐标列。对影像使用「栅格投影转换」。只有地图显示需要改变时，点主窗口右下角的坐标系。</p>)","target","coordinates","坐标转换 定位 度分秒 高斯 UTM 坐标系");
    intro("从 Excel 或 CSV 上图",R"(
<h2>把表格里的地址或编号用起来</h2>
<p><b>有坐标</b>　点「添加数据」，打开 CSV、TSV、XLSX 或 ODS。检查工作表、表头、分隔符与编码。经纬度选 X 和 Y 两列，已有线面文本可选 WKT。</p>
<p>选择坐标数值实际使用的源坐标系。预览里检查行数、前导零和异常值，导入后按 F6 查看。若地图落在错误地区，先检查经纬度顺序和度与米的区别。</p>
<p><b>只有编号</b>　导入时选「用作连接表」，在左侧选择已有地图图层，搜索「按字段连接表格」。双方所用的编号列需一致，连接表中编号需唯一。只有文字地址时需先取得坐标或共同编号。</p>
<h3>批量算数</h3>
<p>「字段计算器」可用 [字段名] 和 $area、$length 写公式，先预览再添加。按分类求总和、平均数或中位数时可用「分组统计」。</p>)","table","@import","坐标表 导入表格 导入点 读取 csv wkt xlsx 属性连接");
    intro("练习 · 多条件选择",R"(
<h2>找出客流大又能换乘的站点</h2>
<ol><li>在原始练习地图中选中「公交站点」。按 Ctrl+Shift+F，或点「编辑 → 按属性选择」。</li>
<li>第一行选「日客流」「大于」，填写 1700。点「添加条件」，第二行选「换乘」「等于」，填写「是」。组合方式选「全部满足」。</li>
<li>在整个图层中「预览匹配」应看到 2 个站点。选「替换当前选择」，点击「应用选择」。按 Ctrl+J 定位，或 Ctrl+E 仅导出这两个站。</li></ol>
<h3>再看周围的地块</h3>
<p>改选「城市地块」图层。点「编辑 → 按空间位置选择」，参照图层选「公交站点」，勾选仅用已选中的两条。关系选「到最近参照要素的距离不超过」，设为 500 米。</p>
<p>用加入、减去或交集组合多次查询。上面的预览会把符合条件的条数和最终的选择分开显示。选择只影响高亮，不会删除未选中的行。</p>)","select","@query","多条件 筛选 查询 取交集 属性选择 空间选择");
    intro("练习 · 影像和 NDVI",R"(
<h2>从多波段影像到植被指数</h2>
<p>在「公交与街区」展开「地形与影像」，右击多光谱影像选择「只看所选」。打开「样式与标注」选择 RGB，调整波段和对比度。练习影像四个波段依次为红、绿、蓝、近红外。</p>
<ol><li>搜索 NDVI，输入和参考都选多光谱影像。</li>
<li>将 A 设为近红外第 4 波段，B 设为红光第 1 波段，运行并选择新的文件名。</li>
<li>按 F6 查看像元统计。用「按面裁剪影像」提取一个区域，或「分区统计」求每个地块的平均值。</li></ol>
<p>NDVI 计算 (近红外 − 红光) / (近红外 + 红光)。分母为零或参与计算的像元无效时输出无数据。不同卫星的编号和定标参数各不相同，要核对产品说明。两个文件有像元错位时先用「对齐到参考栅格」。</p>
<p>彩色合成只改变显示。要把多份单波段文件写成一份多波段文件，请用「多文件波段合成」，拖动调整顺序再预览。</p>)","image","ndvi","植被指数 波段组合");
    intro("影像转换和地形",R"(
<h2>ENVI、GeoTIFF 与地形分析</h2>
<p>ENVI 数据请把 .hdr 和同名像元文件放在一起，打开任意一个。输出 ENVI 时请保留成套文件。BSQ 按波段、BIL 按行、BIP 按像元排列。</p>
<p>用「栅格格式转换」选择输出类型。要保留数值用于后续分析，建议选择 GeoTIFF 和原数据类型。PNG、JPEG 常做展示用，转为 8 位可能不可逆。多个文件可用「批量转换」。</p>
<h3>高程 DEM</h3>
<p>在左侧找到高程 DEM，按住 Alt 点击它的勾选框，完成后点「恢复原状」。在工具箱搜索「山体阴影」，运行后调低图层不透明度，也可以提取等高线。</p>
<p>先核对高程单位，尽量使用适合当地的米制投影。高程连续数据重采样可用双线性，土地类别等离散数据请用最近邻。</p>)","layers","convert","ENVI 栅格转换 hdr dat BSQ BIL BIP");
    intro("练习 · 高程剖面",R"(
<h2>沿一条线看地势变化</h2>
<ol><li>打开「地形剖面」，选择「高程 DEM」。在图上从山坡到河岸依次单击，按回车或双击结束。</li>
<li>把鼠标放到下方曲线上，对照地图查看对应位置。调整采样间距或插值方式后再点「生成剖面」。已有线要素也可以直接用作剖面线。</li>
<li>导出 CSV 用于后续统计，或点「采样点添加到地图」把里程和高程带回工程。</li></ol>
<p>间距以米计。连续高程可用双线性插值，最近邻直接读取所在像元。间距远小于原始像元大小不会提高数据精度。缺值会让曲线断开。</p>
<p>有了测站点及数值，也可用「反距离加权插值」估算周边地表。「核密度热力图」用于观察点的聚集程度，适合看站点或客流的空间分布。</p>)","mountain","profile","剖面 地形 高程 断面 采样 DEM");
    intro("影像配准和对齐",R"(
<h2>地图、扫描图和不重合的像元</h2>
<p><b>扫描图没有位置</b>　先打开一份带坐标的参考地图，然后用「影像配准」选择扫描图。左侧点图上的清晰地物，右侧点实际位置，也可以填写目标地图坐标。</p>
<p>至少布设三对不共线的控制点，尽量覆盖四角和中间。另选若干独立检查点，不让它们参与拟合。控制点刚好三对时残差接近零也可能有较大位置误差。核对独立误差和边缘后再用成果。</p>
<p><b>两幅影像都有位置</b>　若网格不同，用「对齐到参考栅格」统一像元大小、起点和范围。类别编码及质量标记用最近邻。</p>
<p><b>检查差异</b>　打开「卷帘对比」，选择前后两个图层，横向、纵向拖动分隔线或调整透明度。检查控制点之外的固定地物。</p>)","target","georef","纠正 配准 控制点 GCP 影像对齐");
    intro("去云和影像分类",R"(
<h2>让云和无效像元避开统计</h2>
<p>先确认产品日期、波段含义和定标参数。打开「质量波段筛选」，主影像使用光谱波段，质量图层选同景的 Sentinel-2 SCL 或 Landsat 8/9 Collection 2 QA_PIXEL，核对保留类别或屏蔽位。</p>
<p>质量图层像元较大时可勾选最近邻对齐。有明确的乘数和偏移时可直接定标。已经换算到反射率的结果做指数时使用乘数 1、偏移 0，避免重复定标。</p>
<h3>从光谱分组到图斑</h3>
<p>打开「非监督分类」，选择需要的波段并设置类别数。在「详情」核对各类中心，与原图卷帘比较。聚类编号没有固定地物含义。若想统计连片区域，再用「栅格转面」。</p>
<p>「主成分分析 PCA」可查看不同组合解释的方差，帮助挑选分量。亮度和地物类型仍需结合原始影像判读。</p>)","image","quality","去云 遥感 质量 SCL QA_PIXEL kmeans PCA 掩膜");
    intro("坐标系与文字乱码",R"(
<h2>地图叠不上的时候</h2>
<p>先检查「图层详情」中的范围、大小和源坐标系。表格能识别经度 / 纬度、X / Y 或 WKT 列。无坐标系的资料需要查清原始定义。</p>
<p><b>指定源坐标系</b> 为已有数值补上含义。适合缺少 .prj 但知道真实坐标系的情况。</p>
<p><b>显示坐标系</b> 在窗口右下角切换，只改变地图显示。需要转换实际坐标时请使用「矢量坐标转换」或「栅格投影转换」。</p>
<p>没有地理定位的普通照片，单靠指定坐标系无法变成地理数据。请先进行配准。网络底图若使用加密偏移坐标也不能直接与常规地理数据混用。</p>
<h3>文字不对</h3>
<p>SHP 需要 .shp、.shx、.dbf 等配套文件。请保留 .cpg 和 .prj。若出现乱码，右键未编辑的图层，选择「重新选择编码」，试用 UTF-8 或 GB18030。</p>)","globe");
    intro("编辑、保存和迁移",R"(
<h2>从选中一行到保存工程</h2>
<p>F6 打开属性表。选择字段和条件，点击「选择结果」同步到地图。单击表格行或框选地图也能联动，Ctrl+J 定位选中要素。双击可编辑的单元格后回车确认，清空表示空值。</p>
<p>双击边线可插入顶点，右击顶点可以移除它。通过「编辑」新建点、线、面图层或向当前图层追加。双击结束线面绘制，按右键退回一个节点。操作顶点前，先选一个要素并进入「编辑顶点」。Ctrl+Z 撤销。</p>
<h3>分别保存什么</h3>
<p><b>Ctrl+S 保存工程</b> 保存地图范围、样式和分析记录。绘制、编辑和分析得到的矢量副本随工程保存。其余数据常以路径引用。迁移时建议使用「工程 → 打包工程与数据」并复制整个输出目录。旧版 TXT 工程使用「打开工程」导入。</p>
<p><b>Ctrl+E 导出图层</b> 可交给其他 GIS 打开。原始数据保持不变。<b>Ctrl+P 地图排版</b> 可输出带图例的报告图或已渲染的带坐标地图。</p>
<p>工程修改后会尝试在本机保存恢复副本。若意外退出，下次直接启动软件可从提示恢复。日常请及时手动保存。</p>)","save","@pack","编辑顶点 撤销 迁移工程");
    intro("导出、打包和制图",R"(
<h2>发哪种文件给别人？</h2>
<p><b>还要继续做分析</b>　用 Ctrl+E 导出图层。矢量建议先试 GeoPackage，可选择字段、改列名、转换坐标或仅导出选中记录。要发多层，用「导出 → 多个矢量图层存入 GeoPackage」，每层会保留自己的坐标系。</p>
<p><b>给表格软件</b>　点图层可把 X、Y 写成两列。线或面用 WKT。再次导入 MYGIS 时把同名 .csvt 和 .prj 一起带上，便于识别文本编号和坐标系。在表格软件中请将长编号、前导零按文本导入。</p>
<p><b>给其他地图软件</b>　GeoJSON 和 KML 会转换至 WGS 84 经纬度。KML 扩展字段采用文本。SHP 的列名、精度和字段类型有限制，转出后检查提示，并携带同名配套文件。</p>
<p><b>连同配色和视野</b>　用「工程 → 打包工程与数据」输出新目录。检查隐藏图层、历史、书签和敏感字段，整份文件夹一起复制。只需成果图时按 Ctrl+P，输出 PDF、PNG 或带坐标的渲染图。</p>)","export","@export","导出CSV 导出图层 打包工程 分享地图 输出 PDF SHP GeoPackage GeoJSON KML 制图");
    intro("常用快捷键",R"(
<h2>常用快捷键</h2>
<p>Ctrl+I　添加数据　　　 Ctrl+O　打开工程</p>
<p>Ctrl+N　新建工程　　　 Ctrl+S　保存工程</p>
<p>Ctrl+Shift+S　另存工程　Ctrl+E　导出图层</p>
<p>Ctrl+P　地图排版　　　 Ctrl+K　搜索工具与需求</p>
<p>Ctrl+Tab　下一张地图　 Ctrl+Shift+Tab　上一张地图</p>
<p>Alt + 单击图层勾选框　只看所选或恢复</p>
<p>F6　属性表或像元统计　F2　重命名图层</p>
<p>Ctrl+Z　撤销　　　　　Ctrl+Y　重做</p>
<p>Ctrl+J　定位到选择　　 Ctrl+Shift+A　清空选择</p>
<p>按住空格拖动平移　　 Esc　退出编辑或测量</p>
<p>右键撤回节点　　　　 双击或回车结束绘制</p>
<p>Ctrl+G　坐标换算　　　 Ctrl+F　查找要素与书签</p>
<p>Ctrl+D　收藏当前位置　 Alt+← / →　切换视图</p>
<p>F1　打开本帮助</p>)","help");
    intro("关于 MYGIS",QString(R"(
<h2>MYGIS 2.1</h2>
<p>从一份大学 GIS 课程设计出发，保留最初想解决的公交可达性问题，也让第一次接触空间数据的人能画图、计算和输出结果。</p>
<p>版本 %1　·　Qt %2　·　GDAL %3</p>
<p>本地运行，不需要注册账号。练习数据由程序生成，地名和测量值仅供学习。请依据数据精度核实分析结果。</p>
<p>随软件提供的第三方组件及许可说明见发行包中的 notices 目录。</p>)")
          .arg(QApplication::applicationVersion(),qVersion(),gdalVersion()),"info");
    QHash<QString,QString> groups;
    for(const auto& group:toolCategories())for(const auto& id:group.tools)groups.insert(id,group.label);
    for(const auto* set:{&catalog(),&mapCommands()})for(const auto& t:*set) {
        QString article="<h2>"+t.name.toHtmlEscaped()+"</h2><p>"+t.description.toHtmlEscaped()+"</p>";
        if(!t.note.isEmpty())article+="<p>"+t.note.toHtmlEscaped()+"</p>";
        article+="<h3>在哪里找到它</h3><p>按 Ctrl+K 搜索「"+t.name.toHtmlEscaped()+"」，或在「工具分类」下展开「"+groups.value(t.id).toHtmlEscaped()+"」。</p>";
        for(const auto& path:taskPaths())for(const auto& step:path.steps)if(step.id==t.id){
            article+="<p><b>"+path.title.toHtmlEscaped()+"</b>　"+step.instruction.toHtmlEscaped()+"</p>";
        }
        intro(t.name,article,t.icon,t.id,t.keywords+" "+t.id);
    }
    return result;
}
}

QString guide(QWidget* host,const QString& topic) {
    QDialog dialog(host);dialog.setObjectName("mygisGuide");dialog.setWindowTitle("MYGIS 帮助");
    dialog.resize(qMin(912,dialog.screen()->availableGeometry().width()-68),
                  qMin(670,dialog.screen()->availableGeometry().height()-64));
    auto* body=column(&dialog,18,13);
    auto* heading=row();
    heading->addWidget(text("开始使用 MYGIS","title"));heading->addStretch();
    auto* find=new QLineEdit;find->setClearButtonEnabled(true);
    find->setObjectName("guideQuery");find->setMinimumWidth(285);
    find->setPlaceholderText("搜索教程或工具，试试「最短路径」");
    find->addAction(icon("search"),QLineEdit::LeadingPosition);heading->addWidget(find);body->addLayout(heading);
    auto* split=row(nullptr,0,14);body->addLayout(split,1);
    auto* menu=new QListWidget;menu->setFixedWidth(214);menu->setSpacing(2);split->addWidget(menu);
    menu->setObjectName("guidePages");menu->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* article=new QTextBrowser;article->setOpenExternalLinks(false);article->setOpenLinks(false);
    article->setStyleSheet("QTextBrowser{background:#ffffff;border:1px solid #d9e5e5;border-radius:8px;padding:12px 18px;}");
    split->addWidget(article,1);
    auto* footer=row();
    auto* count=text({},"muted");footer->addWidget(count);footer->addStretch();
    auto* close=button(topic.isEmpty()?"回到地图":"回到操作");
    auto* open=button({}, "right","primary");
    for(auto* b:{close,open}){b->setAutoDefault(false);footer->addWidget(b);}
    body->addLayout(footer);

    const auto all=pages();
    QString action;
    QHash<QString,QString> names;
    for(auto* t:matchingTools({}))names.insert(t->id,t->name);
    auto show=[&](QListWidgetItem* item) {
        action.clear();open->hide();
        if(!item){
            article->setHtml("<h3>没有找到相关内容</h3><p>试试「投影」「去云」「测面积」，或清除关键词查看全部教程。</p>");
            return;
        }
        const auto& page=all[item->data(Qt::UserRole).toInt()];
        article->setHtml("<style>body{color:#2e484d}h2{color:#126e64;font-size:19px}h3{font-size:15px;color:#193940}p,li{font-size:14px;line-height:157%;margin:11px 0}</style>"+page.html);
        action=page.action;
        if(topic.isEmpty()&&names.contains(action)){
            QString name=names[action];
            open->setText(name.startsWith("打开")?name:"打开"+name);open->show();
        }
    };
    auto search=[&](const QString& key) {
        QVector<QPair<int,int>> order;
        for(int i=0;i<all.size();++i){
            const auto& page=all.at(i);
            int rank=relevance(key,page.title,page.keywords,page.contents);
            if(rank>=0)order.append({rank,i});
        }
        std::stable_sort(order.begin(),order.end(),[](const auto& a,const auto& b){return a.first>b.first;});
        QSignalBlocker block(menu);menu->clear();
        for(auto [rank,i]:order){
            const auto& page=all[i];
            auto* item=new QListWidgetItem(icon(page.symbol,"#157a70"),page.title,menu);
            item->setSizeHint({100,34});item->setToolTip(page.title);item->setData(Qt::UserRole,i);
        }
        count->setText(key.trimmed().isEmpty()?"F1 打开帮助　·　Ctrl+K 快速找工具":QString("找到 %1 个条目").arg(order.size()));
        if(menu->count()>0)menu->setCurrentRow(0);
        menu->scrollToTop();show(menu->currentItem());
    };
    QObject::connect(menu,&QListWidget::currentItemChanged,&dialog,show);
    QObject::connect(find,&QLineEdit::textChanged,&dialog,search);
    QObject::connect(find,&QLineEdit::returnPressed,&dialog,[&]{if(menu->count())menu->setFocus();});
    QObject::connect(close,&QPushButton::clicked,&dialog,&QDialog::reject);
    QObject::connect(open,&QPushButton::clicked,&dialog,&QDialog::accept);
    QObject::connect(menu,&QListWidget::itemActivated,&dialog,[&]{if(open->isVisible())dialog.accept();});
    search({});
    if(!topic.isEmpty()){
        for(int i=0;i<menu->count();++i){
            auto* item=menu->item(i);
            if(all[item->data(Qt::UserRole).toInt()].title==topic){menu->setCurrentRow(i);menu->scrollToItem(item);break;}
        }
    }
    find->setFocus();
    return dialog.exec()==QDialog::Accepted?action:QString{};
}
QToolButton* contextHelp(QWidget* dialog,std::function<QString()> topic){
    auto* open=tool("help",{},"查看当前操作的离线帮助  F1");
    open->setObjectName("contextHelp");open->setShortcut(QKeySequence(Qt::Key_F1));
    QObject::connect(open,&QToolButton::clicked,dialog,[dialog,topic=std::move(topic)]{guide(dialog,topic());});
    return open;
}
QToolButton* contextHelp(QWidget* dialog,const QString& topic){
    return contextHelp(dialog,[topic]{return topic;});
}
} // namespace mygis
