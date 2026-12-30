# 功能范围与行为对照

[回到总览](../README.md)　本文描述目标行为。实际完成情况见[阶段记录](PLAN.md)，对照链接指向同级工作区里的参考材料。

## 范围

| 模块 | 需要保留 | 对照依据 |
| --- | --- | --- |
| 播放器窗口 | 主窗口、迷你模式、播放列表、歌词、均衡器，窗口吸附、组合拖动、置顶和位置恢复 | [窗口拖动](../../TTPlayerRebuild/docs/WINDOW_DRAG.md)、[迷你皮肤](../../TTPlayerRebuild/docs/MINI_SKIN_LAYOUT.md) |
| 皮肤 | 内置默认皮肤、外置 SKN、BMP 颜色键、PNG 透明、控件层次、区域命中、换肤和回退 | [控件顺序](../../TTPlayerRebuild/docs/SKIN_PARSER_AND_COMPONENT_ORDER_AUDIT_20261011.md)、[回退规则](../../TTPlayerRebuild/docs/SKIN_STARTUP_FALLBACK.md) |
| 播放与列表 | 播放、暂停、停止、定位、音量、静音、五种播放模式、多列表、排序、查找、重命名、播放标记、重复项 | [播放顺序源码](../../TTPlayerRebuild/src/playlist/playback_order.cpp)、[播放标记](../../TTPlayerRebuild/docs/PLAYLIST_CURRENT_PLAYBACK_MARKER_20261013.md) |
| 文件导入 | 打开文件、打开文件夹、手动添加、向列表拖入多个文件或目录、CUE 分轨、ZIP 内曲目 | [导入规则](../../TTPlayerRebuild/docs/FILE_INTAKE_RECOVERY.md)、[CUE](../../TTPlayerRebuild/src/audio/cue_sheet.cpp) |
| 标签与音频 | 文件属性、标签编辑、嵌入封面、BASS 十段均衡、前置放大、预设和开关 | [标签编辑](../../TTPlayerRebuild/docs/TAG_EDITING_RECOVERY.md)、[均衡状态](../../TTPlayerRebuild/docs/EQUALIZER_RECOVERY.md) |
| 歌词 | 本地搜索与关联、LRC、逐字歌词、偏移、编辑、窗口歌词、桌面歌词、全屏歌词和歌词视觉同屏 | [本地源码](../../TTPlayerRebuild/src/lyrics/)、[逐字歌词](../../TTPlayerRebuild/docs/WORD_LYRICS.md)、[全屏交互](../../TTPlayerRebuild/docs/FULLSCREEN_LYRIC_DRAG.md) |
| 可视化 | 全局类型与帧率、皮肤独立配色、单击切换、双击全屏及对应选项、全屏显示器选择 | [视觉恢复](../../TTPlayerRebuild/docs/VISUALIZATION_RECOVERY.md)、[全屏恢复](../../TTPlayerRebuild/docs/FULLSCREEN_RECOVERY.md) |
| 系统交互 | 原生菜单和快捷键，媒体键、控制中心、菜单栏、隐藏与退出按 macOS 习惯适配 | [重制版媒体控制](../../TTPlayerRebuild/docs/SMTC.md) |

没有逐项列出的离线功能仍按重制版盘点。尤其是格式转换、ReplayGain、多语言和额外非 osu! 视觉效果，实施前核对源码、依赖和验收样例。暂不承诺所有 Windows 编解码格式都能直接播放。

## 文件夹与拖放

根据[导入行为记录](../../TTPlayerRebuild/docs/FILE_INTAKE_RECOVERY.md)，移植时应分别测试下列入口。

| 操作 | 要对照的行为 |
| --- | --- |
| 打开文件夹 | 恢复上次目录与「包括子目录」。取消时不修改历史、选项或列表 |
| 确认文件夹 | 先保存递归选项，再枚举并追加到活动列表，选中新增范围。空结果不改列表，重复导入保留重复行 |
| 播放中导入 | 外部拖放只添加文件，不自动起播，也不抢占正在播放的曲目。明确执行「打开文件」才替换并起播 |
| 拖到曲目行 | 按命中位置插入，保留拖入批次的顺序 |
| 拖到列表名称 | 追加到对应列表，不能误写到当前显示列表 |
| 拖到列表目录空白处 | 按重制版规则新建列表。多文件夹批次核对最后一个文件夹命名规则 |
| 遍历目录 | 区分直接选择文件与目录枚举。遵守子目录选项，避免符号链接循环，不擅自增加排序或去重 |

普通「打开文件」和「添加文件」分别核对清空、选中、起播规则。不要把已删除的 Windows 命令行打开逻辑用在拖放上。

## 播放模式

以下是关闭自动换表、没有播放跟随光标干预时的自然结束行为。按钮可用性和手动切歌单独检查。

| 编号 | 模式 | 自然结束 |
| --- | --- | --- |
| 0 | 单曲播放 | 停止 |
| 1 | 单曲循环 | 重播实际打开的曲目 |
| 2 | 顺序播放 | 下一首，列表末尾停止 |
| 3 | 循环播放 | 下一首，列表末尾回到开头 |
| 4 | 随机播放 | 跟随内部随机顺序，不改变界面上的行顺序 |

[播放模式对照](../../TTPlayerRebuild/docs/PLAYBACK_MODES_AUDIT_AND_FIXES.md)有历史版本。随机播放以[后续修订](../../TTPlayerRebuild/docs/RANDOM_PLAYBACK_ROUNDS.md)的现代系统分支作为移植建议。空表不选曲，单首重播，2 至 5000 首使用三轮滚动索引，5001 首起固定一份随机排列循环。测试自动换表时以内部轮次结束为准。

## 可视化编号

| Type | 名称 | 首版行为 |
| --- | --- | --- |
| 0 | 不显示 | 恢复皮肤背景 |
| 1 | 梦幻星空 | macOS 首版使用 Metal GPU 渲染，支持小窗和全屏。保留经典节奏 |
| 2 | 频谱分析 | 保留频段映射、平滑、柱宽、峰值、衰减和渐变 |
| 3 | 示波显示 | 保留原采样映射、竖线连接、模糊、余辉和颜色，首版没有点数选项 |
| 4 | 专辑封面 | 读取本地和内嵌封面，切歌时清除过期图像 |

暂停保留最后一帧，停止恢复背景，打开失败清除旧画面。右键菜单打开时动画继续。主面板、视觉全屏、歌词视觉同屏分别验收。仅保留一个「梦幻星空」菜单项。

## 明确差异

- 删掉在线服务、音乐窗、媒体库、osu!、更新器、网络歌词与封面、Discord。相关菜单、后台任务和设置一起删除。
- 使用 BASS 均衡器，不加载第三方 DSP，不扫描 Windows DLL，不移植插件工作进程。
- 使用明文 XML 与绝对路径，不实现 TTBL 转换、相对路径、路径映射或音乐迁移。
- 不注册文件关联，不接收 Finder 双击音频、Dock 文件投递、URL Scheme 或命令行播放请求。保留正常启动应用和应用内拖放。
- 高 DPI 跟随系统。皮肤支持 100％ 至 250％ 六档缩放，列表字号单独控制。视觉区域首版直接使用 Metal，不做 CPU 位图回退，独立高清效果由 GPU 管线承担。
- 首批压缩包按 miniz 的 ZIP 能力实现。其他压缩格式单独记录覆盖差异，不把 Windows 已支持的格式直接标为已完成。
