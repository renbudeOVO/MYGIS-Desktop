#include "ui/dialogs.h"
#include "ui/catalog.h"
#include "ui/widgets.h"
#include "core/context.h"
#include <QDialog>
#include <QListWidget>
#include <QTextBrowser>
#include <QLineEdit>
#include <QScreen>
#include <QApplication>
#include <QDir>
#include <QDesktopServices>
#include <QUrl>

namespace mygis {
void guide(QWidget* host) {
    QDialog dialog(host);dialog.setWindowTitle("MYGIS 帮助");
    dialog.resize(qMin(885,dialog.screen()->availableGeometry().width()-75),
                  qMin(646,dialog.screen()->availableGeometry().height()-85));
    auto* body=column(&dialog,18,13);
    auto* heading=row();
    heading->addWidget(text("开始使用 MYGIS","title"));heading->addStretch();
    auto* find=new QLineEdit;find->setClearButtonEnabled(true);find->setPlaceholderText("搜索教程或工具");
    find->addAction(icon("search"),QLineEdit::LeadingPosition);heading->addWidget(find);body->addLayout(heading);
    auto* split=row(nullptr,0,12);body->addLayout(split,1);
    auto* menu=new QListWidget;menu->setFixedWidth(195);menu->setSpacing(2);split->addWidget(menu);
    auto* article=new QTextBrowser;article->setOpenExternalLinks(false);article->setOpenLinks(false);
    article->setStyleSheet("QTextBrowser{background:#ffffff;border:1px solid #d9e5e5;border-radius:8px;padding:12px 18px;}");
    split->addWidget(article,1);
    auto intro=[&](QString title,QString bodyHtml,QString symbol="book") {
        auto* item=new QListWidgetItem(icon(symbol,"#157a70"),title,menu);item->setSizeHint({100,35});
        item->setData(Qt::UserRole,bodyHtml);
    };
    intro("第一次用地图",R"(
<h2>从青屿湾开始</h2>
<p>启动时看到的城市是虚构练习数据，可以放心操作。请单击左边的公交站图层，再点地图上的一个站点，就能看到名称、线路和客流。</p>
<h3>看得清</h3>
<p>按住左键拖动平移，滚动鼠标缩放。右侧小工具中，最下面的按钮显示整张地图。双击图层名称可以定位到它。</p>
<h3>做自己的地图</h3>
<p>点「添加数据」或拖入多个文件。未经修改的练习地图会自动让位给你的数据。若已编辑过练习地图，请先用「工程 → 新建空白工程」。</p>
<p>左侧从上到下是叠放顺序。点击色块旁的勾控制显示，拖动名称改变顺序。图层双击定位，右键能导出、改名、指定坐标系。</p>
<p>第一次接触 GIS？矢量是带属性的点、线和面。栅格是一张带位置的像元网格，例如卫星影像或高程。坐标系决定它们在地球上的位置。</p>)","layers");
    intro("练习 · 公交覆盖",R"(
<h2>哪些地块离公交站超过 500 米？</h2>
<p>打开「工程 → 打开练习地图」。在右侧搜索「盲区」。如果工具箱没显示，按 Ctrl+K。</p>
<ol><li>输入选地块面，参考选公交站点，距离填 500 米。</li>
<li>检查有无勾选「仅使用已选要素」。如果要分析整座城市，取消该项。</li>
<li>点「运行并添加」，橙色部分是新结果。点左侧「样式」可以调整颜色。</li>
<li>按 F6 查看结果属性。用「导出 → 导出当前图层」保存为 GeoPackage。</li></ol>
<h3>怎么理解结果</h3>
<p>计算地块几何到最近站点的最短距离。站点在地块内部时为零。大于阈值的地块才入选。它衡量空间直线距离，无法代表走路时间、道路绕行或服务质量。</p>
<p>想看所有地块的距离，请改用「最近距离」。若关心地块中心，先用「内部代表点」再计算。</p>)","target");
    intro("练习 · 影像和 NDVI",R"(
<h2>从多波段影像到植被指数</h2>
<p>练习地图最下方有一幅多光谱图。右击它并选择「仅显示当前图层」。打开「样式」选择 RGB，调整波段和对比度。练习影像四个波段依次为红、绿、蓝、近红外。</p>
<ol><li>搜索 NDVI，输入和参考都选多光谱影像。</li>
<li>将 A 设为近红外第 4 波段，B 设为红光第 1 波段，运行并选择新的文件名。</li>
<li>按 F6 查看像元统计。用「按面裁剪影像」提取一个区域，或「分区统计」求每个地块的平均值。</li></ol>
<p>NDVI 计算 (近红外 − 红光) / (近红外 + 红光)。分母为零或参与计算的像元无效时输出无数据。不同卫星的编号和定标参数各不相同，要核对产品说明。两个文件有像元错位时先用「对齐到参考栅格」。</p>
<p>彩色合成只改变显示。要把多份单波段文件写成一份多波段文件，请用「多文件波段合成」，拖动调整顺序再预览。</p>)","image");
    intro("影像转换和地形",R"(
<h2>ENVI、GeoTIFF 与地形分析</h2>
<p>ENVI 数据请把 .hdr 和同名像元文件放在一起，打开任意一个。输出 ENVI 时请保留成套文件。BSQ 按波段、BIL 按行、BIP 按像元排列。</p>
<p>用「栅格格式转换」选择输出类型。要保留数值用于后续分析，建议选择 GeoTIFF 和原数据类型。PNG、JPEG 常做展示用，转为 8 位可能不可逆。多个文件可用「批量转换」。</p>
<h3>高程 DEM</h3>
<p>右击练习地图中的高程数据选择「仅显示当前图层」。在工具箱搜索「山体阴影」，运行后调低图层不透明度，也可以提取等高线。</p>
<p>请使用水平坐标和高程单位都为米的投影 DEM。高程连续数据重采样可用双线性，土地类别等离散数据请用最近邻。</p>)","layers");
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
<p>通过「编辑」新建点、线、面图层或向当前图层追加。双击结束线面绘制，按右键退回一个节点。移动顶点前，先选一个要素。Ctrl+Z 撤销。</p>
<h3>分别保存什么</h3>
<p><b>Ctrl+S 保存工程</b> 保存地图范围、样式和分析记录。绘制、编辑和分析得到的矢量副本随工程保存。其余数据常以路径引用。迁移时把 .mygis 和源文件、配套文件一并移动，保持相对路径。旧版 TXT 工程使用「打开工程」导入。</p>
<p><b>Ctrl+E 导出图层</b> 可交给其他 GIS 打开。原始数据保持不变。<b>Ctrl+P 地图排版</b> 可输出带图例的报告图或已渲染的带坐标地图。</p>
<p>工程修改后会尝试在本机保存恢复副本。若意外退出，下次直接启动软件可从提示恢复。日常请及时手动保存。</p>)","save");
    intro("常用快捷键",R"(
<h2>常用快捷键</h2>
<p>Ctrl+I　添加数据　　　 Ctrl+O　打开工程</p>
<p>Ctrl+N　新建工程　　　 Ctrl+S　保存工程</p>
<p>Ctrl+Shift+S　另存工程　Ctrl+E　导出图层</p>
<p>Ctrl+P　地图输出　　　 Ctrl+K　搜索分析工具</p>
<p>F6　属性表或像元统计　F2　重命名图层</p>
<p>Ctrl+Z　撤销　　　　　Ctrl+Y　重做</p>
<p>Ctrl+J　定位到选择　　 Ctrl+Shift+A　清空选择</p>
<p>按住空格拖动平移　　 Esc　退出编辑或测量</p>
<p>右键撤回节点　　　　 双击或回车结束绘制</p>
<p>F1　打开本帮助</p>)","help");
    intro("关于 MYGIS",QString(R"(
<h2>MYGIS 2.0</h2>
<p>从一份大学 GIS 课程设计出发，保留最初想解决的公交可达性问题，也让第一次接触空间数据的人能画图、计算和输出结果。</p>
<p>版本 %1　·　Qt %2　·　GDAL %3</p>
<p>本地运行，不需要注册账号。练习数据由程序生成，地名和测量值仅供学习。请依据数据精度核实分析结果。</p>
<p>随软件提供的第三方组件及许可说明见发行包中的 notices 目录。</p>)")
          .arg(QApplication::applicationVersion(),qVersion(),gdalVersion()),"info");
    for(const auto& t:catalog())intro(t.name,"<h2>"+t.name.toHtmlEscaped()+"</h2><p>"+t.description.toHtmlEscaped()+
        "</p><p>"+t.note.toHtmlEscaped()+"</p><p>按 Ctrl+K，输入工具名即可找到它。</p>",t.icon);
    auto show=[&](QListWidgetItem* item) {
        if(!item){article->setPlainText("没有匹配的帮助条目。");return;}
        article->setHtml("<style>body{color:#2e484d}h2{color:#126e64;font-size:19px}h3{font-size:15px;color:#193940}p,li{font-size:14px;line-height:157%;margin:11px 0}</style>"+
                         item->data(Qt::UserRole).toString());
    };
    QObject::connect(menu,&QListWidget::currentItemChanged,&dialog,show);
    QObject::connect(find,&QLineEdit::textChanged,&dialog,[&](QString key) {
        QListWidgetItem* first=nullptr;
        for(int i=0;i<menu->count();++i) {
            auto* item=menu->item(i);
            bool match=item->text().contains(key,Qt::CaseInsensitive)||item->data(Qt::UserRole).toString().contains(key,Qt::CaseInsensitive);
            item->setHidden(!match);
            if(match&&!first)first=item;
        }
        menu->setCurrentItem(first);show(first);
    });
    menu->setCurrentRow(0);
    auto* close=button("回到地图",{},"primary");body->addWidget(close,0,Qt::AlignRight);
    QObject::connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);
    dialog.exec();
}
}
