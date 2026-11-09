# maker-desktop 旧 Qt 实现（已废弃）

> **已废弃，仅供历史参考，不是当前实现或验收依据。**

本目录归档首页与整体交互骨架重构前的完整 Qt 应用基线，来源提交为 `13fb9e4`（其上一功能提交为 `7c08557`），归档日期为 2026-11-09。当前应用继续使用仓库根目录的 `app/`、`tests/`、`CMakeLists.txt` 与现行规格；根构建不得引用 `past/v2`。

## 归档范围

- `app/`：旧 Qt 应用源码，包含 shell/QML、maker-sdk 工程与画布、社区、IoT、CAM、mako-core 宿主接入；
- `tests/`：该提交对应的 Qt 单元与集成测试源码；
- `CMakeLists.txt`、`cmake/`：当时的构建和打包配置；
- `docs/spec/qt-nameplate-mvp/`：当时的 Qt 一期宿主规格；
- `LICENSE`、`THIRD_PARTY_NOTICES.md`：该快照对应的许可说明。

归档保持上述文件在旧 Qt 根目录下的相对关系，但不保证能直接在 `past/v2` 原地构建；旧 CMake 的外部 SDK 相对路径以原仓库根为基准。需要复现时应从本地 Git 提交 `13fb9e4` 恢复完整工作树。

明确未归档：`past/v1`、`.git`、`build`、缓存、生成物、第三方依赖，以及独立的 maker-sdk、mako-core、iot-sdk 仓库。现行 [`docs/design/ui`](../../docs/design/ui/README.md) 仍是新版唯一设计基线，不属于废弃快照。

## 已知问题

- 旧三栏界面没有首页 Chat、工程 Tab、四边标尺和两类左侧二级入口；
- AI 被塞在右侧流程列，右侧没有稳定保持为画布/对象上下文；
- 暖米黄、灰绿与沉重卡片层级已被用户否决；
- 旧测试通过只证明当时领域接缝，不是新版首页、导航或铭牌交互验收。

## 可复用实现

归档中的 maker-sdk 工程/revision/check-refresh、批量画布、异步 worker、同源 CAM 预览与产物、真实社区/IoT 状态、mako-core host tools 等实现可以作为历史依据。复用必须以当前主线契约和测试为准，不得从 `past/v2` 编译或复制出第二份运行实现，也不为归档重写已经正确的算法。
