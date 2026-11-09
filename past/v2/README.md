# maker-desktop Qt 旧界面参考

本目录只归档 2026-11-09 首页与整体交互骨架重构前的 Qt/QML 界面参考源码，来源提交为 `13fb9e4`（其上一功能提交为 `7c08557`）。归档不参与 CMake 构建；完整旧版本可直接从本地 Git 历史恢复。

保留文件：`qml/Main.qml`、`qml/Theme.qml`、`qml/ActionButton.qml`、`qml/StatusPill.qml`。它们记录旧三栏布局与暖米黄/灰绿主题，不是当前产品规范。

可继续复用的是当前主线中的真实领域模块，而不是这套旧壳：

- `app/project` 的 maker-sdk 工程、归档、撤销/重做与场景快照；
- `app/canvas` 的批量画布、对象选择和毫米坐标变换；
- `app/community`、`app/device`、`app/process`、`app/agent` 的真实社区、IoT、CAM 与 mako-core 接入；
- `app/layout` 的照片标定与材料布局状态。

已知问题：旧界面没有首页 Chat、工程 Tab、四边标尺和两类左侧二级入口；AI 被塞在右侧流程列，右侧没有稳定保持为画布/对象上下文；暖米黄、灰绿与沉重卡片层级已被用户否决。不要把这些表现重新带回主线，也不要复制领域模块到本目录形成第二份实现。
