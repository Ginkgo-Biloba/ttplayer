# 文件与设置

[回到总览](../README.md)　已确定使用 UTF-8 明文 XML、绝对歌曲路径和皮肤独立配置。目前已实现模式标记、外观、音量、静音、播放模式与皮肤窗口显隐设置，列表按下文的第一版格式保存。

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
│   ├── Index.xml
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

第一阶段只保存 `TTPlayer.xml` 根元素 `ttplayer` 的 `MacAppearance` 属性。值为 `system`、`light`、`dark`，缺失时跟随系统。只在主动更改时写入。已损坏、根元素不符或带 DTD 的文件保留原样，并显示提示。

## 设置归属

| 数据 | 保存位置和优先级 |
| --- | --- |
| 程序默认值 | C++ 成员初始值或构造函数。逐项核对重制版，不维护第二套完整 XML 默认模板 |
| 全局选项 | `TTPlayer.xml`。包括外观模式、当前皮肤、音量、播放模式、播放位置、视觉类型和帧率 |
| 全局颜色 | 桌面歌词、全屏歌词等不随皮肤切换的用户颜色写回 `TTPlayer.xml` |
| 内置皮肤 | 应用资源中的 `Default.skn` 提供基准，用户覆盖写入外部 `Skin/Default.xml` |
| 外置皮肤 | `Skin/Classic.skn` 对应 `Skin/Classic.skn.xml`。窗口歌词、列表字体与配色、视觉配色、窗口位置按皮肤分别保存 |
| 系统外观 | 跟随系统、浅色或深色，只影响原生窗口、菜单、标准控件。切换外观不改写皮肤位图或歌词颜色 |

沿用历史字段名，例如 `HilightColor`。原始样例见 [Classic.skn.xml](../../TTPlayer-5.7.23/Skin/Classic.skn.xml) 与 [Default.xml](../../TTPlayer-5.7.23/Skin/Default.xml)。视觉配置按[重制版的分层规则](../../TTPlayerRebuild/docs/VISUALIZATION_RECOVERY.md)逐字段合并，皮肤旁的 XML 不保存全局 `Type` 和 `FramesPerSec`。

### 启动与回退

M3 已实现包选择、记忆和回退。主动换肤时，`TTPlayer.xml` 中 `Skin` 节点的 `PackageName` 属性保存外置文件名或内置标识 `<Default_Skin>`。启动回退不会重写上次选择，外置包恢复后可再次加载。运行中选到坏包会提示并保留当前皮肤。M4 只在用户切换窗口时更新实际皮肤旁的 XML，在 `Player` 节点分别保存 `PlayListVisible`、`EqualizerVisible` 和 `LyricVisible`。全局 `Player` 节点保存 `Volume`、`Mute`、`PlayMode`、迷你模式的 `LyricVisible2` 和 M5 的时间显示选项 `ShowElapsedTime`。颜色、字体和位置留待后续接入。

1. 用 C++ 默认值构造设置，读取全局 XML 中有效字段。缺字段保留默认值。
2. 校验所选皮肤包、皮肤 XML 与主窗口区域，确定实际加载的皮肤。
3. 包不可用时回到内置皮肤，重新建立颜色、字体、窗口位置及可见性基准。不要先套用失效皮肤的 XML。
4. 只加载实际皮肤对应的个性化配置。缺失、损坏或字段不全时按字段回退。保留无关全局设置。
5. 读取和预览期间不写回配置。换肤或退出时按正确的皮肤身份保存，不覆盖被移走皮肤的配置。

## 播放列表格式（版本 1）

`PlayList/Index.xml` 维护列表身份、显示名称、顺序及播放标记。`active` 和 `playing` 分别记录当前查看和最后播放的列表编号。每个列表可有一个 `current` 行编号，代表历史位置。只有当前播放或暂停的音源对应行才画实时箭头。编号按字符串处理，名称允许中文和重复，重命名不移动文件。

```xml
<?xml version="1.0" encoding="UTF-8"?>
<PlayLists version="1" active="0001" playing="0000">
  <PlayList id="0000" name="默认列表" current="2"/>
  <PlayList id="0001" name="我的收藏"/>
</PlayLists>
```

`PlayList/0000.xml` 的元素顺序即曲目顺序。下例中前两行是用户重复添加的同一首歌。第三行是 CUE 子曲目。

```xml
<?xml version="1.0" encoding="UTF-8"?>
<PlayList version="1">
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
- 每行拥有独立身份。用列表编号和行编号恢复播放标记，避免仅靠路径选错重复行。`Title`、`Artist`、`Album`、`DurationMs` 作为可选缓存。
- 路径失效和 XML 损坏分别处理。磁盘离线时保留原条目，按重制版处理播放失败。损坏的列表保留原文件，不能用空列表自动覆盖。
- 只保存发生变化的列表。在目标文件同目录暂存后原子替换。新增列表先写内容再更新索引。移除列表只更新索引，保留编号文件供恢复。索引完全缺失时会扫描编号文件，包括先前移除的列表。损坏或未知版本的索引禁止写入。
- 首次启动、重复名称、排序后重开、缺失索引、未知版本、中文与特殊字符、外盘离线都要覆盖。不读写 TTBL。

文件选择历史沿用 `TTPlayer.xml` 中的 `Histroy` 拼写。`SoundPath` 记录单个文件或多选目录，`Folder` 和 `CheckSubFolder` 只在确认文件夹选择后保存。拖入目录也复用递归开关。`Player/AutoSwitchList` 默认关闭。
