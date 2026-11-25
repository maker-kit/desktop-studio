# Cavo 固定品牌文字图形的来源与使用边界

日期：2026-11-25。适用：`hi-cavor.svg`、`cavo-wordmark.svg`、`loading-v.svg`、对应 PNG，以及 `home-assets.json.typography` 内这三个固定图形的绘制数据。不适用其他文案、通用字形或字体文件。

这批是从当前 Desktop 使用的字体生成的固定图形输出，替换 2026-11-24 的手工线描近似。没有重画字形，没有包装、复制或子集化字体文件。每个图形只允许保持原文字和组合，颜色层只服务于主题换色；不提供任意文本排版、字体字符表或可重新组字的字形库。

| 固定图形 | 本机实际匹配 / 字面版本 | Desktop 来源与输出参数 |
| --- | --- | --- |
| `hi cavor` | Bradley Hand / `BradleyHandITCTT-Bold`，14.0d0e1 | `qt/app/shell/qml/HomePage.qml` 的 30 px、字距 −1、旋转 −3°、既有六组彩色 span；`Theme.qml` 的 family。系统该 family 实际匹配 Bold face，不能改用另一个“Regular”或合成粗斜体 |
| `cavo` | Avenir Next / `AvenirNext-Bold`，实际版本见 JSON | `qt/app/shell/qml/Main.qml` 的 21 px、请求 weight 750、字距 −1.6、`ca / v / o` 三段、段间3。固定输出使用本机 Bold 字面，消除各平台对750的不同匹配 |
| `V` | Avenir Next Demi Bold / `AvenirNext-DemiBold`，实际版本见 JSON | `qt/app/shell/qml/BrandActivity.qml` 的 family / DemiBold。固定图形按64 px导出；其他尺寸等比缩放。Electron 当前700与 Qt600有差异，跨端固定 V 以这里的 Qt DemiBold 几何统一，不再分别猜字重 |

本机来源为 macOS 26.5.1（25F80）所带字体；实际字面、版本、源文件摘要、固定参数与输出矩阵记录在同目录 `home-assets.json`。摘要用于追溯，不要求应用读取系统字体或该机器绝对路径。导出通过 CoreText 排版和路径输出完成，未打开产品或创建窗口，不是应用截图。PNG由固定 SVG直接导出。

许可核对依据：Apple《macOS Tahoe Software License Agreement》§2.E “Fonts”允许在运行 Apple Software 时使用所含字体显示、打印内容，并按字体的嵌入限制约束字体嵌入。来源：<https://www.apple.com/legal/sla/docs/macOSTahoe.pdf>。本批采用本机字体生成固定、不可改成任意文案的图形输出，**不嵌入或分发字体软件**。字体的嵌入标记仅作为来源元数据，不把它当作再分发许可。

Bradley Hand 字体原声明为 Copyright © 1997 International Typeface Corporation；Avenir 的原声明按 JSON 中源字体 name 元数据保留。原字体、名称及商标的权利仍属其权利人。项目的 `LICENSE` 只覆盖原创插画及项目编写内容，**不将字体软件或这些输出背后的字型设计重新许可为 MIT**；不得据此提取、分发字体或生成通用字库。本说明不是 Apple / 字体权利人的额外授权。

在 Cavo 各端打包时，将这些固定图形与本说明一同保留来源；图形在非 Apple 平台作为现成品牌图像使用，不在该平台安装或运行 Apple 字体。固定内容之外的标题、正文、用户输入、工程文字，继续沿各端已批准字体与工程字形契约。需要新文字或字体文件分发时另按实际许可核对，不能扩用本批固定图形输出结论。
