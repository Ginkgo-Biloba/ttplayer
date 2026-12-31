# M2 依赖准备

[返回项目](../README.md)　首次构建前，在项目根目录运行 `bash tools/fetch.sh`。已有匹配的归档时只校验，不联网。构建程序不会运行包管理器或全局安装依赖。

[归档清单](../tools/dependencies.lock)逐行记录 SHA-256、缓存路径和下载地址。BASS 下载地址没有完整版本号，若上游替换归档，校验失败时先核实新版、架构和许可，再更新清单。不要跳过校验。

| 组件 | 选用版本 | 集成与验证 |
| --- | --- | --- |
| miniz | 3.1.2 | 发布包中的单个 C 文件，读写含中文内容的 ZIP |
| pugixml | 1.16 | 头文件模式，解析配置及 XML，保留未知节点 |
| TagLib | 2.3.2 | 静态构建，使用系统 zlib 和随包 utfcpp 4.2.0，测试中文 WAV 路径及标题往返 |
| BASS | 2.4.18.3 | 只在音频测试中初始化无声设备，读取 512 个浮点采样并检查脉冲幅值 |
| [BASSmix](https://www.un4seen.com/bass.html) | 2.4.13.2 | 从应用包直接链接无声测试。验证六声道 44.1 kHz 转立体声 48 kHz，实际播放仍用原文件流 |
| BASSFLAC、BASSAPE、BASSOPUS、BASSWV | 2.4.6、2.4.1、2.4.3.3、2.4.7.4 | 从应用包内加载四个扩展。加载成功不等于每种格式已完成实曲回归 |

- 下载缓存放在 `downloads/source` 和 `downloads/universal2`。BASS 原包还含 i386 切片。解包到 `third_party/`，编译产物和裁出的 arm64 动态库放在各自构建目录。缓存及展开目录均不提交。
- 对动态库进行本地签名后放入 `Contents/Frameworks`。运行时通过 `@executable_path/../Frameworks` 和当前应用包路径定位，不搜索系统插件目录。
- BASSmix 使用独立 API。打包 `libbassmix.dylib` 和 `bassmix.txt`，不加入解码插件列表。仅依赖测试链接 `bassmix` 目标，从应用包的 `Contents/Frameworks` 加载。实际设备与播放器接入进度见[音频设备差异表](SETTINGS_DIFF.md#device)。
- miniz、pugixml、utfcpp、TagLib 的许可文件及 BASS 各包的说明随应用放入 `Contents/Resources/Licenses`。本地构建成功不代表获得所有分发许可。发布前按所用版本和发行方式核对。
- Debug、Release 的路径、窗口和依赖测试均通过。另对复制到中文目录的 Release 包进行隐藏启动与退出验证。测试无需真实输出设备，也不播放用户音乐。

## 梦幻星空

`src/visual/dream` 收录工作区 Dream、DreamMetal 和 VisualLab 的控制器与 Metal 着色器。TTPlayer 构建不依赖仓库外的源文件。Goom 1.9.3 的[原作者声明和来源](../resources/Licenses/GOOM-NOTICES.txt)及 [LGPL 文本](../resources/Licenses/LGPL-2.0.txt)一并安装到应用包 `Contents/Resources/Licenses`。
