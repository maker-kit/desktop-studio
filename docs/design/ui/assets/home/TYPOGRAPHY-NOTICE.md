# Cavo 固定品牌图形的字体来源记录

日期：2026-11-25。记录对象：`hi-cavor.svg`、`cavo-wordmark.svg`、`loading-v.svg`、对应 PNG，以及 `home-assets.json.typography` 内这三个固定图形的绘制数据。本文件用于来源追溯，不是独立许可，也不增加使用审批。

这批是从当前 Desktop 使用的字体生成的固定图形输出，替换 2026-11-24 的手工线描近似。PNG、SVG和路径是项目图形资产，随项目现有MIT许可管理；字体软件与图形输出分别说明。导出没有包装、复制或子集化字体文件。设计使用时保持既定文字与组合，颜色层服务于主题换色；这份固定资产不是通用文字排版组件。

| 固定图形 | 本机实际匹配 / 字面版本 | Desktop 来源与输出参数 |
| --- | --- | --- |
| `hi cavor` | Bradley Hand / `BradleyHandITCTT-Bold`，14.0d0e1 | `qt/app/shell/qml/HomePage.qml` 的 30 px、字距 −1、旋转 −3°、既有六组彩色 span；`Theme.qml` 的 family。系统该 family 实际匹配 Bold face，不能改用另一个“Regular”或合成粗斜体 |
| `cavo` | Avenir Next / `AvenirNext-Bold`，实际版本见 JSON | `qt/app/shell/qml/Main.qml` 的 21 px、请求 weight 750、字距 −1.6、`ca / v / o` 三段、段间3。固定输出使用本机 Bold 字面，消除各平台对750的不同匹配 |
| `V` | Avenir Next Demi Bold / `AvenirNext-DemiBold`，实际版本见 JSON | `qt/app/shell/qml/BrandActivity.qml` 的 family / DemiBold。固定图形按64 px导出；其他尺寸等比缩放。Electron 当前700与 Qt600有差异，跨端固定 V 以这里的 Qt DemiBold 几何统一，不再分别猜字重 |

本机来源为 macOS 26.5.1（25F80）所带字体；实际字面、版本、源文件摘要、固定参数与输出矩阵记录在同目录 `home-assets.json`。摘要用于追溯，不要求应用读取系统字体或该机器绝对路径。导出通过 CoreText 排版和路径输出完成，未打开产品或创建窗口，不是应用截图。PNG由固定 SVG直接导出。

字体软件来源参考：Apple《macOS Tahoe Software License Agreement》§2.E “Fonts”，<https://www.apple.com/legal/sla/docs/macOSTahoe.pdf>。本批只交付固定图形输出，不包含或分发字体软件；JSON中的字体嵌入标记属于源文件元数据，不能用来替代字体软件自身的许可。

Bradley Hand源字体的版权声明为 Copyright © 1997 International Typeface Corporation；Avenir源字体的声明保存在JSON的字体来源元数据中。这些是字体软件的来源记录，不是要求固定logo / vector / path另取许可的声明，也不将图形输出排除在项目MIT之外。

各端沿现有项目资产方式使用这些图形，来源记录保存在设计资产目录即可。正文、用户输入与工程文字继续既有字体方案；若今后实际分发字体二进制、字体子集或通用字库，再核对相应字体软件许可，不把字体文件分发与固定品牌图形使用混为一件事。
