# 均衡器与音频设备

[阶段计划](PLAN.md)　[设置逐项对照](SETTINGS_DIFF.md#device)　[验证记录](#verify)

**M9 音频核心已经接入，M10 均衡器控制已接入。** 本文记录 Windows 参考行为、本机试验和建议方案。当前播放器已统一使用 Float32 解码源和 BASSmix 输出流，BASS_FX 均衡、预设、前置、基础声道矩阵、跟随输出设备的重采样、平衡和立体声环绕已经进入核心链路及均衡器面板。已接入设备页和主面板的手动切换命令，真实外设切换仍待验收。

## 现有基础

- [播放器](../src/audio/Player.cpp)使用 Float32 解码源和 BASSmix 输出流播放本地文件或内存中的 ZIP 成员，已有音量、静音、曲目回放增益、CUE 相对进度、均衡器、平衡、环绕、矩阵和重采样。BASS_FX 的 macOS arm64 动态库已纳入依赖和 App 打包。
- [设备监听](../src/macos/Playback.mm)跟踪默认输出、所选设备的在线状态和设备列表。跟随系统时，默认输出改变后延迟 300 毫秒复查原设备，再决定是否切换。原设备离线则停止。主动切换到另一个可用输出与耳机断连要分开测试。尚未验证蓝牙断开瞬间是否会短暂外放。
- [皮肤解析](../src/macos/SkinPanel.mm)已有均衡器按钮、十段滑块、前置、平衡和环绕。[皮肤控制器](../src/macos/SkinController.mm)和[右键菜单](../src/macos/PlayerMenus.mm)共用启用状态、预设、重设和环绕命令。[音频设备页](../src/macos/SettingsWindow.mm)按 dev 布局提供 BASS 软件输出缓冲和重采样设置。硬件缓冲帧数只读。
- 播放速度使用 `BASS_FX_TempoCreate` 创建解码源的 Tempo 流，速度范围为 0.25 至 4.0 倍，音高属性固定为零。Tempo 流先进入 BASSmix，再经过均衡器、平衡和环绕处理。播放位置继续按源音频时间轴计算，修改速度时直接更新当前 Tempo 流，不重开歌曲。

## 播放缓冲与视觉取样

- 设备页的「输出缓冲」接入 [`BASS_CONFIG_BUFFER`](https://www.un4seen.com/doc/bass/BASS_CONFIG_BUFFER.html)，控制新建 HSTREAM 的软件播放队列。BASS 默认值和本项目设置默认值都是 500 毫秒，界面范围为 100 至 5000 毫秒，步长为 50。它不对应应用分配的同等大小 PCM 数组，也不是 macOS 的硬件设备缓冲。`BASS_SetConfig` 只影响之后创建的播放流，正在播放的流要到重新创建时才会使用新值。
- 前置增益和均衡器直接挂在最终播放流的 BASS_FX 效果链上。BASS 拉取数据时就地处理，不需要应用等待 500 毫秒后再集中计算。
- 音量滑块按线性振幅映射，数值限制在 0 至 100 后除以 100。启用回放增益时再乘相应的线性系数，静音时为零，结果写入播放流的 `BASS_ATTRIB_VOL`。
- 视觉效果不应读取或复制完整播放缓冲。后续在最终混音流后增加轻量 DSP 取样，把交错 Float32 写入固定容量的单生产者单消费者环形缓冲。音频线程只做复制和索引更新，不分配内存、不加锁、不等待。视觉线程按 30 或 60 Hz 取最近一段数据，频谱可使用 2048 或 4096 点 FFT，波形只取当前窗口并下采样。
- 因此视觉帧率和播放缓冲时长相互独立。60 Hz 只表示每约 16.7 毫秒刷新一次画面，不要求在每帧内处理完 500 毫秒音频。分析线程落后时丢弃旧窗口，保留最新数据，不能阻塞播放。
- 当前代码没有 `vector<vector<float>>` 的主音频缓冲。十段均衡使用 `std::array<float, 10>`，环绕延迟使用一维 `std::vector<float>`，下混矩阵使用连续的一维数组。未来视觉取样也沿用交错的一维 Float32 环形缓冲。

## 均衡器面板与主面板右键菜单

参考 Windows `dev` 的 [预设表](https://github.com/Ginkgo-Biloba/ttplayer/blob/dfc1d020963c7a86d29fd46e91e22c5cae6c2e6b/src/app/player_app.cpp#L124-L139)、[面板命令](https://github.com/Ginkgo-Biloba/ttplayer/blob/dfc1d020963c7a86d29fd46e91e22c5cae6c2e6b/src/app/player_app.cpp#L2448-L2539)、[主菜单](https://github.com/Ginkgo-Biloba/ttplayer/blob/dfc1d020963c7a86d29fd46e91e22c5cae6c2e6b/src/app/player_app.cpp#L2806-L2820)和 [Sonic 原版状态分析](../../TTPlayerRebuild/docs/ORIGINAL_EQUALIZER_IMPLEMENTATION_ANALYSIS.md)。以下编号沿用本项目[菜单资源](../resources/Menus/Player.json)。

| 入口 | Windows 行为与 macOS 对接建议 |
| --- | --- |
| 查看 → 均衡器，32101 | 只开关面板。关闭面板、换肤或切换迷你模式都保留声音效果 |
| 均衡器 → 启用均衡器，32300 | 控制十段和前置，勾选与面板同步。按 Sonic，关闭时禁用这些滑块，平衡和环绕仍独立可用 |
| 推荐、流行、摇滚等十三个预设与自定义，32301、32303…32315、32302 | 主面板和独立均衡器窗口都平铺预设。两处共用同一套命令和状态，预设不显示图标。删除从文件加载和保存到文件，旧配置编号仍可读取 |
| 分类，32401 至 32412 | 删除菜单入口。macOS 初版不提供分类曲线选择，避免保留无法操作的菜单项 |
| 重设均衡器，32305 | 清零十段与前置，保留平衡与环绕。按原版保留已存的自定义曲线，关闭时重设仍保持关闭 |
| 可选类别、从文件加载、保存到文件 | 删除。macOS 只保留推荐配置、自定义、重设和环绕，均衡器曲线不导入导出文件 |
| 环绕，32250 | 旧菜单名含「杜比」。`dev` 为立体声扩展，建议称「环绕音效」，不宣称杜比解码或多声道输出 |

### M9 与 M10 已接入的状态与声音处理

1. 十段中心频率为 31、62、125、250、500、1000、2000、4000、8000、16000 Hz。前置与各频段范围均为 −12 至 ＋12 dB。选择预设只替换十段，保留前置。`dev` 拖动时自动启用并转为自定义，选择「自定义」只改标记。自定义曲线与当前曲线分开保存，关闭后再次启用会恢复关闭前的配置。
2. 全局 `TTPlayer.xml` 保存 `Equalizer/Profile`（−2 关闭、−1 自定义、0 推荐，旧文件中的 1 至 12 分类值仅作兼容读取）、`ProfileLast`、`Current`、`Custom`、`Surround` 及 `Player/Balance`。曲线写为 `前置:频段1,频段2,…,频段10`。皮肤旁只存面板位置和显隐。关闭前记住配置，恢复时取回原配置。按原版，预设下首次调节先进入自定义，后续滑块通知再更新 `Custom`。拖动取消要恢复原值和原配置。
3. [Windows 音效实现](https://github.com/Ginkgo-Biloba/ttplayer/blob/dfc1d020963c7a86d29fd46e91e22c5cae6c2e6b/src/audio/bass_engine.cpp#L1346-L1388)使用 BASS_FX 扩展的 `BFX_PEAKEQ`，带宽一倍频程。每段加上前置后限制在 ±15 dB，中心频率达到奈奎斯特频率的 95％ 时该段增益归零。相邻滤波器会叠加，整条曲线的增益随频率变化。macOS 菜单恢复十三个内置预设和自定义，主面板与独立均衡器窗口都平铺预设，不提供文件导入导出。
4. **初版建议使用 BASS_FX 的 `BFX_PEAKEQ`。** 原因是 `dev` 已采用这条路径，BASS_FX 官方也提供 macOS 版本，十段滤波的 CPU 成本很低。它属于 BASS 官方扩展，不是用户可加载的 Winamp DSP 插件。需要把对应的 macOS 动态库和头文件按 arm64 目录纳入发行包，并固定版本。前置通过[独立音量效果](https://www.un4seen.com/doc/bass/BASS_FX_VOLUME_PARAM.html)乘以 `10^(dB/20)`，不再把前置叠加到每一个频段。`BFX_PEAKEQ` 的中心频率用 Hz，带宽用倍频程，增益按 dB 传递。十段均衡只是界面预设，不能当成 BASS 的频率限制。保留原有回放增益、播放器音量和静音，各只计算一次。低采样率跳过无效频段，保留其设置。需用同一组测试信号对比 Windows `dev` 和 macOS 的频响、削波和整条预设曲线。
5. 平衡滑块 −10 至 ＋10 映射到全局 −100 至 ＋100。立体声播放通道可用 [BASS_ATTRIB_PAN](https://www.un4seen.com/doc/bass/BASS_ATTRIB_PAN.html)，解码流与超过两声道的流不能直接靠它实现。当前环绕不是杜比解码，也不是 BASS_FX 的独立环绕器，而是最终双声道 Float32 流上的自定义 BASS DSP。它把左右声道转换为中侧信号，按 0 至 16 档把侧声道宽度扩大到最多 1.65 倍，并将侧声道放入约 8 毫秒的一维延迟环，再以最多约 28％ 的比例混回左右声道。零档不创建 DSP，多声道输出不启用这段处理，定位、换曲和关闭流时清空延迟。
6. M10 已按 [Sonic 滑块行为](../../TTPlayerRebuild/docs/EQUALIZER_RECOVERY.md)接入面板和菜单。拖动时实时更新声音，松开后保存。方向键微调，Escape 只取消当前拖动。入口不重复放回「设置 → 播放」。类别曲线、文件加载和保存已删除。

## 音频设备页

对照 [Windows 设备页 260](https://github.com/Ginkgo-Biloba/ttplayer/blob/dfc1d020963c7a86d29fd46e91e22c5cae6c2e6b/src/app/options_dialog.cpp#L2895-L2948)。页面已按紧凑单页接入，上半部分排列选项，下半部分显示所选设备信息。硬件缓冲只读，具体字段见[逐项进度](SETTINGS_DIFF.md#device)。

| 条目 | Windows `dev` | macOS 建议 |
| --- | --- | --- |
| 输出方式 | 共享、WASAPI 独占 | 首版共享输出。只有一个模式时不占一行 |
| 输出设备 | 按输出方式枚举，主面板另有共享设备菜单 | 「跟随系统」加可用设备。主面板「音频输出设备」与设置页共用设备列表、勾选和切换命令 |
| 播放缓冲 | 100 至 5000 毫秒，步长 50，默认 500 | 沿用范围与默认值。改变后新建播放流生效 |
| 设备缓冲 | Windows 可设置最终输出设备缓冲 | 不提供设备缓冲输入框，设备信息表只读显示缓冲帧数 |
| 输出声道 | 源输入、单声道、立体声，默认源输入 | 沿用。选择立体声时支持多声道下混 |
| 标准化矩阵 | 默认关，指定单声道或立体声时可用 | 沿用。控制声道相加后的峰值，与曲目回放增益分开 |
| 重采样率 | 默认源输入，另有 11 档 | 合并启用开关与采样率。另有「跟随设备」，查询失败时回退源输入 |
| 品质 | 线性、8、16、32、64 点 sinc，默认 16 点 | 对应 [BASS 重采样质量](https://www.un4seen.com/doc/bass/BASS_ATTRIB_SRC.html)。选择「源输入」或「跟随设备」时灰显，但保留上次选择 |
| 属性表 | 设备、接口、默认状态、格式、扬声器、延迟及驱动信息等 | 随输出设备下拉框显示选定 Core Audio 设备的名称、UID、标称采样率、输出声道和缓冲帧数。不可读的属性显示「—」 |

`dev` 固定采样率为 8000、11025、16000、22050、24000、32000、44100、48000、64000、88200、96000 Hz。macOS 沿用这 11 档，默认选「源输入」，另有「跟随设备」。源输入只表示不主动指定转换率，系统输出仍可能重采样。`dev` 未提供 Sonic 的 PCM 模式、强制位深和抖动控件，建议先不开放这三类。不恢复全文件缓冲或第三方 DSP 插件。

### macOS 可补充的能力与边界

- **按设备 UID 恢复。** [BASS_DEVICEINFO](https://www.un4seen.com/doc/bass/BASS_DEVICEINFO.html)在 macOS 的 `driver` 对应 Core Audio UID。跟随系统单独保存，手选设备保存 UID，启动、插拔时重新映射到 BASS 编号。不按名字或上次枚举顺序恢复，不修改系统默认输出。
- **断连保护。** 跟随系统时，原设备仍在线的主动切换允许继续播放。指定设备时忽略无关的默认输出变化。目标设备消失、启动时找不到或初始化失败时，停止并取消切歌，保留指定 UID，不标为坏歌，不改用其他输出。重新连接后由用户手动播放。需验证系统自动改路由和应用收到通知的时间差。
- **显示真实设备信息。** 通过 [Core Audio 设备属性](https://developer.apple.com/documentation/coreaudio/audiohardwaredevice)按可读性展示输出连接类型、当前与支持的采样率、输出声道、缓冲帧数和延迟。沿用项目的 HAL 属性查询。共享模式下不主动改硬件频率。[BASS_Init](https://www.un4seen.com/doc/bass/BASS_Init.html)传入 44100 不等于设备已切到 44.1 kHz。
- **分开三种缓冲概念。** [BASS 播放缓冲](https://www.un4seen.com/doc/bass/BASS_CONFIG_BUFFER.html)影响新播放流和效果调整响应。最终设备缓冲不能用 [BASS_CONFIG_DEV_BUFFER](https://www.un4seen.com/doc/bass/BASS_CONFIG_DEV_BUFFER.html)在 macOS 直接设置。设备更新周期可能间接影响系统缓冲，但会受系统取整和设备限制，不把它伪装成毫秒设备缓冲设置。单个缓冲的时长也不等于端到端延迟。
- **独占另行验证。** Core Audio 提供 [Hog Mode](https://developer.apple.com/documentation/coreaudio/kaudiodevicepropertyhogmode)。属性可写只说明能尝试申请。独占所有权、实际输出格式和逐位一致要分别验证，首版不改系统设备状态。

### 生效时机与混音

`dev` 页面写着设备等更改下次播放生效，但[保存逻辑](https://github.com/Ginkgo-Biloba/ttplayer/blob/dfc1d020963c7a86d29fd46e91e22c5cae6c2e6b/src/app/player_app.cpp#L4024)会调用[设备切换](https://github.com/Ginkgo-Biloba/ttplayer/blob/dfc1d020963c7a86d29fd46e91e22c5cae6c2e6b/src/audio/bass_engine.cpp#L1158)，可能释放当前流。macOS 主面板菜单和设置页共用 `Device/OutputDeviceUID`，空字符串表示跟随系统。[切换命令](../src/macos/Playback.mm)记下当前曲目、位置和播放状态，释放旧输出后尝试重新打开。成功时恢复进度及播放或暂停状态，停止时不启动播放。旧版指定编号需手动重选一次，详见[存储规则](STORAGE.md#设置归属)。缓冲、声道和采样率设置在新建播放流时生效。属性表显示所选设备的信息。

首版所有曲目统一通过 [BASSmix 混音流](https://www.un4seen.com/doc/bassmix/BASS_Mixer_StreamCreate.html)和[混音矩阵](https://www.un4seen.com/doc/bassmix/BASS_Mixer_ChannelSetMatrix.html)，即使目标采样率和源采样率相同也保持同一条 Float32 链路，避免直放与混音两套时钟和效果行为分叉。「跟随设备」在打开歌曲或切换设备时查询所选 Core Audio 设备的标称采样率。仅在输出选择跟随系统时查询默认设备。设备在线但读取采样率失败时按源输入处理。手选设备与系统默认设备不同时，仍需改为查询实际选中的输出。源频率不同时由 BASSmix 完成采样率转换，质量通过源流的 `BASS_ATTRIB_SRC` 设置，创建前用 `BASS_CONFIG_SRC` 设定默认值。BASS 支持线性、8、16、32、64 点 sinc，初版默认 16 点。只有用户明确选择固定采样率时才使用固定目标频率，避免 Core Audio 和应用重复重采样。对照 [Windows 混音实现](https://github.com/Ginkgo-Biloba/ttplayer/blob/dfc1d020963c7a86d29fd46e91e22c5cae6c2e6b/src/audio/bass_engine.cpp#L1464)，5.1 下混左右各保留同侧前置，叠加约 0.707 倍中置和同侧后置，忽略低频效果声道。单声道取左右平均。标准化时每行除以该行系数绝对值之和与 1 的较大值。`dev` 的矩阵在选择「立体声」或「单声道」时才建立，顺序基本正确。输出仍是「源输入」且原文件是多声道时，它的环绕 DSP 假定双声道，不能直接照搬。macOS 应在最终输出已经确定为立体声后再施加平衡和环绕，单声道只施加适合单声道的处理，多声道源输入则先旁路这两项或明确要求下混。以实际通道顺序验证，不仅凭声道数推断布局。定位时清掉旧缓冲，按已播放位置计算时间，避免解码预读造成提前切歌。

<a id="verify"></a>
## 验证记录与验收

| 范围 | 结果及尚缺证据 |
| --- | --- |
| 本机独立无声试验 | arm64、BASS 2.4.18.3、BASS_FX macOS arm64、无输出设备、浮点双声道。单段 BFX_PEAKEQ ＋6 dB 频响测试通过，BASSmix 44.1 kHz 转 48 kHz 及六声道矩阵测试通过。仅验证库能力和核心链路，未做真实扬声器听测 |
| 本机只读设备查询 | 默认输出 UID 在 BASS 中匹配一项。设备当时为 44.1 kHz、双声道、512 帧，每缓冲约 11.61 毫秒。BASS 播放缓冲读值 500 毫秒。独占属性报告可写，未申请独占，未修改设备 |
| 输出设备 | [无声测试](../tests/output.mm)覆盖同名设备、编号变化、冷启动缺失、播放与暂停时离线、取消错误切歌、重连和采样率读取。另用无效编号验证 BASS 初始化失败。本机两台输出的 UID 已通过 Core Audio 反查核对。使用合成静音 WAV，在实际默认设备上分别验证跟随系统和指定同一 UID，两种方式均能播放、暂停和恢复 |
| 已有回归测试 | arm64 Release 的 `dependencies` 与 `playback` 通过。[依赖测试](../tests/dependencies.cpp)覆盖六声道 44.1 kHz 到立体声 48 kHz 的前左、前右和中置脉冲，尚未覆盖整套矩阵 |
| M9 已验 | `audio_core` 覆盖 BASS_FX 版本、单段峰值响应、44.1 kHz 到 48 kHz 重采样、六声道到立体声矩阵、Float32 播放器链路、十段均衡、前置、平衡、环绕和暂停恢复。预设 XML 往返、真实扬声器听测、低采样率边界和整套矩阵仍待后续补充 |
| M10 已验部分 | 内置及 TT601 皮肤上核对滑块、菜单勾选、启用恢复、预设、重设、环绕、换肤和 XML 往返。蓝牙断连、USB 拔插和系统默认变更仍待实机验收。未做真实扬声器听测或独占验证 |
