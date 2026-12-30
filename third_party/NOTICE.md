# 第三方软件与替换说明

MYGIS 在 Windows 上动态链接 Qt、GDAL、GEOS、PROJ 和其他运行组件。各组件由其原作者或权利人拥有。请查阅发行包 `notices` 中的原始许可、组件版本表及其上游声明。使用这些组件不意味着上游项目为本软件背书。

## 组件与源码

- Qt Core、Gui、Widgets、Svg、Windows 平台及相应图像插件和翻译使用 LGPL 3.0 选项。详见 `notices/qt-licenses/qtbase/LICENSES/LGPL-3.0-only.txt` 与同目录的 `GPL-3.0-only.txt`。
- GEOS 和 GNU libiconv 适用 LGPL 2.1。FreeXL 和 SpatiaLite 采用 MPL 1.1 选项。原文在同名目录。
- 本次发行使用来自 conda-forge 的动态库，保留分发补丁。MYGIS 没有另行修改这些库。当前版本的对应上游源码、补丁、配方和构建说明与应用同时提供，见 [发行附件 MYGIS-dependency-sources.zip](https://github.com/renbudeOVO/MYGIS-Desktop/releases/download/v2.1.0/MYGIS-dependency-sources.zip)。附件内的 sources.json 记录源文件和校验值，安装应用无需下载源码包。
- 程序使用 FreeType 许可选项。Portions of this software are copyright © 2026 The FreeType Project (www.freetype.org). All rights reserved.
- This software is based in part on the work of the Independent JPEG Group.
- SQLite is in the public domain. 数据库、字典与坐标参数各自的许可继续适用。
- Microsoft Visual C++ Runtime 属于 Microsoft，发行包中的 VC143 非调试版运行库为未修改的 [Visual Studio 2022 可再发行组件](https://learn.microsoft.com/visualstudio/releases/2022/redistribution)，仅作为 MYGIS 的支持文件提供。

## 如何替换动态库

ZIP 版中可以直接访问以下目录。单文件版仅将同一套文件压缩在 EXE 中，首次启动后可从 `%LOCALAPPDATA%\MYGIS\Desktop\runtime` 的版本子目录复制全部文件。单文件入口会校验缓存，请使用副本中最外层的 `MYGIS.exe` 启动修改后的版本。

可依相关许可修改或替换这些库，重新链接、安装和运行修改后的版本。允许为调试这类修改而进行逆向工程。将全部程序文件复制到可写目录，关闭应用，备份 `app`。使用兼容相同 x64 ABI 和编译配置的库替换 `app` 下对应 DLL，平台插件位于 `app/plugins`，地理数据驱动插件位于 `app/gdalplugins`。配套提供的源代码和 SDK 清单可用于重新编译。打开最外层的 MYGIS.exe 或直接运行 app 内的程序进行验证。没有在线激活、签名检查或文件完整性锁定阻止替换。

本说明不替代各组件随附的许可。软件版本与文件名的对应关系见 `notices/components.json`。源代码中的 MYGIS 名称和图形标识用于指代本项目。
