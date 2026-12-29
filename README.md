# MYGIS 2.1 · 中文地图工作室

MYGIS 是一款本地运行的 Windows x64 桌面 GIS，起源于大学 GIS 课程设计。在虚构的青屿湾，你可以先看「公交与街区」，找出离车站远的地块，切到「地形概览」转动山体，再把两张图印成一本小图册。练习数据由软件生成，操作时无需联网。

**本分支是 2.1.0 试用版源码。** [看 2.1 图解](docs/STUDIO.md) · [从源码构建](docs/BUILD.md) · [查看版本记录](CHANGELOG.md)

公开发行的 [2.0.0](https://github.com/renbudeOVO/MYGIS-Desktop/releases/tag/v2.0.0) 仍可单独下载。下方 2.0 下载链接不包含本页的 2.1 新功能。新版可以打开旧工程，首次保存时请另存一份。2.0 无法直接打开新版工程。

![MYGIS 2.1 的双地图标签、图层分组和按需求查找工具](docs/images/workspace.png)

## 从问题开始

| 想做的事 | 在 2.1 中试一试 |
| --- | --- |
| 说不出工具名 | 按 **Ctrl+K** 输入「图层对不上」「每个区有多少学校」或「哪里离车站远」。10 个需求指南会提示所需数据。工具分类收录 100 个入口，包含分析、编辑、查看和工程操作。 |
| 图层越来越多 | 左侧按 Ctrl 或 Shift 多选后点「分组」。Alt 点复选框只看所选。点标签旁的 + 新建地图，右击标签可复制，Ctrl+Tab 切换。 |
| 试一种全新的风格 | 上方「配色」可将 6 种主题应用到副本。左侧「样式与标注」调整符号、分级色带和文字，点图层色块查看分类。 |
| 做一张可打印的地图 | **Ctrl+P** 拖动图框和图例，点「调标注」单独移动地名。「排版检查」提示溢出与遮挡。在「按区出图」里选面要素，或用「合订 PDF」汇集多张地图。 |
| 看山的起伏 | 切到「地形概览」，点「立体地形」。左键旋转，右键平移，滚轮缩放。保存视角后，可以在排版页插入立体副图。 |

想跟着做一遍，打开 **F1 → 第一张打印地图**。搜索建议来自离线词库和图层元数据，运行前请核对数据类型、波段与单位。

MYGIS is an offline Windows desktop GIS with a Chinese interface, vector and raster analysis, network routing, editable map layouts and a 2.5D terrain viewer.

## 公开版 2.0.0 下载与启动

| 选择一个版本 | 操作 |
| --- | --- |
| [单文件 EXE](https://github.com/renbudeOVO/MYGIS-Desktop/releases/download/v2.0.0/MYGIS-2.0.0-Windows-x64.exe) · 约 52 MiB | 直接双击。第一次自动准备运行库，后续复用。 |
| [便携 ZIP](https://github.com/renbudeOVO/MYGIS-Desktop/releases/download/v2.0.0/MYGIS-2.0.0-Windows-x64.zip) · 约 60 MiB | 完整解压到可写目录，打开最外层的 `MYGIS.exe`。请保留旁边的 `app` 文件夹。 |

- 面向 Windows 10/11 x64。建议预留至少 300 MiB 磁盘空间，工作数据另计。首次运行无需管理员权限、数据库服务、联网激活或安装 Qt、GDAL、Python、VC++ 运行库。
- 单文件版将同一套程序展开到 `%LOCALAPPDATA%\MYGIS\Desktop\runtime` 下的版本目录，约 162 MiB。关闭程序后可以删除旧的版本目录。请另选文件夹保存自己的工程和数据。
- 此版本没有代码签名，Windows 可能提示未知发布者。请从本仓库的 [Releases](https://github.com/renbudeOVO/MYGIS-Desktop/releases) 获取程序，核对 [SHA256SUMS.txt](https://github.com/renbudeOVO/MYGIS-Desktop/releases/download/v2.0.0/SHA256SUMS.txt)。校验不符请停止运行。`Source code` 和 `MYGIS-dependency-sources.zip` 供开发者使用。

## 找出公交服务盲区

1. 启动后按 **Ctrl+K**，搜索「盲区」，打开「查找服务盲区」。
2. 输入选「城市地块」，参考选「公交站点」，距离填 **500 米**。使用全部要素。
3. 点「运行并添加」。原始练习地图中有 **553 个地块**到最近车站的直线距离大于 500 米。按 **F6** 查看属性，按 **Ctrl+E** 导出结果。
4. 想知道沿街道能走到哪里，按 **F1** 打开「练习 · 路网可达范围」。按教程选择道路、车站和地块代表点。34 个站点都能吸附到路网，810 个代表点中有 **149 个**在 500 米路程内。

两次计算的起点和距离定义不同。地块到站点的直线距离按最近位置计算，路网分析从代表点和站点吸附后的位置沿道路计算，不包含连接到道路的这段距离。

| 跨河最短路径 | 500 米路网可达范围 |
| --- | --- |
| ![在青屿湾沿路过桥的最短路径](docs/images/route.png) | ![道路通达范围和地块代表点](docs/images/service.png) |

## 换成自己的数据

点击「添加数据」或把文件拖进地图。Shapefile 请带齐同名的 `.shx`、`.dbf`、`.prj` 等配套文件，ENVI 影像请保留 `.hdr` 和像元文件。缺失坐标系时先核实原始坐标系。指定坐标系只补充解释坐标所用的信息，重投影会换算坐标值。

| 想做的事 | 可用工具 |
| --- | --- |
| 看地图与测量 | 识别、属性表、距离与面积、经纬度与投影互转、EPSG 搜索 |
| 处理矢量 | 编辑与撤销、按属性或位置选择、缓冲区、裁剪、叠加、距离分析 |
| 分析路网 | 最短路径、时间成本、路网可达范围、最近设施 |
| 处理栅格和遥感影像 | 格式转换、波段合成、裁剪、配准、重投影、NDVI、地形分析、高程剖面 |
| 保存与制图 | `Ctrl+S` 保存工程，`Ctrl+E` 导出当前图层，`Ctrl+P` 排版制图 |

可用格式包括 GeoPackage、Shapefile、GeoJSON、CSV、Excel、KML、GeoTIFF、ENVI、IMG、JPEG 2000、netCDF、HDF4 和 HDF5。部分格式只支持读取或需要选择子数据集。具体操作以软件中的格式列表为准。

工程 `.mygis` 可能引用外部文件。换电脑时在「工程」中打包工程与数据，带走新生成的整个文件夹。重要数据请先备份。仅打开可信工程与数据。路径分析没有实时交通及转弯限制，练习地图不代表实际地点。

## 开发与反馈

- [开发、构建和测试](docs/BUILD.md) · [发行说明](CHANGELOG.md) · [报告问题](https://github.com/renbudeOVO/MYGIS-Desktop/issues/new)
- 反馈时请说明 Windows 版本、MYGIS 版本、单文件版或 ZIP 版、复现步骤和文件格式。请隐去用户名、私有地理位置和敏感数据。
- MYGIS 的项目源码按 [MIT 许可证](LICENSE) 发布。随附动态库、驱动、数据文件和其他第三方内容遵循各自许可，详见[第三方组件与源码](third_party/NOTICE.md)。
