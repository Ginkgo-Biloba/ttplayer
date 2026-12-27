# TTPlayer-Rebuild · Windows 离线音乐播放器开发规格书

版本 1.3 · 2026-12-25 · 纯 Windows 平台（**Windows 10 1703+ x64**）· EXE 资源名与默认标题：**千千静听**

> **重要警示**：复刻千千静听**不是轻松活**。它的窗口吸附、皮肤历史兼容、DPI、歌词同步与编辑、转码临时文件与编码器癖好、音视频线程边界等细节极其复杂，很多需求在只听一句话时根本看不出来。**遇到任何未尽事宜或模糊行为，必须先询问使用者，或优先查阅 `D:\Repository\Sonic853_TTPlayer`（反汇编还原，行为与原版几乎一致）对照确认；禁止 AI 凭感觉拍脑袋或擅自乱改。**

第一项交付是一个真正能加载 SKN、切换 DPI、点击按钮并输出测试结果的 Windows 程序。先证明布局数据可以同时驱动绘制和命中测试，再把播放、频谱和歌词接入同一套控件。读者不需要聊天记录、原版播放器安装目录或已授权的音乐库。

**阅读顺序**　新接手时先读第 1～4 节，运行第 7 节的样例生成器，按第 8 节拆分提交。第 9～12 节分别定义音频、歌词、图形和转码细节，第 13 节给出兼容性矩阵与交接指令。

## 1. 约定、本机环境与工程入口

**范围标记**　「已确定」指使用者明确提出的约束。「建议」是当前可直接采用的工程默认值，允许用测量结果调整。「待验」指需要真实样本、硬件或目标系统确认的行为。文中的代码片段是接口或实现示意，第 7 节另附完整、可运行的 Python 样例生成器。

### 1.1 本机开发环境（已探测）

| 项目 | 探测结果 | 说明 |
|---|---|---|
| 编译器 | VS 2019 Community（`v142`，MSVC `14.29.30133`） | 路径 `C:\Program Files (x86)\Microsoft Visual Studio\2019\Community` |
| Windows SDK | `10.0.19041.0` | 位于 `C:\Program Files (x86)\Windows Kits\10` |
| 构建工具 | CMake `4.5.2`（`C:\appdata\cmake-4.5.2\bin\cmake.exe`）+ Ninja `1.12.1`（`C:\appdata\3rdparty\Bin\ninja.exe`，在 `PATH` 中） | 命令行可直接配合 Ninja 构建 |
| 公共第三方库目录 | `C:\appdata\3rdparty\` | 统一存放 `x64-include`、`x64-lib`、`x64-bin`（含 `miniz`、`pugixml`、`bass` 全家桶、`taglib`），CMake 直接引用 |
| 外部 CLI 编码器 | `C:\appdata\TTPlayer-5.7.23\` | 开发测试期直接调用现有编码器 EXE |
| 显示环境 | 4K 屏幕，200% 系统缩放（192 DPI） | 高分屏与 DPI 缩放体验以本机为基准验证 |
| Python 环境 | `D:\AppData\PyEnv\amd64\` | `uv` 管理。已装 `pytaglib==4.0.1`、`pillow==12.2.0`、`opencv-contrib-python==4.14.0.94`、`av==17.0.1`、`numpy==2.4.4`、`fonttools==4.63.0` 等，仅用于 `tools/` 辅助脚本；**禁止自动装包**，缺库提示用户安装 |
| Node.js 环境 | `D:\AppData\node-v26.15.1\` | 含 `playwright` / `firefox`，按需使用 |

**SDK、编码与构建约定**　使用 **Windows 10 SDK `10.0.19041.0`** 并定义 `_WIN32_WINNT=0x0A00` / `WINVER=0x0A00`（最低目标 **Windows 10 1703 / Build 15063 x64**，可选定义 `NTDDI_VERSION=NTDDI_WIN10_RS2`）。可直接使用 Per-Monitor V2 DPI、D2D 1.1+（1.3）、DirectWrite 3+ 与 `DXGI_SWAP_EFFECT_FLIP_DISCARD` 等现代 API，且系统内置 UCRT。构建直接用 `CMake 4.5.2 + Ninja`，统一启用 `/utf-8`、`/W4`、`/permissive-`、`UNICODE`、`_UNICODE`、`NOMINMAX`，目标架构 `x64`，并开启 `CMAKE_EXPORT_COMPILE_COMMANDS` 导出 `compile_commands.json` 供 VS Code 使用。**内部字符串统一使用 UTF-16（`wchar_t` / `std::wstring`），禁用 `_T` 宏和 `_t*` 泛型函数，Win32 / CRT 接口统一显式调用 `W` / `w` 宽字符版本**；仅在文件、XML、SKN、LRC、M3U8 等外部数据边界做编码转换。

`CMakeLists.txt` 公共配置示例：

```cmake
cmake_minimum_required(VERSION 3.20)
project(TTPlayerRebuild LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_compile_definitions(
  WINVER=0x0A00
  _WIN32_WINNT=0x0A00
  NTDDI_VERSION=NTDDI_WIN10_RS2
  UNICODE
  _UNICODE
  NOMINMAX
)

if(MSVC)
  add_compile_options(/utf-8 /W4 /permissive-)
endif()
```

本机配置、构建与安装命令示例（先初始化 `vcvars64.bat`，分别输出到 `build/Debug`、`build/Release` 并生成各自的 `compile_commands.json`）：

```powershell
# 在 cmd.exe 中先执行（或在 PowerShell 里导入环境）：
# call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat"

$cmake = "C:\appdata\cmake-4.5.2\bin\cmake.exe"
$cfg = "Debug" # 或 "Release"

& $cmake -S TTPlayer -B "TTPlayer/build/$cfg" -G Ninja `
  -DCMAKE_BUILD_TYPE=$cfg `
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON `
  -DCMAKE_INSTALL_PREFIX="TTPlayer/install/$cfg"

& $cmake --build "TTPlayer/build/$cfg"
& $cmake --install "TTPlayer/build/$cfg"
```

**代码风格与命名约定**　C++ 代码风格严格遵循同目录 `CodeStyle.md`（East Const、奇偶嵌套大括号、指针左靠齐、2 空格缩进、禁用匿名 `namespace`、成员变量 `snake_case` 无前缀、函数 `camelCase`）。项目宏统一使用 `TT_` 前缀（如 `TT_LOG_INFO`、`TT_CHECK_HR`），根命名空间为 `tt`，按模块划分子命名空间（`tt::core`、`tt::skin`、`tt::win`、`tt::render`、`tt::audio`、`tt::lyrics`、`tt::visual`、`tt::convert`、`tt::viewer`）。

### 1.2 模块依赖与运行期数据流

```mermaid
flowchart TD
    U["Win32 消息、快捷键、拖放"] --> C["应用控制器"]
    C --> P["播放队列与音频引擎"]
    C --> K["皮肤导入与布局"]
    C --> X["后台转换队列"]
    P --> S["播放快照与分析数据"]
    S --> L["歌词时间轴"]
    S --> V["频谱与星空"]
    K --> R["窗口渲染器"]
    V --> R
    L --> R
    R --> W["主窗、列表、桌面歌词、全屏"]
    X --> T["临时文件校验与提交"]
```

负责改变状态的命令统一送到控制器，控件只能发出命令和读取快照。绘制期间不启动解码器、不打开皮肤压缩包、不读数据库。音频、转码、文件扫描各自拥有文件句柄和取消令牌。所有时间采用有符号 64 位微秒，文件内偏移另用字节或采样帧，不把三者混传。

不需要为不存在的非 Windows 平台做跨平台抽象，只需保持核心逻辑不依赖 `HWND` 和渲染设备，方便单元测试：

| 目录 / 目标 | 对外契约 | 禁止依赖 |
|---|---|---|
| `src/core` · `future_core` | 无界面通用功能与数据模型：几何/命中、格式化封装、轻量日志、`Tr`/占位符、编码转换、XML 配置、队列/时间轴、诊断 | `HWND`、UI 消息循环、渲染设备、音频句柄 |
| `src/skin` · `future_skin` | 从字节或目录构造不可变 `SkinModel`（ZIP + `Skin.xml` + `*.skn.xml` 只读默认） | 窗口、播放设备 |
| `src/win` · `future_win` | DPI（Per-Monitor V2）、WIC、文件对话框、托盘、窗口生命周期、原生 `Edit`/`RichEdit` | 解析私有音频格式 |
| `src/render` · `future_render` | D3D 11.1+、DXGI 1.4+、D2D 1.1+/1.3、DirectWrite 3+、虚拟化列表/歌词与描边绘制 | 扫盘、阻塞等待音频 |
| `src/audio`、`src/lyrics`、`src/visual`、`src/convert` | 按 M2→M4 独立加入：`audio` 封装 `BASS` / `TagLib`（不自写解码器）；`lyrics` 处理 LRC 与卡拉 OK 进度；`visual` 处理 FFT 与星空；`convert` 托管外部 CLI 编码器 | 相互调用私有实现 |
| `src/skin_viewer` · `SkinViewer` | 独立 C++ 预览程序：加载、预览、占位排版测试、诊断与 `--dump-xml` | 音频库、转码器 |
| `tools/` | 仅放辅助脚本（如 `download_bass.py`、后续日志/崩溃分析 Python 脚本） | 不放主工程 C++ 目标 |
| `tests`、`docs` | 测试与文档（`Skin/` 放在项目根目录） | 用户原始收藏、受限资源 |

### 1.3 离线依赖与链接

Windows 目标按需链接 `user32`、`gdi32`、`ole32`、`windowscodecs`、`d3d11`、`dxgi`、`d2d1`、`dwrite`、`shell32`。不引入包管理器，禁止构建期静默下载依赖。

**全部第三方依赖清单**：

| 阶段 | 库 / 工具 | 路径 | 状态与接入方式 |
|---|---|---|---|
| M1（必需） | `pugixml` | `C:\appdata\3rdparty\x64-include\` | 已有；将 `pugixml.cpp` 直接加入源码编译，统一解析皮肤与自有 XML 配置 |
| M1（必需） | `miniz` | `C:\appdata\3rdparty\x64-include\` | 已有；将 `miniz.c` 直接加入源码编译，用于内存解压 SKN ZIP |
| M2（必需） | `BASS` 全家桶 | `C:\appdata\3rdparty\x64-{include,lib,bin}\` | 已有；含 `bass`、`bassflac`、`bassape`、`bassalac`、`basswv`、`bassopus`、`bass_aac`、`basswasapi`、`bass_fx` |
| M2/M3（必需） | `TagLib` | `C:\appdata\3rdparty\x64-{include,lib,bin}\` | 已有（DLL 版 `tag.lib` / `tagd.lib`、`tag.dll` / `tagd.dll`）；负责全格式标签读写、内嵌封面提取、内嵌歌词读取及转码后复制标签 |
| 可选（格式化） | `fmt`（或原生 `StringCchPrintfW`） | 按需 | 不引入 `spdlog`；默认用原生 `StringCchPrintfW` / `_snwprintf_s`，或自行链接静态 `fmt` |
| M4（运行时可选） | `lame.exe`、`oggenc.exe`、`flac.exe`、`neroAacEnc.exe`、`fdkaac.exe`、`qaac.exe`、`MAC.exe`、`ttaenc.exe`、`mpcenc.exe` | `C:\appdata\TTPlayer-5.7.23\` | 已有；仅本地测试与 CLI 管道调用，发布前逐一核实再分发许可（`qaac.exe` 另需系统安装 Apple CoreAudio 组件） |
| M5（发布可选） | 便携打包与许可核对 | Windows 10 内置 UCRT，无需 `VC-LTL 5` / `YY-Thunks` |

记录每个外部库的文件名、版本、SHA-256、来源、授权和最低系统。

**构建与安装约定**：因本机 VS 2019 注册实例缺失（`vswhere` 为空），构建前先执行 `vcvars64.bat` 初始化编译环境，再按第 `1.1` 节的 `CMake + Ninja` 命令分别配置 Debug / Release（可同时在各构建目录导出 `compile_commands.json`），主要靠实际运行与人工体验验收。
- **目录规范**（相对于 `TTPlayer/` 即 `CMakeLists.txt` 所在目录）：构建目录为 `build/Debug` 与 `build/Release`，安装目录为 `install/Debug` 与 `install/Release`。
- **素材目录**：安装时将 `TTPlayer/Skin/` 原样复制到目标 `install/<Config>/Skin/`。素材目录名**写死为 `Skin`（保持原版大小写）**，方便用户直接复制原版目录覆盖使用。
- **DLL 依赖**：开发期 `C:\appdata\3rdparty\x64-bin` 已在 `PATH` 中，暂不在 install 步骤复制 DLL（等功能完善后再补）。

## 2. 范围与技术决策

目标是做一款免费分享、完全离线的 Windows 音乐播放器。保留千千静听的紧凑窗口、旧皮肤、桌面歌词、全屏星空与格式转换体验。旧位图放大后允许略有模糊，动态文字、歌词和频谱必须按屏幕分辨率重新绘制。

**已确定约束**：
- 仅支持 **Windows 平台**，最低底线为 **Windows 10 1703（Build 15063）x64**（不兼容 XP / Win7 / Win8.1，系统内置 UCRT、TLS 1.2/1.3 与 Per-Monitor V2 DPI）。Windows 10/11 为主要体验目标。
- EXE 文件版本信息（`VERSIONINFO` 的 `FileDescription` / `ProductName`）与默认窗口标题统一使用 **「千千静听」**（任务管理器显示 `FileDescription`，任务栏显示窗口标题）。
- 工具链：VS 2019 `v142`、C++17。
- 完全离线为主、个人非商业发布；无账号、无云同步、无遥测。
- AAC 需要覆盖高码率 LC 和低码率 HE，Nero AAC 作为质量对照。
- 皮肤作者应能自行制作和修改皮肤。
- **确认砍掉的功能**：XP 兼容、**音乐窗**（在线试听/歌曲下载）、**自动更新**、**MusicBrainz CD 在线查询**、**网络连接（代理）设置页**、**音效插件页**（32 位 Winamp 2 `dsp_*.dll`）、**外部 32 位视觉/皮肤插件 ABI**、Discord 歌词同步、osu! 联动。
- **在线歌词（预留骨架，后期实现）**：保留「歌词搜索」选项页的在线配置区域，以及搜索命中后的「选择下载 LRC」弹窗骨架；首版底层网络搜索与下载接口留空（直接返回未找到），后期再以系统自带 `WinHTTP` 接入并默认跟随系统/IE 代理。
- **设置与菜单约定**：选项对话框精简为 13 页（关于、常规、播放、快捷键、视觉效果、播放列表、媒体库、歌词秀、歌词搜索、音频设备、皮肤、全屏显示、系统关联）；「常规」页预留默认字体（`font-family`）、自定义 DPI 缩放倍数与「界面语言」下拉框（初版仅「原始文本」一项）。主面板与列表右键菜单去掉原版左侧竖排品牌条与「相关链接」子菜单，采用原生清晰的「图标 + 文字」菜单。

| 模块 | 首选方案 | 选择依据和边界 |
|---|---|---|
| 窗口 | Win32 Unicode、Common Controls | 自绘皮肤，设置页和文件对话框尽量用系统控件 |
| 图形底座 | **D3D 11.1+ + DXGI 1.4+ + D2D 1.1+/1.3 + DirectWrite 3+** | Win10 原生支持，可使用 `ID2D1DeviceContext`、`ID2D1Effect` 特效、`FLIP_DISCARD` 交换链与彩色字体 |
| 桌面歌词 | `ID2D1DCRenderTarget` + `UpdateLayeredWindow` | 32 位 DIBSection 合成，在 Win10/11 上稳定直观，不耦合 D3D11 |
| 图片解码与显示 | **WIC（`windowscodecs`）+ D2D `ID2D1Bitmap`** | 系统内置，支持 BMP/PNG/JPEG/GIF/TIFF 内存流解码；自带静态默认图片通过 `.rc` 资源（`RCDATA` / `ICON`）二进制嵌入 EXE |
| 播放引擎 | `BASS` + 按需格式插件 + `BASSWASAPI` + `BASS_FX` | 省事、体积小、稳定；首版不引 `BASSmix` / `BASSenc` |
| 标签与封面 | `TagLib`（`tag.dll` / `tagd.dll`） | 全格式标签读写、内嵌封面与歌词提取 |
| 皮肤容器 | `miniz` + `pugixml` | 历史 SKN 内部为 ZIP + `Skin.xml` |
| 自有配置 / 日志 | `pugixml`（XML）+ 轻量自写日志 | 皮肤与自有配置统一用 XML；不使用 `spdlog` |
| 离线转码 | 外部命令行编码器 + Job Object 托管 | WAV 自写 RIFF 头，其余统一走 CLI 管道 |

**音频与配置已定**：音频统一采用 `BASS`；标签读写采用 `TagLib`；播放器自有配置、字体覆盖、DPI 缩放设置、转码预设与皮肤包统一使用 **XML**（`pugixml`）。

## 3. 重要参考实现：Sonic853/TTPlayer

> **重要**：[Sonic853/TTPlayer](https://github.com/Sonic853/TTPlayer)（已下载到 **`D:\Repository\Sonic853_TTPlayer`**，MIT 许可）是本项目的**核心行为参考实现**。凡是涉及原版交互手感、多窗口吸附/组合拖动、SKN 切片与命中规则、CUE 分轨、歌词同步、快捷键习惯和转码边界等问题，均优先查阅该仓库对照确认；但底层实现保持独立（x64、D3D 11.1+ + D2D 1.1+/1.3 + DirectWrite 3+、BASS、TagLib、UTF-16），不沿用其 x86 插件 ABI 和旧渲染/调度方式。建议记录参考提交 SHA。

| 资料 | 可复用的知识 | 新项目的处理 |
|---|---|---|
| `docs/SKIN_PNG_RECOVERY.md` | BMP 色键、PNG Alpha、按钮四态、滚动条三态、端帽和九宫格 | 提取固定输入和预期像素，建立渲染回归测试 |
| `docs/VISUALIZATION_RECOVERY.md` | 播放游标取样、512 帧分析窗口、频谱衰减、暂停冻结、全屏叠加 | 保留视觉语义，运动按时间计算，星空独立实现 |
| `src/ui/player_window_visual.cpp` | 工作线程、帧调度、DrawDib、全屏切换 | 对照帧耗时和输入响应，不沿用原始 DLL 私有接口 |
| `docs/UNIFIED_WINDOWS_BUILD.md` 与 `CMakeLists.txt` | 旧系统构建与功能选择参考 | 已统一为 Windows 10 1703+，不再需要 XP / Win7 兼容层 |

复用来源明确的代码时保留 MIT 许可和版权声明。原版资源、品牌、插件、皮肤分别核实权利，不随包分发原版 DLL。

## 4. 先做 SkinViewer，再接播放器

第一件可交付物是独立皮肤查看器。拖入 SKN 后读取 ZIP 目录和 `Skin.xml`，生成不可变 `SkinModel`，渲染器只读取模型。导入报告列出未知控件、缺失图片、编码问题和降级项。

- **解包与解析**　优先内存读取。限制文件数、展开总量和图像尺寸，拒绝绝对路径及目录穿越。按文件头识别图片。皮肤只含数据，不加载脚本、DLL 或外部命令。
- **图像与交互**　WIC 内存流解码（BMP 按配置处理透明色，PNG 按 Alpha 合成），通过 `CreateBitmapFromWicBitmap` 上传为 `ID2D1Bitmap` 绘制。按钮状态、九宫格、滑块和窗口区域共用变换规则。支持主窗口、列表、歌词、EQ、迷你模式、边缘吸附和组合拖动。
- **定位与范围**　仅提供**查看、预览与诊断**（主程序不做皮肤编辑；如需编辑皮肤，后续可用 Python + PyQt 单独做外部小工具）。采用**「桌面真实皮肤窗口群 + 选项卡控制台」**双形态：桌面真实弹出主面板、播放列表、歌词窗口、EQ、迷你模式、桌面歌词操作栏以实测拖动、吸附、透明异形与 DPI；控制台窗口提供「皮肤与预览设置（含模拟缩放倍数、子窗口显隐、占位文本）」、「单窗体线框检查」与「导入诊断（只读滚动文本框）」选项卡（可通过 `F2` 或皮肤窗口右键菜单唤起）。预览时可填充占位文本（如「第一首 - 歌手」、超长标题、中日韩混排及时间数字）用于测试字体回退、截断与布局。皮肤结构与素材定义在 `.skn` 压缩包内的 `Skin.xml`；旁置 `<皮肤名>.skn.xml` 是原版千千静听运行期自动保存的用户设置（窗口位置、歌词/列表字体与配色等）。两者均默认**只读**，用户修改的字体、字号、行距、配色、DPI 倍率统一存到我们自己的 XML 设置文件覆盖，不改动原皮肤。**内置默认皮肤兜底**：将 `<DEFAULT_SKIN>` 嵌入 EXE `RCDATA`，无外部皮肤时直接启动不崩溃，第三方皮肤缺图时逐项回退到默认皮肤并写入诊断 Warning。

### DPI、文字与编码

用旧皮肤的设计坐标保存布局。以 327 × 141 为例，200% 缩放时窗口客户区为 654 × 282 物理像素。比例支持**自动跟随系统**或**手动指定倍率**（`窗口 DPI / 96 × 用户缩放`）。若 Direct2D 已按目标 DPI 将 DIP 转为像素，绘制矩阵只叠加用户缩放，避免重复缩放。共享边界统一取整，命中测试使用逆变换。

| 系统 | 适配策略 |
|---|---|
| Win10 1703+、Win11 | 直接在 Manifest 声明 **Per-Monitor V2**，调用 `GetDpiForWindow` 等接口并响应 `WM_DPICHANGED`，重算吸附关系、字体与每窗口资源 |

`FontManager` 管理列表、标题、时间、歌词、桌面歌词等角色。优先级为用户强制覆盖、皮肤样式、应用默认值。未安装字体可由 DirectWrite 私有集合加载。动态文字实时排版，已烘焙进位图的字只能替换素材。

**字体回退**：直接使用 DirectWrite 3+ 系统默认回退与彩色字体支持；如需自定义中西文字体分工，可直接使用 `IDWriteFontFallbackBuilder`。

**文本编码**：使用 Win32 `MultiByteToWideChar` 识别：优先 BOM、XML 编码声明、`CP_UTF8`（带 `MB_ERR_INVALID_CHARS` 严格校验），失败再回退 `936`（GBK/GB18030）、`950`（Big5）、`932`（Shift-JIS）或用户手动指定的页码。乱码先检查解码，缺字再检查字体。

**多语言支持（轻量 `tt::TR`）**：不引入 gettext / `.po` / `.mo` 或独立语言 DLL，也不使用宏。所有界面文案统一通过 `tt::TR(tt::Tr::...)` / `tt::TR(tt::Tr::..., count)`（`tt::Translator` 全局实例）：
- 内部使用 `enum class Tr` 与等长单复数数组 `std::array<std::pair<std::wstring, std::wstring>, static_cast<size_t>(Tr::Len)>`，运行期 `operator()` 通过 `.at(...)` 做 `O(1)` 零分配下标访问；
- 默认中文词条由内嵌资源 `assets/lang/zh-CN.xml`（`TT_IDR_LANG_ZH_CN`）在启动时调用 `tt::TR.initFromXml(...)` 载入（默认区域 `tt::TR.currentLocale()` 为 `L"zh-CN"`），支持传入外部 `lang/<locale>.xml` 覆盖并记录加载来源 `xmlSource()`；
- 支持传入可选数量词 `count` 区分单复数（`count != 0 && count != 1` 时优先返回复数，未提供则自动回退单数）；
- 设置页面中的 `font-family` 留空时，DirectWrite 自动按语言包对应的 `tt::TR.currentLocale()` 取系统默认字体，无需强行指定字体名称；
- 动态拼接一律使用**编号占位符 `{0}`、`{1}`**（如英文 `{0} of {1}`、中文 `{1} 中的 {0}`），由轻量 `formatIndexed` 函数单遍替换。

## 5. 音频、歌词与可视化共用播放时钟

将音频库封装在 `BassEngine`（或可替换的 `AudioEngine` 接口）内，界面只发命令。音频模块发布曲目标识、可听时间、状态和设备延迟估计。每次跳转或换曲递增代次 `generation`，丢弃旧代次的分析结果。设备回调不访问文件、更新窗口、等待锁或分配大块内存。

- **播放与输出**　首版覆盖 MP3、WAV、FLAC、APE、Ogg Vorbis 和 AAC/M4A。CUE 映射为共享源文件的虚拟区段。共享输出默认启用；独占模式先检查采样率、声道和位深，失败时提示并允许回退。独占不保证 Bit-perfect，若提供原样输出选项须旁路所有改变样本的处理。
- **均衡器与频谱**　十段 EQ 采用 `BASS_FX` Peak EQ（31→16000 Hz），提供前级衰减。普通播放通道可用 `BASS_ChannelGetData` 取 FFT；独占模式从 `BASS_WASAPI_BUFFER` 取样或在 DSP 中复制分析数据。
- **歌词**　以估计的实际可听位置驱动进度、逐行和逐字高亮。支持 LRC、增强型 LRC、双语、内嵌和同名文件。桌面歌词独立使用透明置顶窗口，支持锁定、鼠标穿透、不抢焦点、多屏定位和托盘解锁。
- **全屏星空**　D3D 11.1+ 绘制星点、星轨与光晕，低频驱动速度，中高频控制亮度。DirectWrite 3+ 排版，Direct2D 1.1+/1.3 通过 `ID2D1DeviceContext` 合成歌词和控制栏。背景允许降采样，文字始终按原生分辨率绘制。
- **帧调度**　以单调时钟和呈现同步安排下一帧，用实际时间差计算运动和衰减。隐藏时暂停对应渲染和分析，设备丢失后重建资源。

## 6. 离线转码与 AAC 质量验证

转换任务使用单独的解码流，默认绕过播放 EQ、软件音量和淡化。WAV 直接自写 44 字节 RIFF 头 + PCM（长文件注意 4 GiB 边界）；MP3、Ogg Vorbis、AAC/M4A 统一走外部命令行编码器管道。

外部程序仅接受用户指定的绝对路径，使用 `CreateProcessW` 和匿名管道（不经过 shell），用 **Job Object**（`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`）托管子进程，确保取消或主程序异常退出时不留孤儿进程。先写同目录临时文件，校验成功再改名替换，不覆盖源文件。

**质量门槛**　用自有无损样本覆盖瞬态、齿音、密集高频、古典与立体声定位。分别比较 LC 256/192/128 kbps、HE 64 kbps、HE v2 32/48 kbps，与 Nero 做同源、同响度、相近实际码率的盲听对照。未测前不承诺任何编码器全面胜过 Nero。

## 7. SKN 导入规格与可运行样例

### 7.1 格式依据和数据边界

参考 `Sonic853/TTPlayer` 的 `src/skin/skin_package.cpp`、`skin.cpp` 和 `skin_image.cpp`。出现兼容差异时，记录皮肤哈希、原版版本、观察行为和裁决。

| 输入 | 内部解释与验收边界 |
|---|---|
| 根目录 `Skin.xml` | 首先定位主 XML。包内使用相对路径，规范化分隔符，拒绝规范化后重复的路径 |
| `player_window` / `mini_window` 的 `image` | 背景图片尺寸决定窗口设计大小。主背景缺失为致命错误，迷你窗缺失只关闭迷你模式 |
| `position="l,t,r,b"` | 左、上、右、下（非 x/y/宽/高）。内部半开区间 `[l,r) × [t,b)`，先验证再求宽高 |
| `play`、`pause`、`stop`、`prev`、`next`、`mute`、`open` 等 | 四态按钮位图水平四等分。合法非空位置保留左上角，逻辑宽按图宽 ÷ 4，高按原图高。空位置即使有图也不建立点击区域 |
| `image`、`bar_image`、`fill_image`、`fill_image2`、`thumb_image` | 保留引用和原尺寸。未知字段仅作数据保留 |
| `info`、`status`、`led`、`visual` | 分开绑定，不要假定所有节点都是四态按钮 |
| `lyric_window`、`playlist_window`、`equalizer_window` | 独立窗口模型，`resize_rect` 及各子控件分别处理。滚动条三态不能复用四态分片算法 |
| 兼容偏差 | 新导入器默认拒绝缺项或溢出并报告位置，特殊兼容规则仅按已验证样本添加 |

```mermaid
flowchart TD
    A["拖入 SKN 或打开目录"] --> B["检查条目和资源预算"]
    B --> C{"目录安全且可定位 XML？"}
    C -->|否| X["报告错误，保留旧皮肤"]
    C -->|是| D["解码 XML，解析窗口与矩形"]
    D --> E["按文件头解码，切片并计算布局"]
    E --> F{"主背景与必要资源可用？"}
    F -->|否| X
    F -->|是| G["准备新设备资源"]
    G --> H["帧边界整体替换，释放旧模型"]
```

默认预算建议：4096 个条目、XML 2 MiB、单图 1600 万像素、累计解压 128 MiB、累计解码像素缓存 256 MiB。禁止绝对路径、盘符、上级跳转、NTFS 数据流、外部实体及嵌套归档自动展开。缺失可选控件返回警告并禁用交互。旧换肤任务晚于新任务完成时按 `generation` 丢弃。

### 7.2 合成测试包

将下段保存为 `tools/make_skin_fixture.py`，以 Python 3.9+ 在项目根目录运行，只用标准库构造最小测试包：

```python
from pathlib import Path
from struct import pack
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED
import zlib

out = Path("fixtures/generated")
out.mkdir(parents=True, exist_ok=True)

def bmp(w, h, pixel):
    rows = bytearray()
    for y in reversed(range(h)):
        for x in range(w):
            rows.extend(bytes(pixel(x, y)[::-1]))
        rows.extend(bytes((-3 * w) % 4))
    return (b"BM" + pack("<IHHI", 54 + len(rows), 0, 0, 54)
            + pack("<IiiHHIIiiII", 40, w, h, 1, 24, 0, len(rows),
                   2835, 2835, 0, 0) + rows)

def chunk(kind, data):
    return (pack(">I", len(data)) + kind + data
            + pack(">I", zlib.crc32(kind + data) & 0xffffffff))

def png():
    header = pack(">IIBBBBB", 327, 141, 8, 6, 0, 0, 0)
    row = bytes([0, 255, 0, 255, 255, 255, 0, 255, 0])
    row += bytes([25, 40, 64, 255]) * 325
    return (bytes.fromhex("89504e470d0a1a0a") + chunk(b"IHDR", header)
            + chunk(b"IDAT", zlib.compress(row * 141)) + chunk(b"IEND", b""))

xml = """<?xml version="1.0" encoding="UTF-8"?>
<skin version="2" name="Future Fixture" transparent_color="#ff00ff">
  <player_window image="base.bmp">
    <play position="12,72,13,73" image="play.bmp"/>
    <info position="48,12,310,36"/>
    <visual position="48,44,310,108"/>
  </player_window>
</skin>""".encode("utf-8")
bg = bmp(327, 141, lambda x, y: (255, 0, 255) if x == y == 0 else (25, 40, 64))
colors = [(40, 150, 90), (80, 190, 120), (25, 90, 70), (100, 100, 100)]
btn = bmp(112, 24, lambda x, y: colors[x // 28])

def save(name, data, background=bg, button=btn):
    with ZipFile(out / (name + ".skn"), "w") as archive:
        for path, payload in [("Skin.xml", data), ("base.bmp", background),
                              ("play.bmp", button)]:
            if payload is not None:
                archive.writestr(ZipInfo(path), payload, compress_type=ZIP_DEFLATED)

save("base", xml)
save("empty", xml.replace(b"12,72,13,73", b"12,72,12,72"))
save("missing", xml, background=None)
save("alpha", xml, background=png())
save("broken", b"<skin><player_window>")
save("optional", xml, button=None)
```

| 输入 | 必须观察的结果 |
|---|---|
| `base.skn` | 窗口 327×141，`play` 最终区域 `[12,40) × [72,96)`，`(39,95)` 命中，`(40,95)` 不命中。背景 `(0,0)` 为透明色 |
| `empty.skn` | 位置为空，四态图片不得令空按钮重新可点击 |
| `missing.skn` | 返回 `E_MAIN_BACKGROUND`，旧皮肤和当前播放保持不变 |
| `alpha.skn` | `base.bmp` 实为 PNG。首像素不透明紫色，第二像素透明；不得按 BMP 色键挖空两者 |
| `broken.skn` | 返回 `E_XML`，提供条目名和解析偏移 |
| `optional.skn` | `W_IMAGE_MISSING`，主背景与标题仍可用，缺图按钮不可点 |

### 7.3 坐标、输入与测试输出契约

```cpp
struct Rect {
    int left, top, right, bottom;
    bool contains(int x, int y) const noexcept {
        return left <= x && x < right && top <= y && y < bottom;
    }
};
enum class Action { None, Play, Pause, Stop, Prev, Next, Open, ToggleLyrics };
struct Control {
    std::wstring id;
    Rect designBounds;
    Action action;
    bool enabled;
};
```

物理边界统一取最近整数（正半数向上，负半数远离零）。转换左右端点后再相减求宽，禁止分别舍入位置和宽度。多屏屏幕坐标可以是负值，窗口拖动使用有符号坐标。系统 DPI 96、模拟缩放 `1.5` 验收输出如下：

```xml
<?xml version="1.0" encoding="UTF-8"?>
<layout_dump schema="1" skin="base.skn" effective_scale="1.5" client_w="491" client_h="212">
  <control id="play" left="18" top="108" right="60" bottom="144" frames="4" enabled="true" />
  <diagnostics />
</layout_dump>
```

支持 `--skin`、`--scale`、`--dump-xml`、`--headless`。`--headless` 不开窗口，成功和仅警告退出 `0`，参数错误 `2`，导入失败 `3`，内部或渲染初始化失败 `4`。

```mermaid
stateDiagram-v2
    [*] --> Normal
    Normal --> Hover: PointerEnter
    Hover --> Normal: PointerLeave
    Hover --> Pressed: ButtonDown
    Pressed --> Hover: ReleaseInside
    Pressed --> Normal: ReleaseOutside
    Pressed --> Normal: CaptureLost
    Normal --> Disabled: Disable
    Disabled --> Normal: Enable
```

按下时捕获鼠标，仅在同一有效控件内释放时发出一次命令。滑块拖动持续预览，Seek 释放时提交；EQ 实时调整。空白区触发窗口拖动，按钮和滑块优先。显示器移除后窗口自动移回可见工作区。

## 8. M1 提交顺序与里程碑

| 工作包 | 实现范围 | 交付证据 |
|---|---|---|
| M1.1 | 工程入口、`Rect`、缩放、动作路由、合成样例 | `core_geometry`、`core_input` 测试通过 |
| M1.2 | 目录/ZIP 资源源、XML、图片头、控件模型 | 六个样例包逐一断言诊断和坐标；路径穿越和预算超限单独测 |
| M1.3 | Win32 消息循环、WIC 解码、D3D 11.1+ + D2D 1.1+/1.3 绘制、字体与 DPI | 100/125/150/200/300% 截图，模拟点击和拖出取消 |
| M1.4 | 真实样本对照、热换肤、错误恢复、资源回收 | 列出历史样本差异；自动换肤 100 次核查句柄与内存 |
| M1.5 | 预览说明、排版测试与内置资源准备 | 控制台选项卡与诊断文本框、占位文本测试、默认皮肤 ZIP 与基础 SVG 图标（菜单/工具栏）嵌入 `.rc` |

整体里程碑：
- **M1**：`SkinViewer` 跑通布局、DPI、按钮交互与诊断导出。
- **M2**：可播放的主窗口（播放、列表、标签/封面、EQ、频谱、暂停、跳转、设备切换与睡眠唤醒），含辅助弹窗（查找曲目、文件属性/标签编辑、千千选项设置页）。
- **M3**：桌面歌词与全屏星空（混合 DPI、锁定解锁、星空叠加、切歌与拖动同步）。
- **M4**：批量转码（单弹窗预设管理、中文与空格路径、同名跳过、取消清理、AAC 盲听对照）。
- **M5**：便携发布包（Win10 1703+、Win11 干净环境离线启动与降级验证）。

Windows 入口用 `wWinMain`，初始化 COM 及 DPI 策略后再建 `HWND`。`WM_PAINT` 期间 `BeginPaint`/`EndPaint` 成对出现；`WM_SIZE` 不为最小化的零尺寸创建纹理。采用 COM 智能指针，禁止每帧重建字体集合。

## 9. M2 播放引擎与线程边界

```mermaid
flowchart TD
    Q["播放队列：文件或 CUE 区段"] --> D["BASS 解码与格式插件"]
    D --> M["格式适配、可选 DSP"]
    M --> O{"输出模式"}
    O -->|共享| S["普通播放输出"]
    O -->|独占| E["BASSWASAPI 设备"]
    S --> A["设备时间与分析快照"]
    E --> A
    A --> U["进度条、歌词、频谱"]
```

```cpp
using TimeUs = std::int64_t;
enum class State { Idle, Opening, Playing, Paused, Seeking, Recovering, Failed };
struct TrackRef {
    std::uint64_t id;
    std::filesystem::path file;
    TimeUs beginUs;
    std::optional<TimeUs> endUs; // 文件时间轴，不含终点
};
struct PlaybackSnapshot {
    std::uint64_t generation, trackId;
    State state;
    TimeUs audibleUs;                 // 曲目相对时间
    std::optional<TimeUs> durationUs;
    std::chrono::steady_clock::time_point sampledAt;
    double rate;
};
```

控制线程串行处理 `Open`、`Pause`、`Resume`、`Seek`、`Stop`、`SelectDevice`、`SetDsp`。每次换曲、跳转、停止、重建设备递增 `generation`，丢弃旧事件。回调只写预分配缓冲区，缓存满时丢弃旧频谱帧而非音频。

- **时间补偿**：若只知道提交帧数，先减去尚未播放的帧，再按实际采样率和变速比映射；不要对已补偿的游标二次扣延迟。48 kHz 下累计提交 480000 帧、待播放 4800 帧，等速可听位置为 `9.900` 秒。
- **CUE 分轨**：`INDEX 01` 按每秒 75 帧以整数计算边界并延后舍入。例如 `03:12:37` 起始帧为 `(3×60+12)×75+37 = 14437`（约 `192.493` 秒）。相邻区段共享终点。
- **队列、持久化与 M3U8**：选择项、当前播放项和焦点项独立。随机播放用洗牌袋和历史栈。**内部播放列表统一用 XML 明文保存**（`pugixml`，先写 `.tmp` 再原子替换），不支持原版二进制 `.ttbl` / 旧 `.ttpl`。本地 `M3U8` 按 UTF-8（去 BOM）逐行解析，顺手读取 `#EXTINF` 标题，相对路径以列表目录为基准；首版 URL 项标为离线不可用。
- **在线音频流（后续可选，非首版）**：若将来支持在线播放，普通 HTTP/HTTPS 直链与电台流（MP3 / AAC / Ogg / Icecast）可直接用 `BASS_StreamCreateURL`（无需额外库；Windows 10 原生支持 TLS 1.2/1.3）。参考 `Sonic853/TTPlayer`，它用 WinINet + `IStream` 支持 HTTP/HTTPS 直链，但**同样不支持 HLS 在线分片 `M3U8`**；首版与中期均不做 HLS 分片流。
- **播放列表渲染（虚拟化）**：不使用原生 ListView，也**不一次性排版全部曲目**。统一采用 D2D 1.1+ + DirectWrite 3+ 按可见区绘制（等高行 `first = scrollOffsetY / rowHeight`、`last = (scrollOffsetY + viewHeight) / rowHeight`），仅对可见行及上下少量缓冲建立 `IDWriteTextLayout` 并做 LRU 缓存（滚动、换字体、改 DPI 或列宽时按需失效）；选中态、播放高亮、拖拽插入线与三态滚动条在同一遍绘制内完成。
- **EQ**：频点 `31、62、125、250、500、1000、2000、4000、8000、16000 Hz`，低于奈奎斯特频率的频段启用。ReplayGain、前级、EQ、限幅和软件音量按固定顺序应用。
- **标签与封面**：由 `TagLib` 统一读写 ID3v1/v2、Vorbis Comment、APE、MP4 等标签；内嵌封面字节交由 WIC 内存流解码显示。

### M2.5 单实例、列表键盘导航与全量选项中心（M3 前置）

1. **单实例硬性限制**：进程启动时创建命名互斥量 `Local\TTPlayerRebuild_SingleInstance`；若已存在实例，查找已有主窗口并置前激活，若附带命令行音频路径则通过 `WM_COPYDATA` 转发给已有实例打开播放后直接退出。
2. **播放列表键盘导航与确认**：在播放列表窗口支持 `↑`/`↓`/`Home`/`End`/`PageUp`/`PageDown`（配合 `Shift` 连选）、`Enter` 立即播放当前焦点/选中曲目（与打字快速定位联动）、`Delete` 删除选中曲目、`Ctrl+A` 全选。
3. **「千千选项」11 页完整设置与 `TTPlayer.xml` Key 规划**（保留原版命名与顺序，剔除「媒体库 / 网络连接 / 音效插件 / 系统关联」与底部相关链接，先搭好完整 UI 骨架与 XML 持久化字段供 M2 完善与 M3/M4 读取）：
   - **关于**：原样参照原版/Sonic 文案，构建日期使用编译期 `__DATE__` 动态生成。
   - **常规**：`start_minimized`（启动时最小化）、`minimize_to_tray`（最小化到托盘）、`close_to_tray`（关闭时最小化到托盘）、`always_on_top`（窗口总在最前）、`snap_windows`（吸附屏幕边缘）、`scroll_taskbar_title`（在任务栏滚动歌曲标题）、`scroll_info`（主面板滚动曲目信息）、`font_family`（全局界面字体）。
   - **播放**：`auto_play_on_start`（启动时自动播放）、`track_interval_sec`（连续播放文件时间间隔，秒）、`thread_priority`（音频线程优先级，6 档）、`playback_speed`（变速 `0.25x~4.0x`）、`replay_gain_mode`（关闭/音轨/专辑，读取内嵌 ReplayGain 标签；自动扫描不计划实现）、`replay_gain_preamp_db`（前置增益 `-96~+96 dB`）。**声音淡入淡出不计划实现**（已移除相关开关与逻辑）。
   - **快捷键**：`global_hotkeys_enabled` 与常用播放控制快捷键绑定。
   - **视觉效果**：`visual.spectrum_bars`、峰值/下落速度等频谱与视觉参数。
   - **播放列表**：`follow_cursor`、`auto_switch_list`、`dblclick_action`（双击播放/定位）、`skip_invalid`（自动跳过无效文件）。
   - **歌词秀**：窗口歌词（`lyric.font_family`、`lyric.font_size`、`lyric.color_text`、`lyric.color_hilight`、`lyric.color_bg`、`lyric.line_space`、`lyric.align`、`lyric.karaoke`）、桌面歌词（`desklrc.font_family`、`desklrc.font_size`、`desklrc.color_text`、`desklrc.color_hilight`、`desklrc.outline`、`desklrc.two_lines`、`desklrc.locked`）、本地歌词搜索目录与多编码回退顺序（`lyric.search_dirs`、`lyric.encoding`）。
   - **歌词搜索**：`lyric_search.auto`、`lyric_search.save_to_song_dir`（预留骨架，待接入 `WinHTTP`）。
   - **音频设备**：`output_mode`、`output_device_id`。
   - **皮肤**：`skin_path`（列表预览与套用切换）。
   - **全屏显示**：`visual.starfield_fps`、全屏星空与歌词叠加参数。

## 10. M3 歌词时间轴与桌面窗口

本地优先级：手动关联 → 同目录同名 LRC → 内嵌同步歌词（经 `TagLib` 读取）→ 指定歌词目录 → 纯文本。相同时间戳的原文与译文保留输入顺序。在线歌词在「歌词搜索」选项页及「搜索下载 LRC 选择弹窗」预留完整 UI 骨架与回调接口，首版网络搜索函数返回未找到，后期接入系统 `WinHTTP`（默认跟随系统/IE 代理）。

以整数微秒解析 `[mm:ss.xx]`（百分秒）与 `[mm:ss.xxx]`（毫秒），多标签展开后按时间稳定排序。规定用户偏移正值表示歌词提前：`queryUs = audibleUs + fileAdvanceUs + userAdvanceUs`，不在解析和渲染阶段重复应用。

```text
[00:01.20][00:05.300]甲
[00:02.000]乙
[00:02.000]乙的译文
```

| 可听时间 | 用户偏移 | 预期 |
|---|---|---|
| 1199 ms | 0 | 无活动行 |
| 1200 ms | 0 | 甲 |
| 1900 ms | +100 ms | 乙及译文 |
| 5299 ms | 0 | 乙及译文 |
| 5300 ms | 0 | 甲（第二标签） |
| 从 6 秒回跳到 1 秒 | 0 | 清除旧高亮和滚动动画 |

布局缓存键包含文本、字体集合版本、字号、字重、语言、布局宽度与 DPI。使用 `IDWriteTextLayout` 字形簇和命中范围绘制高亮。

**窗口歌词渲染（虚拟化）**：不一次性为整首歌创建全量渲染节点。不换行时按等高虚拟化；开启自动折行时维护行高数组 `lineHeight[]` 与前缀和（仅在改字号、改 DPI 或窗口变宽时重算）。绘制时仅遍历可见区行，滚动动画只更新浮点 `scrollOffsetY`，逐行/逐字高亮复用该行缓存的 `IDWriteTextLayout`；双语歌词（同时间戳原文与译文）按相邻行或同组计算高度与高亮。

**卡拉 OK 高亮与描边/阴影（窗口 / 全屏 / 桌面通用）**：
- **着色规则**：已播完行（`i < currentLine`）整行用「已播放色」，未开始行（`i > currentLine`）整行用「未播放色」；当前行（`i == currentLine`）按「底层阴影/描边（可选，仅画一次）→ 未播放色整行填充 → `PushAxisAlignedClip` 裁剪已播放区域后用已播放色再填一遍」绘制，避免双遍描边出现重影。
- **字体描边与阴影**：通过轻量自定义 `IDWriteTextRenderer` + `IDWriteFontFace::GetGlyphRunOutline` 生成 `ID2D1PathGeometry`（缓存复用，文本/字体/字号/DPI 变化时才重建）；描边使用 `D2D1_LINE_JOIN_ROUND` 防止尖角刺出；彩色 Emoji（`TranslateColorGlyphRun`）跳过描边直接原色绘制。阴影可用偏移底层或 `CLSID_D2D1Shadow` / `CLSID_D2D1GaussianBlur`。
- **扫过位置 `clipX`**：有逐字时间戳时按字/词内进度 `t` 与 `HitTestTextPosition` 计算 `left + width * t`；仅行级时间戳时以 `metrics.left` 和 `metrics.width`（实际排版文字宽度，而非控件宽度）按时间线性推进。当前行发生自动折行时，按 `GetLineMetrics` 逐视觉行推进：已过视觉行整行高亮，当前视觉行按 `[lineLeft, lineTop, clipX, lineTop + lineHeight]` 裁剪，后续视觉行保持未播放色。可选在边界叠加 `4→8 px` 窄渐变做羽化；垂直 `scrollOffsetY` 滚动与水平扫过进度解耦，均由可听时钟驱动。

**歌词编码**：自动识别按「BOM（UTF-8 / UTF-16 LE / UTF-16 BE）→ 严格 `CP_UTF8`（带 `MB_ERR_INVALID_CHARS`）→ `936`（GBK/GB18030）→ `950`（Big5）/ `932`（Shift-JIS）」依次尝试。歌词右键菜单与编辑器工具栏须提供手动「编码」切换菜单（自动检测 / UTF-8 / GB18030 / Big5 / Shift-JIS / UTF-16 LE），供重新解码短文本或日文/繁体 LRC。**保存时默认沿用打开时的编码**；若原编码无法表示新输入字符（如 GBK 文件内输入日文/生僻字），提示用户改用 UTF-8 保存，禁止静默丢字成 `?`。

**歌词编辑窗口**：不使用 DirectWrite 手写编辑器。采用「**上方 D2D 工具栏 + 下方原生 `Edit` / `RichEdit` 子控件**」方案（光标、选区、IME 候选窗、撤销重做、剪贴板交给系统，背景/文字色与皮肤主题对齐）。工具栏与皮肤无关，可按窗口尺寸变化或状态变化时重绘缓存；参考 `Sonic853/TTPlayer` `src/ui/player_window_lyrics.cpp`，原版采用**单行固定高度工具栏（不换行，窗口变窄时右侧按钮裁切）**。

**桌面歌词窗口**：`WS_POPUP` 组合 `WS_EX_LAYERED`、`WS_EX_TOOLWINDOW`、`WS_EX_NOACTIVATE`，用 `ID2D1DCRenderTarget` 画到 32 位 DIBSection 再调 `UpdateLayeredWindow`。参考 `Sonic853/TTPlayer` `src/ui/desktop_lyrics.cpp`，拆分为 `ControlHandle`（交互/悬停）、`PaintHandle`（歌词绘制）、`BarHandle`（未锁定时悬停操作栏）三个窗口。悬停操作栏 `desktop_lyric_bar` **随皮肤变化**，皮肤缺项时回退到默认样式或内置矢量图标。锁定模式须实测穿透到其他进程窗口；解锁从托盘、菜单或快捷键始终可达；Explorer 重启后重新注册托盘图标。

自有字体覆盖配置示例（XML，不修改旧 `Skin.xml`）：

```xml
<?xml version="1.0" encoding="UTF-8"?>
<font_config schema="1" override_skin_fonts="true">
  <role name="playlist" families="Segoe UI,Microsoft YaHei UI,SimSun" size_dip="14" />
  <role name="lyrics" families="Microsoft YaHei,SimSun" size_dip="24" />
  <role name="desktop_lyrics" families="Microsoft YaHei,SimSun" size_dip="42" weight="700" />
  <role name="time" families="Consolas,Courier New" size_dip="18" />
</font_config>
```

## 11. M3 GPU 渲染与流畅性

```mermaid
flowchart TD
    A["设备对应的 PCM 快照"] --> B["FFT 与窗函数"]
    B --> C["频段、平滑、节拍与峰值"]
    C --> D["D3D 11.1+ 星空和光晕"]
    C --> E["传统频谱与示波器"]
    F["可听位置"] --> G["DirectWrite 3+ 排版与高亮"]
    D --> H["背景合成"]
    E --> H
    H --> I["原生分辨率 D2D 1.1+/1.3 歌词叠加"]
    G --> I
    I --> J["DXGI 1.4+ FLIP_DISCARD Present"]
```

- **频谱与星空**：初始 2048 点 FFT、64 柱（`20 Hz → min(20000, sr/2)`）。BASS FFT 默认带窗时不再重复加窗。幅值按 `20 log10`、能量按 `10 log10` 映射到约 `-80→0 dB`。峰值保持 300 ms，下降按每秒像素计算。星空以低频控速度、中频控密度、高频控闪烁，常量缓冲按 16 字节对齐。
- **设备生命周期**：以 **D3D 11.1+ + `D3D11_CREATE_DEVICE_BGRA_SUPPORT` + DXGI 1.4+（`CreateSwapChainForHwnd` + `DXGI_SWAP_EFFECT_FLIP_DISCARD`）** 建立设备和交换链，D2D 1.1+/1.3 通过 `ID2D1DeviceContext` 互操作（可用内置 `ID2D1Effect` 做模糊与阴影）。硬件设备不可用时回退 `D3D_DRIVER_TYPE_WARP` 或静态背景，仍须允许播放。缩放时先解绑释放旧 back buffer 引用再 `ResizeBuffers`。设备丢失有界重试，禁止空转。
- **性能目标**：1080p 星空叠加歌词目标接近 60 FPS（单帧预算 `16.67 ms`），4K 吃紧时先降背景内部分辨率和光晕采样，文字与输入保持原生分辨率。记录 P50/P95/P99 帧间隔，不单看平均 FPS。

## 12. M4 离线转码的单弹窗设计与默认预设

首版**不制作**各格式专有编码器插件（如独立的 Nero/LAME/APE/WMA 编码 DLL），也**不拆成两层弹窗**。只提供一个统一的 **「命令行编码器」对话框**，窗口内分为三个区域：

1. **预设区**：下拉框选择预设 + 「新建」「删除」按钮；编辑字段含名称、编码器路径（`...` 选择）、输出扩展名、命令行参数框。
   - 参数框兼容千千静听经典占位符：`%d` 表示输出文件路径（编码器完成后提交到真实目标），`%s` 表示临时输入 WAV 文件路径（仅用于不支持 stdin 管道的编码器）。
   - 预设持久化到用户可信 XML 配置。
2. **输入面板**：输出位深（跟随源 / 16 / 24 bit）、是否转换采样率（勾选 + 采样率下拉，后续支持重采样时启用）、可选回放增益开关。默认绕过播放 EQ 与音效。
3. **输出面板**：目标目录（默认源文件目录 / 指定目录 + 浏览）、目标文件已存在时（跳过 / 询问 / 覆盖）、可选自动编号（`%03d.`）、转换完成后加入播放列表、任务优先级（高 / 普通 / 低，对应 Win32 `2 / 0 / -15`）。

**占位符与临时文件关键约束**（参考 `Sonic853/TTPlayer` `docs/CONVERSION_RECOVERY.md`）：
- 传给 `%d` 的必须是**独占临时目录中尚不存在的 `output.<ext>` 路径**，不得提前创建空文件（否则 Nero 等编码器会先读该空文件并遗留共享读句柄导致提交失败）。
- 编码成功且校验通过后，由 `TagLib` 复制所需标签/封面（失败单列警告），再同卷原子替换到最终目标；失败或取消仅清理本次临时文件及目录。
- `neroAacEnc.exe` 参数必须使用正确的 `-ignorelength`（避开历史预设中 `-ignorelenth` 拼写错误）。

**内置常用默认预设**（开发测试期调用 `C:\appdata\TTPlayer-5.7.23\` 下已有程序，参考原版 `AddIn/ttp_clienc.xml` 整理）：

| 预设名 | 编码器 | 扩展名 | 参考参数（stdin WAV 流） | 典型码率（2ch / 44.1 kHz） |
|---|---|---|---|---|
| **Nero AAC q0.4（默认）** | `neroAacEnc.exe` | `m4a` | `-q 0.4 -ignorelength -if - -of "%d"` | ≈ 110→140 kbps（约 128 kbps 档） |
| **Ogg Vorbis q4（默认）** | `oggenc.exe` | `ogg` | `--ignorelength -q 4 - -o "%d"` | ≈ 128 kbps |
| Nero AAC q0.6 | `neroAacEnc.exe` | `m4a` | `-q 0.6 -ignorelength -if - -of "%d"` | ≈ 200 kbps |
| FDK-AAC VBR5 | `fdkaac.exe` | `m4a` | `--ignorelength -S -m 5 -o "%d" -` | ≈ 190→250 kbps |
| FDK-AAC CBR 256 | `fdkaac.exe` | `m4a` | `--ignorelength -S -b 256000 -o "%d" -` | 256 kbps |
| qaac TVBR 109 | `qaac.exe` | `m4a` | `--ignorelength -s --no-optimize -V 109 -o "%d" -` | ≈ 256 kbps（需系统 CoreAudio） |
| LAME VBR V2 | `lame.exe` | `mp3` | `--alt-preset extreme -V 2 - "%d"` | ≈ 190 kbps |
| LAME CBR 192 | `lame.exe` | `mp3` | `--alt-preset cbr 192 - "%d"` | 192 kbps |
| FLAC 8 | `flac.exe` | `flac` | `-s --ignore-chunk-sizes -8 - -o "%d"` | 无损 |
| Musepack q10 | `mpcenc.exe` | `mpc` | `--silent --xlevel --quality 10 - "%d"` | ≈ 270→300 kbps |
| Monkey's Audio（APE） | `MAC.exe` | `ape` | `"%s" "%d" -c4000` | 无损（需临时 WAV） |
| True Audio（TTA） | `ttaenc.exe` | `tta` | `-e -o "%d" "%s"` | 无损（需临时 WAV） |

XML 预设配置示例：

```xml
<?xml version="1.0" encoding="UTF-8"?>
<encoder_presets schema="1" active="nero-aac-q04">
  <preset id="nero-aac-q04" name="Nero AAC q0.4" executable="C:\appdata\TTPlayer-5.7.23\neroAacEnc.exe"
          extension="m4a" input_mode="pipe" sample="s16le" supports_unknown_length="true"
          param='-q 0.4 -ignorelength -if - -of "%d"' />
  <preset id="ogg-q4" name="Ogg Vorbis q4" executable="C:\appdata\TTPlayer-5.7.23\oggenc.exe"
          extension="ogg" input_mode="pipe" sample="s16le" supports_unknown_length="true"
          param='--ignorelength -q 4 - -o "%d"' />
  <preset id="ape" name="Monkey's Audio" executable="C:\appdata\TTPlayer-5.7.23\MAC.exe"
          extension="ape" input_mode="temp_wav" sample="s16le" supports_unknown_length="false"
          param='"%s" "%d" -c4000' />
</encoder_presets>
```

- `CreateProcessW` 显式传 `lpApplicationName`，正确转义空格、双引号和结尾反斜杠。
- 仅继承所需管道句柄，父进程及时关闭子端副本；异步排空 stdout/stderr 并限制日志大小。
- 绑定 Job Object（`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`），取消时先关 stdin，超时后终止 Job，确认句柄释放再删临时文件。
- 临时输出保留目标扩展名（如 `track.随机串.partial.m4a`），校验退出码、非空、容器可解析后改名。同名默认跳过，不覆盖源文件。首版并发默认 `1`。

| 情形 | 要验证的处理 |
|---|---|
| 子进程提前退出或 stderr 塞满管道 | 返回可诊断错误，界面不卡死，保留截断日志 |
| 路径含中文、空格、括号、`&`、非 BMP 字符 | 逐编码器验证，老工具不支持时明确提示 |
| 中途取消、磁盘满、无权限 | 仅清理本次临时文件，不污染输入与已有输出 |
| 编码器不存在或依赖缺失 | 仅禁用对应预设，其余功能正常 |

## 13. 发布、兼容性矩阵与交接指令

### 13.1 兼容性与发布约定

| 场景 | 通过标准 | 证据 |
|---|---|---|
| Win10 1703+ / Win11 干净环境 | 正常启动进入主界面；硬件 GPU 不可用时仍能播放 | 导入表、`dumpbin`、启动日志 |
| Win10/11 混合 DPI | 100% 与 200% 反复跨屏无双倍缩放或漂移 | 客户区和布局 XML |
| 字体与编码 | 中日文、罕见字、缺字可诊断，GBK/UTF-8 正确解码 | 截图、回退记录 |
| 音频设备 | 共享、独占冲突、默认设备变化、蓝牙断连可恢复 | 错误码与回退记录 |
| 离线便携 | 无网冷启动、非管理员、只读安装目录 | 配置回退路径、无联网行为 |
| 转码并发 | 无可复现爆音、输出校验成功、取消不污染目录 | 预设、日志、断流计数 |

可写配置默认放在用户 `LocalAppData` 下；显式启用便携模式且程序目录可写时改用旁置配置。Windows 10 内置 UCRT，无需 `VC-LTL 5` 或 `YY-Thunks`。

发布前逐项核对 `BASS` 非商业条件、`TagLib` 许可、各扩展和外部编码器的再分发许可。默认包只包含已核实可分发的文件，不打包原版 DLL、字体或受限皮肤。

### 13.2 可直接发给 AI 的首轮任务

> 请在当前仓库实现 TTPlayer-Rebuild 播放器 M1 的可运行 `SkinViewer`（仅预览与诊断，不做皮肤编辑；主程序 EXE 资源名与默认标题为「千千静听」），按本文第 1、3、4、7、8 节执行。开始前读取项目说明和现有修改，保留用户工作。交互与皮肤兼容行为重点参考 `D:\Repository\Sonic853_TTPlayer`。
>
> 本机环境为 Win10 + VS 2019 Community（`v142`、MSVC `14.29.30133`）、Windows 10 SDK `10.0.19041.0`（`_WIN32_WINNT=0x0A00` / `WINVER=0x0A00`）、CMake `4.5.2` + Ninja `1.12.1`。第三方库统一从 `C:\appdata\3rdparty\`（`x64-include`、`x64-lib`、`x64-bin`）引用，含 `miniz`、`pugixml`、`bass` 全家桶与 `taglib`；外部编码器位于 `C:\appdata\TTPlayer-5.7.23\`。目标底线为 **Windows 10 1703（Build 15063）x64**，图形统一采用 D3D 11.1+ + DXGI 1.4+ + D2D 1.1+/1.3 + DirectWrite 3+，Per-Monitor V2 DPI，图片解码用 WIC。内部字符串统一 UTF-16，禁用 `_T` 宏与 `_t*` 函数，Win32 / CRT 统一用 `W` / `w` 版本。自有配置与布局诊断导出统一用 XML（`pugixml`，**不使用 JSON**），界面文案预留 `Tr(key, fallback)` 与 `{0}`/`{1}` 占位符，音频引擎已定 `BASS`，不引入 `spdlog`。
>
> 先把第 7 节 Python 脚本保存为 `tools/make_skin_fixture.py` 生成六个测试包。按第 1 节目录划分建立 `future_core` 与 Windows 预览目标 `SkinViewer`，使用 C++17 完成布局、命中、诊断和 XML 导出（`--dump-xml`），再接 `miniz`、`pugixml`、WIC、D3D 11.1+ / D2D 1.1+/1.3 / DirectWrite 3+。M1 不依赖音频库和标签库。交付时给出改动摘要、构建与测试命令、实际运行结果、剩余问题和下一步任务。
