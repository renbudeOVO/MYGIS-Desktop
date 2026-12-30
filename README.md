# MYGIS 2.1 · 中文地图工作室

**[下载 Windows x64 单文件版 · 52.7 MiB](https://github.com/renbudeOVO/MYGIS-Desktop/releases/download/v2.1.0/MYGIS-2.1.0-Windows-x64.exe)**　·　[便携 ZIP](https://github.com/renbudeOVO/MYGIS-Desktop/releases/download/v2.1.0/MYGIS-2.1.0-Windows-x64.zip)　·　[图文教程](docs/STUDIO.md)　·　[离线图解包](https://github.com/renbudeOVO/MYGIS-Desktop/releases/download/v2.1.0/MYGIS-2.1.0-Guide-zh-CN.zip)

MYGIS 是一款离线使用的中文桌面 GIS，起源于大学 GIS 课程设计。打开软件就能用青屿湾的模拟数据练习，查找离公交站较远的地块，沿路网计算步行范围，或把等高线和立体山地排在一张纸上。

![MYGIS 2.1 工作区，左侧是图层组，中间是地图和地图标签，右侧可以按需求查找工具](docs/images/workspace.png)

## 下载后怎么打开

面向 Windows 10 / 11 x64。**使用软件只需选下面一种程序包**，无需安装 Python、GDAL、Qt、VC++ 运行库或数据库，也无需账号。

| 下载 | 用法 |
| --- | --- |
| **[单文件 EXE](https://github.com/renbudeOVO/MYGIS-Desktop/releases/download/v2.1.0/MYGIS-2.1.0-Windows-x64.exe)** | 直接双击。首次运行会把约 163 MiB 的组件放在当前用户的本地应用数据目录，之后自动复用。 |
| [便携 ZIP · 60.1 MiB](https://github.com/renbudeOVO/MYGIS-Desktop/releases/download/v2.1.0/MYGIS-2.1.0-Windows-x64.zip) | 完整解压到可写目录。运行最外层的 `MYGIS.exe`，保留旁边的 `app` 文件夹。 |

另有[中文离线图解包 · 17.9 MiB](https://github.com/renbudeOVO/MYGIS-Desktop/releases/download/v2.1.0/MYGIS-2.1.0-Guide-zh-CN.zip)。完整解压后打开 **从这里开始.html**，可以查 100 个操作入口、放大界面截图、查看示例 PDF 和 SVG，还能取用随附的地形版式模板。

> **从 2.0 升级**　2.1 能读取 2.0 工程。第一次保存时请取新文件名，保留旧工程。2.1 保存的工程采用第 3 版格式，[2.0.0](https://github.com/renbudeOVO/MYGIS-Desktop/releases/tag/v2.0.0) 无法读取。

此版本未做代码签名，Windows 可能提示未知发布者。请从[正式发行页](https://github.com/renbudeOVO/MYGIS-Desktop/releases/tag/v2.1.0)下载，核对 [SHA256SUMS.txt](https://github.com/renbudeOVO/MYGIS-Desktop/releases/download/v2.1.0/SHA256SUMS.txt)。[校验方法与常见问题](docs/STUDIO.md#start)

## 试着找出离车站较远的地块

1. 打开软件，在「公交与街区」按 **Ctrl+K**，输入「哪里离车站远」，选择「查找服务盲区」。
2. 输入选「城市地块」，参考选「公交站点」，距离填 **500 米**。使用两个图层的全部要素，点「运行并添加」。
3. 初始练习地图里有 **553 个地块**到最近车站的直线距离超过 500 米。按 **F6** 看属性，按 **Ctrl+E** 导出结果。
4. 按 **Ctrl+P**，改标题和图例，点「排版检查」预览，再导出 PDF。回到主窗口按 **Ctrl+S** 保存可继续编辑的工程。

过河要走桥时，直线距离和沿路距离会差多少？试试[跨河最短路径与路网可达范围](docs/ANALYSIS.md#roads)。所有练习地名、图层和影像均为模拟数据。

## 还可以做什么

| 想做的事 | 从这里开始 |
| --- | --- |
| 把 Excel 或 CSV 画成点，检查图层错位 | [表格上图与坐标换算](docs/ANALYSIS.md#coordinates) |
| 找到换乘站，统计各区点数，筛选或裁剪 | [属性和空间分析](docs/ANALYSIS.md#vector) |
| 处理 ENVI、GeoTIFF 或多光谱影像 | [格式转换、波段与 NDVI](docs/ANALYSIS.md#raster) |
| 图层太多，想保留两套风格 | [分组、多地图与主题配色](docs/STUDIO.md#maps) |
| 想单独移动地名、修改图例或打印图册 | [排版编辑](docs/STUDIO.md#layout) · [按区出图和合订 PDF](docs/STUDIO.md#atlas) |
| 看山地起伏并叠加影像 | [从 DEM 到 2.5D 地形](docs/STUDIO.md#terrain) |
| 把地图交给别人，在另一台电脑继续做 | [导出格式与工程打包](docs/STUDIO.md#share) |

![由 MYGIS 内置地形概览导出的平面晕渲与立体地形对照，主图带等高线和高程色带](docs/images/terrain-plate.png)

按 **F1** 可在应用中阅读中文帮助。拿不准工具名时，用右侧「按需求」图卡或[按 10 个分类浏览全部 100 个入口](docs/TOOLS.md)。搜索与图层建议在本机运行，请在计算前核对坐标系、单位、波段和选择范围。

## 源码和反馈

[2.1.0 应用源码 ZIP](https://github.com/renbudeOVO/MYGIS-Desktop/releases/download/v2.1.0/MYGIS-2.1.0-source.zip)　·　[构建与测试](docs/BUILD.md)　·　[版本记录](CHANGELOG.md)　·　[提交问题](https://github.com/renbudeOVO/MYGIS-Desktop/issues/new)

MYGIS 使用 C++20、Qt 6、GDAL、GEOS 和 PROJ。项目源码采用 [MIT 许可](LICENSE)。动态库、驱动和配套数据适用各自的许可，详见[第三方组件及对应源码](third_party/NOTICE.md)。反馈问题时请说明 Windows 版本、使用的程序包、文件格式和复现步骤，隐去私人位置、文件路径和敏感字段。

*MYGIS is an offline Windows GIS with a Simplified Chinese interface. Explore the built-in city, run spatial and raster analyses, and print maps with editable labels, legends and 2.5D terrain views.*
