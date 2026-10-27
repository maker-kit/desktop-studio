# maker-desktop MVP — Tasks

> 作者：maker-desktop 架构 agent。供 code agent 执行。
> 依据：requirements.md + design.md。
> 排序原则：**先骨架能跑，再填链路**。每阶段结束都有一个「能看到的东西」，不是闷头写到最后才见效。
> 验收以 requirements.md §3 为准；每个任务标注它交付主链路的哪一段。

---

## 阶段 0：骨架能跑（先让桌面亮起来）

- [ ] 0.1 搭 Electron + Web 前端工程骨架（壳零业务逻辑，主窗口能启动）。锁依赖版本（npm）。
- [ ] 0.2 接入 PixiJS 画布，窗口里能看到一块空画布（mm 单位、2D 模式）。
- [ ] 0.3 建分层目录骨架：`shell/`（壳）、`core/`（应用能力层）、`plugins/`（loader）、`cam/`、`render/`。确立「壳 ↔ core」的 Command 下发 + 变更订阅通道。**core 跑在 renderer 进程内、用 in-process typed bus（类型化函数调用总线），MVP 不上 IPC**；重算（Clipper2/trace）量大时再移 Web Worker。

**阶段产出**：桌面应用能启动、看到空画布（验收 1）。

---

## 阶段 1：应用能力层地基（事实源 + 命令 + 撤销）

- [ ] 1.1 实现 `SceneState` 数据模型（canvas/layers/objects，见 design 1.1）。
- [ ] 1.2 实现 `Command` 接口 + 命令总线 + 撤销栈（apply/invert，见 design 1.2）。
- [ ] 1.3 实现 `IRenderer`（PixiJS）：订阅 SceneState 变更 → 重绘；壳拿只读视图，不碰本体。
- [ ] 1.4 跑通一个最小 Command（如 `TransformCommand`）：手势 → 构造 Command → 总线 → 改 SceneState → 重绘 → 可撤销/重做。

**阶段产出**：画布上放个测试对象，能拖动/撤销（验收 3 的地基）。这是整个架构的心跳，先单独跑通。

---

## 阶段 2：导入 → 几何（主链路入口）

- [ ] 2.1 定义内部几何 IR `Geometry2D`（见 design 1.3）：闭合几何用 **PolyTree/嵌套**表达孔、开放路径单列、定单位 mm + 坐标原点。
- [ ] 2.2 实现 `IProjectLoader` 接口（`import(source: AssetRef, format)`，**传资源句柄不传 bytes**）+ 插件注册机制 + **asset 资源表（id/hash/path）**。资源表此阶段就定，不等阶段 5。
- [ ] 2.3 `SvgLoader`：SVG → Geometry2D。
- [ ] 2.4 `DxfLoader`：DXF → Geometry2D。
- [ ] 2.5 `BitmapLoader`：位图加载为资源 + **imagetracerjs（Unlicense）trace** → Geometry2D。**不用 potrace 系（GPL）**。大数据走文件/资源旁路，不过命令通道。
- [ ] 2.6 `ImportCommand`：把 loader 产出写入 SceneState。

**阶段产出**：能导入 SVG/DXF/位图，显示在画布上（验收 2）。

---

## 阶段 3：2D 编辑（填满 Command 集）

- [ ] 3.1 接入 Clipper2，**MVP 先用 WASM**（Electron 里省事、跨平台一致）；性能不够再上 Addon，别一上来上 Addon 增构建复杂度。
- [ ] 3.2 `BooleanCommand`（并/交/差，基于 Clipper2）。
- [ ] 3.3 `OffsetCommand`（内缩/外扩，基于 Clipper2）。
- [ ] 3.4 `TextToPathCommand`（文字 → 路径）：系统字体 + opentype.js 类方案取字形轮廓。**中文/复杂 shaping 在 MVP 内**（激光常刻中文，不砍）。
- [ ] 3.5 `ArrangeCommand`（对齐/分布/复制）。
- [ ] 3.6 选择/变换交互（选择、平移、缩放、旋转）接到对应 Command。

**阶段产出**：完整 2D 编辑 + 撤销/重做（验收 3）。

---

## 阶段 4：2.5D 深度 + CAM + 预览（出活）

- [ ] 4.1 `SetLaserAttrCommand`：给对象/图层赋激光属性（切割/雕刻/2.5D 深度·灰度映射）。2.5D 灰度→功率 MVP **给一条默认映射曲线 + 可调即可**，不做多材料/多曲线标定（迭代）。
- [ ] 4.2 定义 `ILaserCAM` 接口 + `LaserJob`/`LaserPass` 加工契约（见 design 2.2）：每遍带 mode/power/speed/repeat/depth/paths/sourceObjectIds/顺序。CAM→输出→预览读同一份参数。
- [ ] 4.3 `ClipperLaserCAM`（自研）：切割路径 + 排序/空走优化、雕刻填充、2.5D 灰度→功率（用 4.1 的默认曲线）。
- [ ] 4.4 加工文件生成：`LaserJob` → **标准 G-code / 通用激光指令**，在通用软件/机器验证闭环。**不赌、不适配 M2 私有格式（更不碰解密）**，M2 专有适配推后。〔开工前先花小力气核实输出目标的可达性，有风险经交换区早报总架构。〕
- [ ] 4.5 预览：`IRenderer.previewLaserJob` 在画布呈现切割线/填充/2.5D 效果。

**阶段产出**：赋深度 → 出标准激光加工文件（G-code / 通用指令）→ 预览（验收 4、5、6）。**主链路至此闭环。**

---

## 阶段 5：工程文件 .cavo

- [ ] 5.1 `.cavo` 写：SceneState → zip（manifest/scene/assets/cam/thumbnails）。**agent/ 段只写空占位结构位、能被读识别，不记录制作过程**（记录逻辑等 AI 真实现）。
- [ ] 5.2 `.cavo` 读：zip → SceneState，按 formatVersion 还原。

**阶段产出**：存/开 .cavo 还原场景（验收 7）。

---

## 阶段 6：预留接口 + 桩（不阻塞，可与前面并行）

- [ ] 6.1 `IAgentHost` 接口（**adapter 形状 createSession/submit/pollEvents/dispose**，贴合 mako 事件队列/opaque handle/长度前缀/不跨 FFI unwind）+ `StubAgentHost`。真实现 = Tool 调用翻译成 Command 投总线，等 mako C ABI。
- [ ] 6.2 `IDeviceDispatch` 接口 + `StubDispatch`。真实现等 iot-kit 契约。

**阶段产出**：两个预留接口以桩存在、可被调用（验收 8）。

---

## 阶段 7：core 自动化单测（R10）

- [ ] 7.1 接入 Vitest（与 Vite 同栈），`npm test` 一条命令全量跑。
- [ ] 7.2 为 core 逻辑写单测：布尔/偏移（clipper2-wasm）、CAM/LaserJob 生成、G-code 输出、undo/redo、激光属性继承（object>layer>default）、.cavo 读写往返、导入几何转换。
- [ ] 7.3 全绿；核心逻辑改动后能靠单测回归，不靠手点。

**阶段产出**：`npm test` 全量跑通全绿（验收 9）。UI E2E 不做。

---

## 排序与依赖说明

- **0 → 1 是地基，必须先做**：壳能跑 + 事实源/命令心跳跑通，后面全挂在上面。
- **2 → 3 → 4 是主链路主体**，顺序递进（导入→编辑→出活）。
- **5、6 可在主链路成形后或并行**；6 完全独立，不阻塞。
- 每阶段都有「能看到的产出」，符合「先骨架能跑、再填链路」，避免到最后才见效。

## 不在本 tasks（对齐 requirements §4）

真机下发真实现、mako AI 真实现、追平 xTool 全集、3D/切片/几何内核、安全/性能/交互打磨——不在 MVP。
