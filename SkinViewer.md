# SkinViewer（M1）开发与真实皮肤兼容踩坑记录

本文档记录 `SkinViewer`（M1.1～M1.4）开发与实测 `Skin/` 目录下 13 个真实历史 `.skn` 皮肤时遇到的典型问题与已验证解决方案。**M2～M3 主程序渲染界面与皮肤切换同样依赖这套机制，后续开发务必遵守以下约定。**

---

## 1. `Skin.xml` 编码与历史非标准 XML 语法

1. **无声明 GBK 编码**
   * 许多早期皮肤（如 `Classic.skn`）的 `Skin.xml` 不带 `<?xml ... encoding="..."?>` 声明且内部为 GBK（`936`）字节流，直接交给 `pugixml` 会导致中文属性乱码或解析异常。
   * **解法**：统一经 `tt::core::decodeBytes`（`BOM -> 严格 CP_UTF8 -> 936 -> 950 -> 932`）解码为 UTF-16，再转为 UTF-8 传给 `pugixml`。
2. **属性引号缺空格与裸属性值**
   * 实测 `ShortEYE.skn`、`Blue.Dawn.skn`、`千千仿百度8默认皮肤.skn` 存在 `author="I-DiDi"url="..."`（引号间缺空格）以及 `interval=4`（属性值未加引号）等非标准写法。
   * **解法**：首次 `pugixml` 解析失败时，触发 `repairQuirkyXmlAttributes` 自动补齐空格与引号并重新解析，同时在诊断中记录 `XML_QUIRK_REPAIRED` 告警。

---

## 2. 窗口设计尺寸、坐标与节点命名

1. **`position` 是 `left, top, right, bottom`**
   * `Skin.xml` 中所有 `position` / `resize_rect` 均为 `left, top, right, bottom` 四元组，而非 `x, y, width, height`。
2. **主窗体与迷你窗常省略 `position`**
   * `<player_window>`、`<mini_window>`、`<desklrc_bar>` 通常只写 `image="..."` 而不写 `position`。
   * **解法**：`SkinRenderer::resolveDesignSize` 在 `win.bounds` 为空时，自动回退使用 `win.image` 解码后的像素宽高。
3. **桌面歌词栏标签名与图标属性差异**
   * 原版桌面歌词操作栏节点名为 **`<desklrc_bar>`**（而非 `<desktop_lyric_bar>`），内含 `list`、`settings`、`kalaok`、`lines`、`lock`、`ontop`、`return`、`close`、`zoomin`、`zoomout` 等按钮。
   * `<icon>` 控件有的皮肤写 `icon="TTPlayer.ico"`，有的写 `image="ttplayer.ico"`，加载器须同时兼容。

---

## 3. 控件切片与绘制规则（对照 `Sonic853_TTPlayer`）

1. **按钮与滑块 `thumb_image` 固定横向 4 态**
   * 按钮与滑块头 `thumb_image` 固定按 `Normal | Hover | Pressed | Disabled` 横向 4 等分（`width / 4`）。
   * XML 中的 `frame_count` 是悬停动画过渡帧数，**不是**静态切片数，切勿用 `frame_count` 或按 `3:1` 宽高比猜测切分，否则滑块圆点会出现重影。
2. **单帧 `<toolbar>` 不可纵向压扁**
   * 部分皮肤（如 `千千仿百度8默认皮肤.skn`）的 `<toolbar position="2, 5, 368, 20">` 高度为 `15px`，但 `playlist_toolbar.bmp` 实际高 `20px`。绘制单帧图时若原图高度大于 `position` 高度，须按原图高度绘制，否则文字图标会被压扁发虚。
3. **滑块 `fill_image` 居中原尺寸裁剪**
   * `fill_image` 不应拉伸填满控件整个 `bounds` 高度，而须以自身像素尺寸在控件矩形内**水平/垂直居中**，再根据滑块头中心位置做源矩形裁剪。
4. **均衡器 10 段自动展开与默认垂直方向**
   * `<equalizer_window>` 只写 1 个 `<eqfactor>` 模板，加载器须结合 `eq_interval` 按 `stride = width + eq_interval` 自动水平展开为 `eqfactor0`～`eqfactor9` 共 10 根滑块。
   * `<preamp>` 与 `<eqfactor>` 在未显式声明 `vertical` 属性时**默认均为垂直滑块（`vertical = true`）**。
5. **LED `number.bmp` 与 `<mode_*>`**
   * `number.bmp` 固定为 **12 格**（`0..9`、`:`、`-`）。
   * `mode_single` / `mode_loop` / `mode_slider` / `mode_circle` / `mode_random` 五个按钮坐标重叠，绘制与命中测试同一时刻仅激活当前模式对应的那一个。

---

## 4. 弹性布局 `align` 锚定与放大插值

1. **窗口拉伸增量锚定**
   * 当 `<playlist_window>` 或 `<lyric_window>` 的设计尺寸（`win_sz`）大于背景原图尺寸（`bg_sz`）时（例如 `TT601` 播放列表背景 `336×160`，窗口高度 `173`，增量 `+13px`），必须计算 `dw = win_sz.width - bg_sz.width`、`dh = win_sz.height - bg_sz.height`：
     * 含 `right` / `bottom` 锚定的控件（如右上角 `close`、底部 `toolbar`）按 `dw` / `dh` 平移（若同时含 `left`+`right` 或 `top`+`bottom` 则延展宽高）。
     * `<playlist>` 与 `<lyric>` 内容区同步按 `dw` / `dh` 延展宽高，避免底部出现多余空边。
2. **像素位图放大插值与附属配色**
   * 旧皮肤位图放大统一使用 **`D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR`**，避免线性插值导致点阵文字与边缘发糊。
   * 播放列表与歌词区配色从皮肤包内 `Playlist.xml` 与 `Lyric.xml` 读取。

---

## 5. 热换肤生命周期、DPI 重排与 Win32 控制台

1. **热换肤防悬空指针（Use-After-Free）**
   * 替换 `SkinModel` 释放旧模型前，必须先让所有宿主窗口执行 `setModel(nullptr, nullptr)` 解绑旧的 `SkinWindow const*`，**严禁**在更新模型期间触发 `redraw()`。
2. **动态切换 DPI / 缩放后重排吸附窗体**
   * 缩放倍数改变后，不能只原地修改各浮动窗口大小（否则会互相遮挡或裁剪），必须先更新各窗口像素尺寸，再以主面板为锚点重新计算 `Equalizer`、`Playlist`、`Lyric` 的吸附坐标，最后统一 `redraw()`。
3. **Win32 原生 Tab 控制台细节**
   * 承载表单控件的 `WC_TABCONTROLW` 必须置于 `HWND_BOTTOM`，父窗口需开启 `WS_CLIPCHILDREN`，防止 Tab 背景擦除下拉框。
   * 父窗口需响应 `WM_CTLCOLORSTATIC` 与 `WM_CTLCOLORBTN`，设置 `SetBkMode(hdc, TRANSPARENT)` 并返回 `COLOR_WINDOW` 画刷，消除标签和复选框周围的灰色底块。

---

## 6. 回归与调试工具约定

* **环境变量日志**：`TTPLAYER_LOG=level=info,flush=info,file=1` 控制惰性文件日志（Release 默认关闭、不建空文件）。
* **自动化测试命令**：
  * `SkinViewer.exe --headless --skin <skn> --dump-xml <out.xml>`：无界面校验解析与布局导出。
  * `SkinViewer.exe --smoke-swap 100`：真窗口群连续热换肤 100 次，核查 GDI/USER 句柄零泄漏。
  * `SkinViewer.exe --skin <skn> --scale 2.0 --screenshot <dir>`：WIC 导出各窗体 PNG 截图用于离线像素核验。
* **一键构建**：使用 `tools\build.cmd Debug`（自动执行环境初始化、编译、`ctest`、关闭残留进程与安装）。

---

## 7. 内置默认皮肤与 SVG 图标资源清单（M1.5）

所有内置资源通过 `SkinViewer.rc`（后续主程序 `TTPlayer.rc` 复用）以 `ICON` / `RCDATA` 编译进 EXE，运行期零外部依赖：

* **主图标**：`TT_IDR_APP_ICON`（`101`）→ `assets/app.ico`（6 尺寸）。
* **内置默认皮肤**：`TT_IDR_DEFAULT_SKIN`（`102`）→ `assets/default_skin.skn`（提取自 `<DEFAULT_SKIN>`），用于零皮肤启动兜底及第三方皮肤缺图逐项回退。
* **SVG 渲染与验收工具**：`tt::render::SvgRenderer`（Direct2D 1.3 `ID2D1DeviceContext5::CreateSvgDocument`）、`tools/svg_dump.cpp`（`SvgDump.exe`）及 `tools/preview_icons.py`（生成自包含 `workdir/svg_preview.html`）。

### 7.1 菜单与播放控制图标（`201`～`215`、`230`～`252`）

| 资源 ID | 文件名（`assets/icons/`） | 用途 |
|---|---|---|
| `201` | `open_file.svg` | 打开文件 |
| `202` | `open_folder.svg` | 打开文件夹 / 浏览文件 |
| `203` | `play.svg` | 播放 |
| `204` | `pause.svg` | 暂停 |
| `205` | `stop.svg` | 停止 |
| `206` | `prev.svg` | 上一首 |
| `207` | `next.svg` | 下一首 |
| `208` | `volume.svg` | 音量控制 |
| `209` | `mute.svg` | 静音 |
| `210` | `playlist.svg` | 播放列表 / 播放曲目 |
| `211` | `equalizer.svg` | 均衡器 |
| `212` | `lyrics.svg` | 歌词秀 |
| `213` | `skin.svg` | 皮肤 |
| `214` | `options.svg` | 千千选项 / 设置 |
| `215` | `exit.svg` | 退出 |
| `230` | `visual.svg` | 视觉效果 |
| `231` | `alpha.svg` | 透明度 |
| `232` | `find.svg` | 查看 / 查找 |
| `233` | `lock.svg` | 锁定桌面歌词 |
| `234` | `minimize.svg` | 最小化 |
| `235` | `fullscreen.svg` | 全屏显示 |
| `236` | `mode_single.svg` | 单曲播放 |
| `237` | `mode_single_loop.svg` | 单曲循环 |
| `238` | `mode_seq.svg` | 顺序播放 |
| `239` | `mode_loop.svg` | 循环播放 |
| `240` | `mode_random.svg` | 随机播放 |
| `241` | `follow_cursor.svg` | 播放跟随光标 |
| `242` | `auto_switch.svg` | 自动切换列表 |
| `243` | `file_info.svg` | 文件属性 |
| `244` | `delete.svg` | 从列表删除 |
| `245` | `convert.svg` | 转换格式 |
| `246` | `online_search.svg` | 在线搜索歌词（预留骨架） |
| `247` | `lyric_link.svg` | 关联歌词 |
| `248` | `lyric_edit.svg` | 编辑歌词 |
| `249` | `copy.svg` | 复制歌词 |
| `250` | `reload.svg` | 重新载入歌词 |
| `251` | `ontop.svg` | 总在最前 |
| `252` | `desktop_lyrics.svg` | 显示桌面歌词 / 返回窗口模式 |

### 7.2 歌词编辑器工具栏图标（`220`～`226`）

| 资源 ID | 文件名（`assets/icons/`） | 用途 |
|---|---|---|
| `220` | `save.svg` | 保存歌词 |
| `221` | `undo.svg` | 撤销 |
| `222` | `redo.svg` | 重做 |
| `223` | `tag_insert.svg` | 插入时间标签（`kCmdLyricEditorInsertTag`） |
| `224` | `tag_delete.svg` | 删除时间标签（`kCmdLyricEditorDeleteTag`） |
| `225` | `seek_back.svg` | 播放快退（`kCmdSeekBack`） |
| `226` | `seek_forward.svg` | 播放快进（`kCmdSeekForward`） |
| `227` | `tag_replace.svg` | 替换时间标签（`kCmdLyricEditorReplaceTag`） |
