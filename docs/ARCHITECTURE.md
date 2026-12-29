# 工程与依赖

[回到总览](../README.md)　首版目标为 Apple Silicon 原生应用。目前已有构建脚本、AppKit 窗口、目录与外观设置、音频依赖及测试。其他模块按阶段接入。

## 构建边界

CMake 管理 C++20 和 Objective-C++ 源码。Apple Clang 编译，Objective-C++ 启用 ARC。部署目标为 macOS 14。使用 Command Line Tools、CMake 和 Ninja 构建，接入第三方库时继续核对最低系统版本。

| 位置 | 用途 |
| --- | --- |
| `src/core` | 播放顺序、列表、CUE、歌词时间轴、配置与皮肤语义，尽量使用纯 C++ |
| `src/audio` | BASS 生命周期、播放时钟、PCM、设备、均衡器，TagLib 元数据适配 |
| `src/visualization` | 梦幻星空、频谱、示波的状态与计算 |
| `src/macos` | AppKit 窗口、菜单、输入、视图、字体、系统外观与设备通知 |
| `resources`、`tests` | 应用资源与回归样例，测试材料不打进正式应用 |
| `third_party`、`downloads/source` | 固定版本的源码和架构无关下载包，源码各保留一份 |
| `downloads/arm64`、`third_party/bass/arm64` | 按实际架构保存的下载包、预编译库。通用二进制放在 `universal2` |
| `build/arm64/Debug`、`build/arm64/Release` | 分离中间文件和构建配置 |
| `install/arm64/Debug`、`install/arm64/Release` | 安装输出目录，直接包含可运行的 `TTPlayer.app` 及绿色版配套文件 |
| `workdir/` | 工作期间的临时文件、探针和测试输出 |

以上路径均以 TTPlayer 项目根目录为基准。构建、安装、临时文件分别放在 `build/`、`install/`、`workdir/`，三者均不纳入 Git 版本管理。重新安装时保留已有的绿色版用户数据。

架构目录只使用 `arm64`、`x86_64`、`universal2`。初期只构建 `arm64`，以后按需生成其他架构。`universal2` 表示同时包含两种架构的发行物。依赖记录来源、版本、文件校验值、许可证及实际架构。避免把本机绝对库路径写入发行包。

## 依赖选择

下表是完整播放器计划使用的依赖。M2 已按[依赖清单](DEPENDENCIES.md)完成项目内集成，外观字段已切换为 pugixml 读写。

| 组件 | 用法 | 首次接入时核实 |
| --- | --- | --- |
| BASS | 官方 macOS 动态库随应用放入 `Contents/Frameworks`，按需加入解码扩展 | arm64、最低系统、动态库加载路径、发布许可、格式实测 |
| TagLib | 源码随工程静态构建，复用增量编译结果 | 固定版本及子依赖、标签和封面读写、静态分发条件 |
| miniz | 优先沿用 Windows 工程的单文件版本 | ZIP、SKN、中文文件名和异常包，确认版本及来源 |
| pugixml | 头文件模式，全工程统一编译选项 | UTF-8、空字段、非法输入、历史 XML 拼写 |
| 系统框架 | AppKit、Foundation、Core Foundation、Core Graphics、Core Text、Core Animation、ImageIO、Core Audio，按需使用 MediaPlayer | 不额外打包系统框架。首版不引入 Metal、MetalKit 或第三方 SVG 渲染器 |

不全局安装项目依赖。遵守[工作区规则](../../AGENTS.md)，不自动安装缺失的库。新建 C++、Python 文件使用两空格缩进，脚本不加 shebang。若需 Python，使用指定的 arm64 虚拟环境。

## 字符串与系统边界

内部文本用 UTF-8 的 `std::string` 和 `std::string_view`，路径用 `std::filesystem::path`。在系统边界转换 `NSString`、`NSURL`。不使用 `TCHAR`、`_T`、`_t` 系列、宽字符串作为内部编码。历史 GBK、Big5、UTF-16 等在文件入口通过系统能力转换。逐字歌词分别处理字节偏移、字符簇和系统文字排版范围，测试中英文混排、组合字符及表情。

## 窗口、图标与皮肤

主窗口、播放列表、歌词、均衡器为独立窗口。移动和吸附依据正在拖动的窗口所处屏幕及其可用区域，处理负坐标、断屏、Dock 和菜单栏。普通与迷你布局独立恢复。桌面歌词用透明面板，验证锁定穿透、解锁拖动、焦点与多桌面行为。

- 皮肤 XML 坐标映射到逻辑点，鼠标命中同一坐标系。使用视图实际背板像素尺寸绘制，跨屏时重建必要缓存。系统负责缩放，不添加自定义缩放比例。
- Core Graphics 绘制位图，Core Text 绘制文字。ImageIO 从内存解码 BMP、PNG 和封面。核对颜色键、Alpha、位图方向、遮挡顺序。系统主题不对皮肤做自动反色。
- 「均衡器」「歌词」「列表」等开关的字样属于位图。沿用皮肤原图，随系统显示比例放大，保持按钮各帧的原始布局。高清皮肤留到软件功能完成后制作。

### 资源来源

内置资源只从 [TTPlayerRebuild-2026.11.28](../../TTPlayerRebuild-2026.11.28/) 提取。跳过 `dev` 的 SVG 和 5.7.23 的繁体程序资源。普通构建直接读取仓库的 [resources](../resources/)，无需 Windows 程序。仅在重新提取时用项目指定的 Python 运行 [tools/extract_resources.py](../tools/extract_resources.py)，脚本校验两个文件的 SHA-256，按 PE 资源表读取数据，不执行程序。对外发布前核对资源使用权限。

| 来源 | 用途 |
| --- | --- |
| `ttpres.dll` 中的 `<DEFAULT_SKIN>` | 原样保存为 `Skin/Default.skn`，共 130105 字节、75 个条目。默认主面板为 327 × 141 逻辑点 |
| `ttpres.dll` 中的 130、131、148 | 保留工具栏命令表和位图条。按命令编号裁剪，交给 `NSMenuItem.image`。参见[菜单命令映射](../../TTPlayerRebuild/docs/MENU_STYLE.md) |
| `TTPlayerRebuild.exe` 中的图标组 128 | 提取 ICO，构建时用系统工具 `sips` 转为应用 ICNS |
| [5.7.23 外置皮肤](../../TTPlayer-5.7.23/Skin/) | 安装时只补齐缺少的 `.skn`，不覆盖已有同名文件，不复制旧 XML。可用 CMake 变量 `TT_SKIN_SOURCE` 指定来源 |

内置和外置皮肤共用 [SkinPanel](../src/macos/SkinPanel.mm)。miniz 直接从包中读取资源，解析前按 UTF-8、GB18030 的顺序尝试解码。部分旧 XML 存在属性间缺空格和数字值缺引号的问题，仅在内存中兼容。ImageIO 解码后处理 BMP 颜色键与 PNG 透明度。主面板保留原图尺寸，按钮先校验位置，再按图条单帧尺寸绘制。

Windows 分支只读参考音频、列表和歌词代码。首次盘点 `origin/dev` 位于 `dfc1d02`，以后对照注明具体版本。

## 音频与可视化

BASS 负责播放、定位、均衡和取样。进度条、歌词和可视化共享实际播放时钟。不要用解码队尾代表当前听到的位置。声音回调不执行界面绘制、文件读写或等待主线程。音量只控制播放器。

设备策略建议监听默认设备、当前物理输出和设备列表。区分主动切换、当前设备意外消失、无关设备变化。当前耳机断开时暂停并保留位置，重连不自动播放。系统可能先切换扬声器再发出通知，需实测时序。参考 [BASS 默认输出](https://www.un4seen.com/doc/bass/BASS_CONFIG_DEV_DEFAULT.html) 与[设备列表通知](https://www.un4seen.com/doc/bass/BASS_CONFIG_DEV_NOTIFY.html)。

### 小窗与全屏

皮肤按 `player_window/visual` 安排独立的 `NSView` 容器，容器处理尺寸、裁剪、输入和覆盖层。普通窗口、视觉全屏、歌词视觉同屏共用时钟与取样逻辑。隐藏的视图停止重复绘制。

首版从 [Dream 接入说明](../../Dream/README.md)选用纯 C++ 核心及必要声明。直接接收 PCM，在 CPU 生成画面，通过 Core Graphics 显示。不要直接搬用 [VisualLab](../../VisualLab/README.md) 的窗口，后者即使选 CPU 仍使用 Metal 显示。

| 效果 | 需要保留的细节 |
| --- | --- |
| 梦幻星空 | 小窗以皮肤视觉区逻辑尺寸为基准。双声道每次最多 512 帧，正数短读补零，零帧不推进。全屏默认上限 320 × 240，拉伸开启，25 FPS |
| 频谱分析 | 取得完整 512 点再更新。核对 256 个幅值、指数映射、柱宽和峰值衰减，避免直接套用不同的 FFT 显示规则 |
| 示波显示 | 完整采样后更新。保留原有取样、固定列竖段、蒙版和余辉。采样长度、显示点数、像素宽度分别处理 |

[重制版全屏设置](../../TTPlayerRebuild/docs/DREAM_HOST_PARITY_FIX_20261026.md)还包含 800 × 800、自定义内部尺寸、拉伸或居中裁剪、10 至 120 FPS。该设置只影响视觉效果。参考实现允许尺寸下限 2，当前 Dream 核心下限 16，接入前要确定小尺寸适配行为并测试，不能直接传入非法尺寸。

保留效果创建、尺寸变化、暂停、恢复、停止和销毁的独立入口。未来允许容器换成 MTKView，让渲染器自行呈现。CPU 位图仅为首版内部细节，不要求未来 GPU 渲染器读回 CPU。
