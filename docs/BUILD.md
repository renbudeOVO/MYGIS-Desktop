# 从源码构建 MYGIS

只想使用地图软件，请下载 [2.1.0 Windows x64 程序](https://github.com/renbudeOVO/MYGIS-Desktop/releases/tag/v2.1.0)。本页面向开发者。可以使用[随发行版提供的源码 ZIP](https://github.com/renbudeOVO/MYGIS-Desktop/releases/download/v2.1.0/MYGIS-2.1.0-source.zip)，也可以从 Git 检出 `v2.1.0` 标签。

## 本地编译

准备 Windows x64、Visual Studio 2022 的 C++ 桌面开发工作负载（MSVC v143、Windows SDK、CMake 工具及 Ninja）、CMake 3.24 以上版本和 64 位 Conda。使用 PowerShell，建议将源码检出到较短的路径。以下命令从仓库根目录运行。

```powershell
# 如果只安装了 Conda 而未加入 PATH，可在 -Conda 后提供 conda.exe 的实际路径
.\scripts\setup-sdk.ps1
.\build.cmd
.\test.cmd -j 2
```

`setup-sdk.ps1` 按 [sdk-win-64.lock](../sdk-win-64.lock) 安装独立 SDK 并核对 94 个软件包的 SHA-256。默认环境是 `.sdk`，包缓存是 `.conda-cache`。不要对这个环境单独升级 Qt 或 GDAL。已有完整缓存时可用 `-Offline`。SDK 安装只需执行一次。

`build.cmd` 使用 VS 附带的工具链与 Ninja 编译 C++20 Release 版本。`test.cmd` 设置测试进程的环境并通过 CTest 运行 36 组回归测试。常规测试自行生成样本。可选的开发者数据由 `MYGIS_TEST_DATA` 和 `MYGIS_PUBLIC_FIXTURES` 指定，未设置时会跳过对应附加用例。个人工程、课程数据与外部样本不随 Git 仓库分发。

开发时在仓库根目录执行下列命令，给这一次运行加载 SDK 环境。

```powershell
cmd /d /c "call scripts\toolchain.cmd && build\bin\MYGIS.exe"
```

可以将 `MYGIS_STRESS` 设为 `1`，额外在 `studio_tests` 检查跨地图连续 20 次撤销、保存和重开。有 `MYGIS_PUBLIC_FIXTURES/DEM/fuji30.tif` 和 `fujiWgs.tif` 时，`relief_tests` 还会连续 30 秒切换山体视角和贴图。运行完成后清除该测试变量即可恢复常规时长。

程序支持 `--empty` 打开空白工程，或把文件路径作为参数。`--self-test` 后面给一个新的输出目录，可再附加多个 `.mygis` 工程路径。自检检查驱动、坐标转换、矢量导出、路网、影像运算、双地图工程、手工标注、SVG 图形与文字、地形插图、多页 PDF 及实际绘制，并写出 `diagnostics.json` 和窗口快照。

## 制作发行包

还需 Python 3.11 以上版本及 pefile。请使用锁定的依赖、保留原始包缓存并确认具备相应组件的再分发权限。首次准备依赖源码需联网并预留数 GiB 空间。Qt 等组件源码、补丁与构建配方按[第三方说明](../third_party/NOTICE.md)提供。

```powershell
python -m pip install pefile==2024.8.26
python scripts\dependency_sources.py
python scripts\package.py --output dist\2.1.0
```

打包脚本要求空输出目录，解析主程序、Qt 插件、GDAL 驱动的 DLL 依赖，校验 Microsoft 运行库的 SHA-256、数字签名和版本，并写入组件清单和许可。输出包括完整便携目录、ZIP、单文件 EXE、依赖源码包和 `SHA256SUMS.txt`。单文件版使用 Windows 压缩 API 将便携目录嵌入启动器资源，在首次启动时写入当前用户的本地应用数据目录。可用 `--stage-only` 仅生成便携目录。

## 离线教程与工具索引

完成默认编译后，在安装了简体中文字体的 Windows 上从仓库根目录运行以下命令。它使用 Python 3.11 及以上版本的标准库，运行时无须安装浏览器依赖。

```powershell
python scripts/build-guide.py --output dist/2.1.0
```

脚本以 Windows 平台插件运行 `studio_tests`、`layout_tests` 和 `series_tests`。窗口在后台绘制，仅使用内置模拟数据。工具名称、说明和分类直接来自应用内的工具清单。教程文字与网页资源在 [docs/offline](offline) 目录。脚本只收集指定的截图、版式与成图，生成 `MYGIS-2.1.0-Guide-zh-CN.zip`，无需另行分发临时测试文件。打开教程前先完整解压。

- 如果有意改动了工具列表，给上述命令加上 `--write-index`，检查 [TOOLS.md](TOOLS.md) 的变化。默认发现不一致会停止。
- 已有审阅过的本版本测试输出时，`--assets` 可以指向含 `studio`、`layout`、`series` 三个子目录的文件夹。公开截图请核对中文字体、文件名和隐私信息。
- 打包脚本和教程脚本都不会覆盖既有附件。请先打程序包，再将图解包和源码归档加入同一版本的发行目录。正式发行的 `SHA256SUMS.txt` 还应包含这两个附件。GitHub 自动生成的 Source code 归档有不同的目录前缀。

## 验证发行附件

在 PowerShell 7 中指定包含同版本 EXE、便携 ZIP 和校验文件的目录，再指定一个尚不存在的报告目录。运行前应从可信来源独立核对 `SHA256SUMS.txt` 的哈希。`-ChecksumDigest` 可传入原始构建时记录的该文件 SHA-256。

```powershell
.\scripts\verify-release.ps1 -Downloads .\dist\2.1.0 -Reports .\build\release-check
```

脚本把测试进程的 PATH 限制在 Windows 目录，故意设置冲突的 Qt、PROJ 和 GDAL 路径。它分别启动单文件版两次和解压后的便携版，校验地图绘制和分析结果，逐文件比对两版内容，并检查缺少运行库时便携入口能否报告失败。报告包含解压目录及用于检查的样本，可在核验后移除。单文件版按正常方式保留当前用户的运行库缓存。

仓库维护者可在 [Verify Windows downloads](../.github/workflows/verify-windows.yml) 中手动输入版本号及校验文件的 SHA-256，从两个独立的 Windows 环境验证公开下载。勾选 `build_source` 可额外验证所选分支或标签的源码编译与回归测试。该流程只读，不执行发布。

## 自定义路径

| 变量 | 默认值 | 用途 |
| --- | --- | --- |
| `MYGIS_SDK` | `.sdk` | 指向 `-Prefix` 指定的 SDK |
| `MYGIS_CACHE` | `.conda-cache` | 对应 `-Cache` 的 Conda 缓存，打包时读取许可及配方 |
| `MYGIS_BUILD` | `build` | 编译产物 |
| `MYGIS_JOBS` | `5` | 编译并行度 |
| `MYGIS_RELEASE_CACHE` | `.local` | 第三方源码与 Microsoft REDIST 文件缓存 |

修改路径时请使用绝对路径。变更 SDK 或编译器后请使用新的构建目录。

## 源码导航

- [src/core](../src/core) 包含数据模型、读写、工程保存、坐标处理和练习城市。
- [src/analysis](../src/analysis) 实现矢量、遥感、地形和网络分析。
- [src/map](../src/map) 负责地图绘制和制图， [src/ui](../src/ui) 包含中文工具箱、帮助与界面。
- [src/windows](../src/windows) 提供静态链接的 Windows 启动器和单文件资源读取器。
- [tests](../tests) 包含回归用例，[scripts](../scripts) 管理构建环境、打包和发行验证。
