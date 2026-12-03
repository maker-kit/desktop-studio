# 安装 Maker

本版面向 Apple Silicon 和 macOS 26。打开 DMG，把 Maker 拖到 Applications。切片引擎和机型资源随 Maker 一起安装，安装后即可离线使用。

本地验收版使用 ad hoc 签名，未提交 Apple 公证。若系统拦截下载的应用，请先核对来源与发布时提供的 SHA-256。只在信任该副本时，按 macOS 的提示在「系统设置 → 隐私与安全性」里为这个应用单独选择「仍要打开」。

## 离线复测

1. 退出 Maker 并断网。打开已安装的 Maker，在首页点击「双色打印样件」。
2. 预览加载后点击「应用到工程」。在右侧「打印」面板中把主体与底座分别指派给槽 1 和槽 2。
3. 点击「居中」并点击「切片」。等到显示「预检通过」和作业数据。
4. 点击「查看逐层预览」，拖动「打印层」到起始、中间和末尾。检查打印层编号与画布刀路同步变化。

切片作业的文本 G-code 和输入 3MF 保存在 Maker 的用户资料目录 `~/Library/Application Support/Maker Desktop/fdm/` 下。

## 第三方材料

Finder 中右键 Maker，选择「显示包内容」，打开 `Contents/Resources/Licenses`。本 DMG 的 `Source` 目录包含所附 PrusaSlicer 版本的源码、构建清单与补丁，还有 GLib、GNU gettext 和 FreeType 的源码，复制应用之后仍可从 DMG 取用。
