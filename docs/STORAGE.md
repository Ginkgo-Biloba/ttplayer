# 文件与设置

[回到总览](../README.md)　已确定使用 UTF-8 明文 XML、绝对歌曲路径和皮肤独立配置。目前已实现模式标记、外观、音量、静音、播放模式、均衡器状态与皮肤窗口显隐设置，列表按下文的第一版格式保存。M7 可编辑项详见[逐页核对表](SETTINGS.md)。

## 运行目录

绿色版交付一个文件夹。`TTPlayer.app` 内仅放随应用发布的只读资源。其余数据与应用同级，不再套一层数据目录。

```text
TTPlayer/
├── TTPlayer.app/
│   └── Contents/
│       ├── MacOS/TTPlayer
│       ├── Frameworks/
│       └── Resources/
│           ├── TTPlayer.icns
│           ├── Icons/
│           ├── Skin/Default.skn
│           └── Presets/
├── Portable.ini
├── TTPlayer.xml
├── Skin/
│   ├── Default.xml
│   ├── Classic.skn
│   └── Classic.skn.xml
├── PlayList/
│   ├── 0000.xml
│   └── 0001.xml
├── Lyrics/
├── Profile/
└── Cache/
```

| 启动条件 | 处理约定 |
| --- | --- |
| 应用旁有 `Portable.ini` | 以应用所在文件夹为数据根目录。标记可为空，随绿色版一起发布 |
| 应用旁无标记 | 使用 `$HOME/Library/Application Support/TTPlayer/`，缓存用 `$HOME/Library/Caches/TTPlayer/` |
| 已识别绿色目录但不可写 | 明确提示无法保存，保留已有内容，不静默切换配置 |
| 应用处于系统隔离转移位置 | 原目录的标记可能不可见。验证可访问性并说明移动完整文件夹的恢复办法，避免误判首次启动 |
| 更新应用 | 只替换 `TTPlayer.app`，不覆盖用户配置、播放列表、皮肤与歌词 |

开发版位于「文稿」时，程序启动会检查应用旁的 `Portable.ini` 并读取绿色目录下的设置、皮肤和列表。macOS 可能要求访问「文稿」，详见 [Apple 文件和文件夹访问说明](https://support.apple.com/zh-cn/guide/mac-help/mchld5a35146/mac)。拒绝访问时，目录检查或配置读写可能失败。开发阶段保持目录和权限处理不变。

统一通过应用包 URL 与系统目录 API 定位数据，启动时解析一次。不要依赖终端当前目录或可执行文件所在的 `Contents/MacOS`。窗口中的「在访达中显示」和应用菜单中的「打开数据目录」指向同一位置。

`TTPlayer.xml` 根元素的 `MacAppearance` 属性记录外观。值为 `system`、`light`、`dark`，缺失时跟随系统。已损坏、根元素不符或带 DTD 的文件保留原样，并显示提示。

## 设置归属

| 数据 | 保存位置和优先级 |
| --- | --- |
| 程序默认值 | C++ 成员初始值或构造函数。逐项核对重制版，不维护第二套完整 XML 默认模板 |
| 全局选项 | `TTPlayer.xml`。包括外观模式、当前皮肤、音量、播放模式、播放位置、视觉类型和帧率 |
| 音频输出 | `TTPlayer.xml` 的 `Device/OutputDeviceUID` 保存 Core Audio UID，空字符串表示跟随系统。没有新字段时，旧 `OutputDevice` 缺省或为 0 仍跟随系统。旧版正整数编号无法确认原设备，需手动重选一次，保存时移除旧字段 |
| 窗口透明度和置顶 | 全局 `TTPlayer.xml` 的 `Player` 节点保存 `AlphaPercent`、`OpaqueWhenActive`、`TopMost`、`TopMost2`、`LyricTopMost` 和 `LyricTopMost2`。普通与迷你歌词分别记忆独立置顶状态，默认均为关。激活时的临时不透明和随主窗置顶的实际层级不写回。皮肤旁的 XML 不覆盖这些值 |
| 视觉和全屏 | `TTPlayer.xml` 中的 `visual` 保存类型、帧率、逻辑像素档、频带、峰值开关、示波点数及线宽。`fullscreen` 保存显示模式、渲染比例和歌词设置。布局用 `rel_` 和 `pct_` 加 `all`、`star`、`spec`、`wave`、`album` 分别记忆。启用统一布局不覆盖各效果的值 |
| 视觉配色 | 先读皮肤包内的 `Visual.xml`，再用皮肤旁 XML 的 `Visual` 节点覆盖配色及示波消逝速度 |
| 全局颜色 | 桌面歌词、全屏歌词等不随皮肤切换的用户颜色写回 `TTPlayer.xml` |
| 内置皮肤 | 应用资源中的 `Default.skn` 提供基准，用户覆盖写入外部 `Skin/Default.xml` |
| 外置皮肤 | `Skin/Classic.skn` 对应 `Skin/Classic.skn.xml`。窗口歌词、列表字体、行高与配色、视觉配色、窗口位置按皮肤分别保存 |
| 系统外观 | 跟随系统、浅色或深色，只影响原生窗口、菜单、标准控件。切换外观不改写皮肤位图或歌词颜色 |

沿用历史字段名，例如 `HilightColor`。原始样例见 [Classic.skn.xml](../../TTPlayer-5.7.23/Skin/Classic.skn.xml) 与 [Default.xml](../../TTPlayer-5.7.23/Skin/Default.xml)。视觉配置按[重制版的分层规则](../../TTPlayerRebuild/docs/VISUALIZATION_RECOVERY.md)逐字段合并，皮肤旁的 XML 不保存全局 `Type` 和 `FramesPerSec`。

### 设置面板写入范围

- 均衡器状态保存在全局 TTPlayer.xml 的 Equalizer 节点。Profile 为 −2 表示关闭，−1 表示自定义，0 至 12 对应十三个内置预设。ProfileLast 用于关闭后恢复。Current 和 Custom 使用「前置：十段频段」格式，Surround 保存 0 至 16 档。Player/Balance 保存 −100 至 ＋100 的平衡值。皮肤 XML 只保存均衡器窗口位置和显隐，不保存声音参数。
- 播放列表两栏的分隔条位置沿用全局 `TTPlayer.xml` 的 `Histroy/SplitOnLists`。值为左栏宽度，默认 55 个逻辑点，零表示收起，松开鼠标时保存。窗口缩小时临时限制宽度，给分隔条、按需出现的滚动条和至少 24 点的文件区留出空间。窗口变宽后恢复原宽度。所有皮肤统一绘制 1 个逻辑点宽的竖线，保留 5 个逻辑点的拖动范围，去掉渐变、箭头和分隔条图片。
- 全局 `TTPlayer.xml` 中，`General/StartupMinimize` 保存启动最小化，`General/Snap_Windows` 保存吸附开关（`0x10000`）与距离（低 16 位，单位为逻辑点），`Histroy/LastActivePage` 保存上次打开的主页面，`PlayList/EnableDragDrop` 和 `PlayList/TitleNumber` 保存拖动排序与序号。播放模式、音量和会话保存在 `Player`。自动播放、续播、遇错停止、连续播放间隔、播放速度和回放增益选项保存在 `Playback`。`Speed` 保存当前 0.25 至 4.0 倍的播放速度，`SpeedCustom` 保存上次输入的自定义倍率，切换预设不会覆盖它。播放速度使用 BASS_FX Tempo 进行变速不变调。`ReplayGainMode` 为 0 关闭、1 音轨、2 专辑，`ReplayGainPreamp` 保存前置增益。曲目标签每次开歌重新读取，不缓存到播放列表 XML。
- 当前皮肤旁的 XML 中，`PlayList` 保存 `Font` 和七项颜色。改动只更新对应字段，保留同一文件中的窗口显隐和其他内容。选择皮肤时只预览，点击「应用皮肤」才更新全局皮肤名。
- 灰色控件不写入。浏览设置时不会生成整套默认节点。关闭时记录主页面，正常退出或点击「全部保存」时同时保存列表与播放状态。

### 启动与回退

M3 已实现包选择、记忆和回退。主动换肤时，`TTPlayer.xml` 中 `Skin` 节点的 `PackageName` 属性保存外置文件名或内置标识 `<Default_Skin>`。启动回退不会重写上次选择，外置包恢复后可再次加载。运行中选到坏包会提示并保留当前皮肤。M4 只在用户切换窗口时更新实际皮肤旁的 XML，在 `Player` 节点分别保存 `PlayListVisible`、`EqualizerVisible` 和 `LyricVisible`。全局 `Player` 节点保存 `Volume`、`Mute`、`PlayMode`、迷你模式的 `LyricVisible2` 和 M5 的时间显示选项 `ShowElapsedTime`。列表字体、七种颜色和行高倍数 `RowHeightMultiplier` 保存在对应皮肤 XML 的 `PlayList` 节点。窗口布局的保存和恢复规则见下文。

1. 用 C++ 默认值构造设置，读取全局 XML 中有效字段。缺字段保留默认值。
2. 校验所选皮肤包、皮肤 XML 与主窗口区域，确定实际加载的皮肤。
3. 包不可用时回到内置皮肤，重新建立颜色、字体、窗口位置及可见性基准。不要先套用失效皮肤的 XML。
4. 只加载实际皮肤对应的个性化配置。缺失、损坏或字段不全时按字段回退。保留无关全局设置。
5. 读取和预览期间不写回配置。修改时保存相应字段。正常退出时先保存列表，再将已接入的播放状态、音量、静音、播放模式、时间显示、迷你模式和窗口显隐一并写入全局配置，保留未处理的字段。回退时不改写失效的皮肤名和对应的皮肤配置。

### 皮肤窗口布局

原版 [TTPlayer.xml](../../TTPlayer-5.7.23/TTPlayer.xml)、[TT601 的配置](<../../TTPlayer-5.7.23/Skin/TT601 for 5.0.1.skn.xml>) 和 [Default.xml](../../TTPlayer-5.7.23/Skin/Default.xml) 中的 `Player` 节点均有窗口坐标。全局和皮肤配置中的样例值并不完全相同。macOS 参考 Sonic 的 [PersistWindowState 和 RecoverSavedWindowLayout](../../TTPlayerRebuild/src/ui/player_window.cpp) 及[皮肤读写](../../TTPlayerRebuild/src/settings/settings.cpp)。

| 窗口 | 普通模式 | 迷你模式 |
| --- | --- | --- |
| 主面板 | `PlayerWnd` | `PlayerWnd2` |
| 窗口歌词 | `LyricWnd` | `LyricWnd2` |
| 播放列表 | `PlayListWnd` | 沿用普通模式的记录 |
| 均衡器 | `EqualizerWnd` | 沿用普通模式的记录 |

- 全局 `Player/SkinScale` 保存用户选择的皮肤百分比，默认 100。旧版自定义值取最近的可选档位，距离相同取较小档位。全局和皮肤旁的 `Player/LayoutScale` 记录保存坐标时的比例，旧布局按 100 读取。换肤或重启时按比例之比换算尺寸，避免重复放大。相接的面板按原贴边关系移动，分离的面板独立保留左上角，再按可用屏幕范围校正。
- 四个整数依次表示左、上、右、下边界，按主屏左上角和 macOS 逻辑点记录，向右、向下为正。负坐标合法。读取时校验各字段，损坏、空矩形或缺失按字段回退。主面板和均衡器沿用皮肤尺寸，带拉伸区域的播放列表和歌词窗可恢复有效尺寸。
- 调整大小后松开鼠标即保存边界。普通模式从 `PlayListWnd` 和 `LyricWnd` 恢复宽高。迷你歌词从 `LyricWnd2` 恢复左上角和宽度，高度始终取当前皮肤的迷你主窗高度。切换模式时各自保存，互不覆盖。
- 正常启动时，全局配置的皮肤名必须与实际载入的包一致，才优先采用全局坐标。无有效值时读实际皮肤旁的 XML，最后按皮肤定义摆放。内置使用 `Skin/Default.xml`，外置使用 `Skin/文件名.skn.xml`。外置皮肤缺失时，内置回退不会覆盖缺失包的全局坐标。
- 切换皮肤时保存原皮肤布局，读取目标皮肤的独立配置，并将目标包名及其坐标一起写回全局配置。拖动结束、普通与迷你切换、全部保存、正常退出均保存布局。隐藏窗口仍保留位置，显隐独立记录。位置恢复和屏幕边界处理见[窗口规则](ARCHITECTURE.md)。
- 主菜单用全局 `Player/DesktopLyrics` 和 `Player/DesktopLyricsLocked` 分别记录桌面歌词模式和锁定状态。锁定只在桌面模式下忽略鼠标事件。
- 桌面歌词位置使用全局 `Player/DesklrcWnd`，与两套窗口歌词及皮肤包分开。当前保留已有值，M14 实现桌面歌词时按独立窗口校正，禁止写入皮肤 XML。

## 播放列表格式（版本 1）

按[重制版列表存储](../../TTPlayerRebuild/src/playlist/playlist_store.cpp)和[全局设置](../../TTPlayerRebuild/src/settings/settings.cpp)的分工保存。列表目录里不设独立索引。全局 `TTPlayer.xml` 的 `Player` 节点用 `PlayLists` 记录列表数量，`ActiveList` 记录正在查看的文件编号。上次播放的绝对路径、子曲目和毫秒位置分别用 `PlayingFileName`、`PlayingFileSubTrack`、`PlayingTime` 保存。ZIP 内文件还匹配 `PlayingFileMember`。打开应用时优先在当前列表匹配上次播放文件，再检查其他列表。每张列表可有历史行，只有最后一首歌有毫秒进度。正常退出时播放或暂停的进度会保存，停止后为零，关闭文件时清空会话。自动播放默认关。自动播放和续播同时开启时，仅在启动时定位一次。找不到对应行时不会自动播放其他曲目。

```xml
<ttplayer MacAppearance="system">
  <Player PlayLists="2" ActiveList="1" PlayingFileName="/Volumes/音乐盘/示例.flac"
          PlayingFileSubTrack="0" PlayingFileMember="" PlayingTime="0" Volume="100" Mute="0" PlayMode="2"/>
  <Playback AutoPlay="0" ContinuePlay="0" StopWhenFail="0" TracksInterval="0" ReplayGainMode="0" ReplayGainPreamp="0"/>
  <Skin PackageName="TT601 for 5.0.1.skn"/>
</ttplayer>
```

每份编号文件的 `name` 是显示名称，`current` 是上次播放的行编号。正在播放或暂停的音源按列表和行编号实时高亮，停止后清除高亮。切换列表时优先恢复本次会话的文件焦点。只有历史位置时，滚动到该行但不选中。文件焦点和多选状态不写入 XML。

`PlayList/0000.xml` 的元素顺序即曲目顺序。下例中前两行是用户重复添加的同一首歌。第三行是 CUE 子曲目。

```xml
<?xml version="1.0" encoding="UTF-8"?>
<PlayList version="1" name="默认列表" current="2">
  <Track id="1">
    <Path>/Volumes/音乐盘/示例.flac</Path>
    <Title>示例</Title>
    <DurationMs>235680</DurationMs>
  </Track>
  <Track id="2">
    <Path>/Volumes/音乐盘/示例.flac</Path>
  </Track>
  <Track id="3">
    <Path>/Volumes/Music/专辑/整轨.cue</Path>
    <SubTrack>3</SubTrack>
  </Track>
</PlayList>
```

- **路径必须为绝对路径。** 所有添加入口执行同一规则。外接磁盘也保存完整挂载路径。拒绝将相对条目拼接到程序目录、列表目录或工作目录，不做盘符映射和迁移。
- 路径字段表示文件系统对象。CUE 保存索引文件绝对路径与子曲目标识。`SubTrack` 取 CUE 的音轨号，播放时按 `INDEX 01` 和下一轨起点计算边界。ZIP 保存压缩包绝对路径和 `Member` 成员名。成员只解到内存。
- 每行拥有独立身份。用列表编号和行编号恢复播放标记，避免仅靠路径选错重复行。
- 普通音频固定保存 `Title`、`Artist`、`Album`、`DurationMs`、`SampleRate`、`Bitrate` 和 `Channels`。用 `Tag` 元素及其 `name` 属性保存曲目号、日期、流派、专辑艺术家、碟号、作曲、备注和评分。标题格式需要的其他字段按需补读，保留此前已读的字段。空元素代表已读但没有值，缺少元素表示尚未读取。
- `revision` 记录文件编号、大小、修改时间和状态变更时间。按读取模式触发后台校验，普通音频在播放时也会检查。旧 XML 没有版本标记、缺基础字段、缺所需标签或文件变化时重读。只有在读取前后文件一致时才采用结果。重开后可从先前未写完的标签任务恢复，保存列表沿用同目录原子替换。离线或读取失败保留原缓存，CUE 和 ZIP 保留子项原有解析方式。
- 仅当启用「移到废纸篓」且用户确认时调用系统接口。按绝对路径去重，当前列表只清除成功移动的文件对应记录。普通 Delete 键仍只操作记录。
- 路径失效和 XML 损坏分别处理。默认保留离线条目。开启 `PlayList/IgnoreBadFiles` 后，启动时跳过不存在的路径和目录，权限不足等无法判断的情况保留。过滤保留行号标识，若跳过上次播放行则不续播。加载本身不改写 XML，之后播放、更新标签或编辑列表触发写回时，跳过的记录不会写回。损坏的列表保留原文件，不能用空列表自动覆盖。
- 启动按四位编号从零开始扫描，扫描范围按 `PlayLists` 限制在 100 至 1000 个编号。缺号继续扫描，损坏或不支持的文件跳过并原样保留。没有可用列表时新建默认列表。
- 列表名称允许重复。重命名、更新历史行和修改内容时在同目录原子替换对应文件。首个默认列表可重命名，不可删除。确认移除列表时删除对应的内部 XML，保留歌曲和导入时的外部文件。整理编号只向前移动到空位，跳过损坏文件和其他已占用的位置。
- 「添加列表」可导入本地 M3U 和 M3U8。优先按 UTF-8 读取，旧 M3U 可回退到 GB18030。相对条目按外部列表所在目录解析，入库后只存绝对路径。遵循「加载列表时忽略不存在的文件」，跳过网络地址，不加载 HLS。
- 「保存列表」用 UTF-8 带 BOM 原子写入 M3U8，按原顺序保留重复项、绝对路径、标题和秒数。CUE 音轨号和 ZIP 成员名另存为 `#TTPLAYER-SUBTRACK` 和 `#TTPLAYER-MEMBER` 注释，供本播放器重新导入。外部播放器可能忽略这些注释。
- 首次启动、重复名称、排序后重开、中间缺号、未知版本、中文与特殊字符、外盘离线都要覆盖。不读写 TTBL。

文件选择历史沿用 `TTPlayer.xml` 中的 `Histroy` 拼写。`SoundPath` 记录单个文件或多选目录，`Folder` 和 `CheckSubFolder` 只在确认文件夹选择后保存。拖入目录也复用递归开关。`Player/AutoSwitchList` 默认关闭。
