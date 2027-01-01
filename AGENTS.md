# TTPlayer-Rebuild Agent 工作约束

## 核心文档与参考

- **工程规格书**：`TTPlayer-Rebuild.md`（一切架构、功能、里程碑与格式以此为准）。
- **C++ 代码规范**：`CodeStyle.md`（East Const、奇偶嵌套大括号、指针左靠齐、2 空格缩进、禁匿名 `namespace`、`tt` 命名空间、`TT_` 宏前缀、成员 `snake_case` 无前缀、函数 `camelCase`、参数冲突加 `_in`）。
- **皮肤解析参考**：`SkinViewer.md` 是建议的皮肤查看器，覆盖了大部分皮肤解析功能和 DPI 切换。
- **行为参考实现**：`D:\Repository\Sonic853_TTPlayer`（反汇编还原，行为与原版几乎一致）。
  - **遇到任何未尽事宜或模糊行为，必须先询问用户，或优先查阅 `D:\Repository\Sonic853_TTPlayer` 对照确认；禁止凭感觉猜测或擅自修改需求。**
- **音频引擎参考实现**：`D:\Repository\MusicPlayer2`（同基于 `BASS` 音频库，可参考其播放、频谱、EQ、音频属性与标签处理）。

## 工程硬约束

- **目标平台**：Windows 10 1703+（Build 15063）x64，Windows SDK `10.0.19041.0`（`WINVER=0x0A00`、`_WIN32_WINNT=0x0A00`、`NTDDI_VERSION=NTDDI_WIN10_RS2`）。
- **字符集与字符串**：内部统一使用 **UTF-16**（`wchar_t` / `std::wstring` / `std::wstring_view`）；**禁止**使用 `_T` 宏和 `_t*` 泛型函数；Win32 / CRT 接口显式调用 `W` / `w` 版。
- **数据格式**：工程内部禁用 JSON（仅构建产物 `compile_commands.json` 除外）；配置、皮肤、播放列表、布局诊断（`--dump-xml`）统一使用 XML（`pugixml`）。
- **文件编码**：所有文本与源码文件使用 UTF-8 不带 BOM 编码，LF 换行。

## 本机构建与环境

- **构建工具**：先运行 `C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat`，再使用 `C:\appdata\cmake-4.5.2\bin\cmake.exe` + `-G Ninja`（注意：本机 VS 2019 实例注册缺失，勿用 Visual Studio 生成器）。
- **目录规范**：
  - 构建输出：`build/Debug`、`build/Release`（均开启 `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`）；日常开发默认仅构建与安装 Debug，Release 由用户手动构建。
  - 安装输出：`install/Debug`、`install/Release`（`install` 同步复制 `Skin/` 目录、所需第三方音频/标签 DLL 及 MSVC x64 运行时 DLL；Debug 版通过 `TT_DEBUG_SUFFIX=d` 安装 `*d.dll` 与 `ucrtbased.dll`）。
  - 第三方库：`C:\appdata\3rdparty\`（`x64-include`、`x64-lib`、`x64-bin` 已在 `PATH`）。
- **Python 环境**：`D:\AppData\PyEnv\amd64\`（`uv` 管理），仅用于 `tools/` 下的辅助脚本；**禁止自动装包**，缺库时提示用户安装。
- **临时文件**：所有临时文件放到 `workdir/`（不存在则创建），禁止使用系统临时目录。

## 沟通与语言要求

- 全程使用**简体中文**，中文语境使用全角标点与直角引号 `「 」` / `『 』`，英文引号用 `“ ”` / `‘ ’`，禁止在正文中使用直引号 `' "` 与波浪线 `~`。
- 先想清楚意图与不确定性：知道的与推测的分开说，不编造、不拍马屁、不写多余套话。
- 公式行内用 `\( \)`，独立块级前后留空行且 `$$` 独占一行。

## 网页风格

- **颜色**：主体以黑白灰为主，关键文字可使用颜色标注；**所有颜色必须通过 CSS 变量引用**（如 `var(--c-text-red)`），**禁止在样式规则中直接写颜色值**（如 `color: #c00`、`background: #fff`）。需要新颜色时，先在 `:root` 里添加对应变量（含 `light-dark()` 两个值），再引用变量。
- **图表**：优先用普通 HTML 表格；流程图/层次结构用嵌入 SVG（不指定字体，继承 `body`），过复杂时用等宽字体模拟画图。外部 JS 脚本需下载到本地引用。
- **样式**：字体通过 CSS 变量（`--font-body`、`--font-head`、`--font-mono`）统一引用；**不使用圆角**（无 `border-radius`）；不在 `h1`/`h2` 下方加 `border-bottom`，如需分隔则在段落上方加 `border-top`。可直接将样式作为字符串嵌入 HTML（参考 `D:\Repository\Future\style.css`）。
