# maker-desktop · Cavo

maker-desktop 正在以 **Qt 6 + Qt Quick/QML 自绘**重新实现。一期聚焦“社区模板 -> 设备照片定位 -> 多铭牌编辑 -> CAM 预览 -> IoT 加工 -> AI 协作”的真实闭环。

当前状态：

- 新版 Qt 产品尚未实现，不存在可运行的 Qt 启动命令。
- 一期产品、Qt 宿主和跨域接缝见 [`docs/spec/qt-nameplate-mvp/README.md`](docs/spec/qt-nameplate-mvp/README.md)。
- 共享视觉与交互规范见 [`../docs/design/ui/README.md`](../docs/design/ui/README.md)。
- Electron + React + PixiJS 旧基线已归档到 [`past/v1/`](past/v1/README.md)，不再是仓库根入口。

## 产品边界

Cavo 是轻快、明亮、以作品为中心的创作伙伴，不靠禁用占位或功能堆砌表达规划。关键入口直接可见，点击与 AI 使用同一工程和同一宿主能力。

一期只做 2D CAD/CAM、设备照片/标定、多材料布局、IoT 和 AI。Qt Quick 3D、WebEngine、三维内雕与桌子装配不进入一期；普通二维 G-code 或 2.5D 多遍加工不能冒充三维能力。

Qt 采用有 LGPLv3 路线的必要模块并动态链接，具体模块、插件、对应源码和分发检查以一期规格与工程准则为准。动态链接本身不等于自动合规。
