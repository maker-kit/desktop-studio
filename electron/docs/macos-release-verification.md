# Maker 0.1.0 Apple Silicon 打包和验收

本地制品 `dist/Maker-0.1.0-mac-arm64.dmg` 为 428,954,707 字节，SHA-256 为 `e2a1e381815689cf79cbef91c1419a29afb81a69159b5db7465d622c6de819b3`。

在 Electron 目录运行 `npm ci` 和 `npm run package:mac`。构建机需要 macOS 26、arm64 Node.js 22 或以上、Xcode 命令行工具，以及现有 Maker SDK、Mako Core、IoT SDK 的头文件和构建产物。脚本按 [锁文件](../config/macos-release-lock.json) 检查输入。默认使用同工作区的三份原生库和 `/opt/homebrew/Cellar` 下的 Tahoe 版动态库。可用 `MAKER_NATIVE_INPUTS` 和 `MAKER_HOMEBREW_CELLAR` 指定包含同一批输入的目录。三份项目原生库以文件哈希锁定，重编译后字节不同的库需要重新验证并更新锁文件。

PrusaSlicer、Electron 和配套源码下载到 `build/release-inputs`，也可以事先把已核对的归档放进去。指定 `--offline` 可禁止打包下载。此次实际构建命令为：

```sh
MAKER_HOMEBREW_CELLAR="$PWD/build/release-cellar" npm run package:mac -- --offline
```

本机的 `build/release-cellar` 提供与锁文件匹配的 Homebrew 库。本地构建生成只读拖放式 DMG，含 `Maker.app`、`Applications` 快捷入口、复测说明和 `Source`。重新打包会生成新的镜像元数据及 SHA-256。

## 从最终 DMG 安装

2026 年 12 月 3 日，Apple Silicon，macOS 26.5.1（25F80）。只读挂载最终 DMG，经 `ditto` 复制 Maker 到临时 `Applications`，卸载 DMG 后运行已安装副本。使用空白用户资料，无 `CAVO_PRUSASLICER`。常见 Applications 目录未发现外置 PrusaSlicer。隔离运行另外禁止读取开发用 Prusa 缓存、源码工作区、Homebrew 和本机安装目录。

复跑命令如下。脚本用本机回环 DevTools 操作正常可见窗口，依次点击样件、应用、指派两个耗材槽、居中、切片、打开和切换预览。

```sh
node scripts/verify-mac-install.mjs dist/Maker-0.1.0-mac-arm64.dmg
node scripts/verify-mac-install.mjs --standard dist/Maker-0.1.0-mac-arm64.dmg
```

第一条把应用进程树放进 macOS Seatbelt，只允许回环通信，直接外网连接返回 `EPERM`。由于 Seatbelt 与 Chromium 的 macOS 沙盒无法嵌套，验收进程使用 `--no-sandbox`，安装包无此设置。第二条为默认 Chromium 沙盒下的完整界面复验，第二次不限制网络。整机断网、全新机器、较早的 macOS 和物理打印机未验收。

隔离运行实际观察到切片进程启动于以下路径：

```text
/private/tmp/maker-install-hsUlxD/Applications/Maker.app/Contents/Resources/slicers/PrusaSlicer.app/Contents/MacOS/PrusaSlicer
```

CLI 自报 `PrusaSlicer-2.9.7 based on Slic3r (with GUI support)`。双色小火箭以 3MF 输入，切片生成 2,934,317 字节文本 G-code，共 400 层，103 次工具切换。工具 0 和 1 的模型挤出量分别为 3076.04 mm 和 2200.07 mm。G-code SHA-256 为 `55995e7b22a250b45ec85cbcc5f96c240d94aff6dd8a4bd42a526d6b4663024b`。WebGPU 画布在第 1、200、400 层显示的累计挤出线段分别为 315、43,753、70,884。第二次运行得到相同的层数和线段数。每次生成独立作业，G-code 文件的注释含生成时间。

本机验收文件在 `/private/tmp/maker-install-hsUlxD`，含 `result.json`、三张预览截图、G-code 和 3MF。默认沙盒复验记录位于 `/private/tmp/maker-install-yRGQ8O`。

## 签名及许可

`hdiutil verify` 通过。已安装的 Maker 和包内 PrusaSlicer 均通过 `codesign --verify --deep --strict --all-architectures`。包内 PrusaSlicer 保留 Prusa Research Developer ID，Gatekeeper 返回 `accepted` 和 `Notarized Developer ID`。Maker 使用本地 ad hoc 签名，DMG 未签名。两者的 Gatekeeper 评估均拒绝（退出码 3），`stapler validate` 均确认无票据（退出码 65）。本机没有可用的 Developer ID Application 签名身份。Maker 和 DMG 未提交公证，未验证带下载隔离属性的普通双击首次启动。

Maker 包内 `Contents/Resources/Licenses` 含许可、版权和二进制来源锁。DMG 的 `Source/PrusaSlicer-450d70dd.tar.gz` 为对应源码，含构建说明、依赖锁和补丁。GLib、GNU gettext 和 FreeType 的源码也在 `Source`。预编译项目 SDK 的嵌入依赖许可清单，以及上游 PrusaSlicer 所附资源的完整再分发审计仍需在公开分发前核对。见 [第三方说明](macos-third-party.md)。
