# maker-desktop MVP — Design

> 作者：maker-desktop 架构 agent。架构设计，供总架构审核，通过后交 code agent。
> 依据：requirements.md + 正式版 + 总架构裁决。
> 口径：第一性、讲本质、名字即本质、不切碎同质概念。按「骨架 → 核心部件 → 核心细节」逐层展开。

---

## 0. 骨架（先看这一层）

### 0.1 这次设计的核心（一句话）

整个 maker-desktop 只有**一个事实源 `SceneState`** 和**一个改它的入口 `Command`**。导入、编辑、CAM、AI、撤销——全是「构造一个 Command 去改 SceneState」的分化。讲清这根轴，其余挂上去即可。

### 0.2 分层

```
┌─────────────────────────────────────────────┐
│ UI 壳（Electron + Web 前端 + PixiJS 画布）      │  只做渲染与转发，零业务逻辑
│   用户手势 → 构造 Command；订阅 SceneState 变化 → 重绘 │
└───────────────┬─────────────────────────────┘
                │ 下发 Command / 订阅变更
┌───────────────▼─────────────────────────────┐
│ 应用能力层（微内核，owner 唯一事实源）             │  ★ 最值钱的一层
│   · SceneState：唯一事实源（对象/变换/图层/画布）    │
│   · Command：改 SceneState 的唯一入口（含 undo）    │
│   · 命令总线 + 撤销栈                             │
│   用户 Command 与 AI Command 走同一套（人机同权）    │
└───────────────┬─────────────────────────────┘
                │ 依赖倒置：只认接口，不认具体库
   ┌────────────┼───────────────┬──────────────┐
   ▼            ▼               ▼              ▼
IProjectLoader  ILaserCAM    IRenderer     [预留·桩]
(格式↔几何)    (激光路径生成)  (PixiJS 呈现)  mako AI / IDeviceDispatch
插件：SVG/DXF/   自研+Clipper2              按 Host Protocol 形状 / iot 下发
位图/.cavo
```

**三个铁律落点**：
- **微内核**：应用能力层只认 `SceneState` + `Command` + 几个接口，不认任何具体格式/算法库。加格式 = 加 IProjectLoader 插件，不动内核。
- **依赖倒置**：内核只依赖 IProjectLoader / ILaserCAM / IRenderer 接口；具体实现（Clipper2、imagetracerjs、PixiJS）在外围注入。
- **壳可换**：UI 壳零业务逻辑，Electron→将来换别的壳只换转发胶水，不动内核。

### 0.3 主链路走向（一句话）

用户导入一个 SVG，本质是：**壳构造一个 `ImportCommand` → 应用能力层执行它 → IProjectLoader 把 SVG 转成内部几何 → 写入 SceneState 并标脏 → IRenderer（PixiJS）据变更重绘。** 后续编辑/CAM/AI 都是换一种 Command，走同一条路。

---

## 1. 核心部件（第二层）

### 1.1 事实源 SceneState（owner = 应用能力层）

**本质**：一个 MVP 的激光工程在内存里的全部真相。owner 唯一 = 应用能力层；壳不持有状态，只持有它的只读视图用于渲染。

最小结构（教学命名 + 类型）：

```ts
SceneState {
  canvas:  Canvas              // 画布：尺寸、单位(mm)、模式(2D/2.5D)
  layers:  Layer[]             // 图层：顺序、可见、锁定
  objects: Map<objectId, SceneObject>  // 场景对象，按 id 索引
}

SceneObject {
  id:        objectId          // 唯一标识
  layerId:   layerId           // 归属图层
  transform: Transform         // 平移/缩放/旋转（2D 仿射）
  geometry:  Geometry2D        // 内部几何 IR（见 1.3）
  laser?:    LaserAttr         // 激光属性：模式(切割/雕刻/2.5D)、功率/速度映射、深度/灰度
}
```

**owner 分明**：
- 谁创建：应用能力层（执行 Command 时）。
- 谁持有：应用能力层，唯一一份。
- 谁有权改：只有 Command。壳和 AI 都不能直接改，必须构造 Command。
- 壳拿到的是**只读视图 / 变更通知**，不是 SceneState 本体——避免两个 owner。

### 1.2 Command：改 SceneState 的唯一入口（人机同权落点）

**本质**：对 SceneState 的一次原子变更，自带「正向执行 + 反向撤销」。这是「用户和 AI 共用同一套能力」的物理落点——**同一个 Command 类型，用户手势能构造，AI 也能构造**。

```ts
Command {
  apply(state: SceneState): void    // 正向：改状态，内部标脏
  invert(): Command                  // 反向：返回能撤销自己的 Command
}
```

MVP 的 Command 集合（都是同一个 Command 概念的实例，不是并列的系统）：
`ImportCommand`、`TransformCommand`、`BooleanCommand`、`OffsetCommand`、`TextToPathCommand`、`ArrangeCommand`、`SetLaserAttrCommand`（含 2.5D 深度）。

**命令总线 + 撤销栈**：
- 总线：接收 Command（来自壳或 AI）→ `apply` → 发变更通知。
- 撤销栈：压入每个 Command 的 `invert()`，撤销 = 弹出并 apply。
- **撤销只还原 SceneState**：selection/视口等是 UI 态，不纳入撤销栈（属壳）。破坏性 Command（如删除）在 `invert()` 里保存被删对象，以便还原。
- 人机同权 = 壳的手势和 AI 的 Tool 调用，都只是「往总线投一个 Command」。AI 接入层（R8）做的事就是把 mako 的 Tool 调用翻译成 Command 投进总线——**适配层在 maker 侧，不污染 mako 内核**（裁决 1）。

### 1.3 内部几何 IR：Geometry2D（中心辐射）

**本质**：导入/编辑/CAM/渲染共享的几何中心。N 种导入格式 + M 种输出 = N+M 个转换器，不是 N×M。

MVP 定义（最小）：

```ts
Geometry2D {
  closed: PolyTree       // 闭合几何：轮廓/孔用嵌套表达（外环 + 内孔），对齐 Clipper2 PolyTree
  open:   Polyline[]     // 开放路径单列，不与闭合轮廓混在一个数组
  unit:   "mm"           // 单位固定 mm
  origin: Origin         // 坐标原点约定（画布左上/中心，MVP 取一种并固定）
}
```
- **孔语义用嵌套/PolyTree 表达，不靠"一个 Path 数组 + 猜方向"**。Clipper2 的 `Paths` 本身不表达孔（靠 orientation/nesting 或 PolyTree），故闭合几何采 PolyTree；布尔/偏移按 even-odd/winding 规则解析。
- **开放路径单独字段**：激光切割常有未闭合线段，与闭合轮廓语义不同，分开存。
- 贝塞尔离散为折线喂 Clipper2 与 PixiJS。
- 位图未 trace 的部分：作为资源挂在 SceneObject 上（trace 后才产生 Geometry2D）。

---

## 2. 核心细节（第三层：接口最小契约）

> 原则：只定主链路真正用到的方法，不堆用不到的。所有接口是依赖倒置的「内核只认接口」。

### 2.1 IProjectLoader（格式 ↔ 几何，插件）

```ts
IProjectLoader {
  canImport(format): boolean
  import(source: AssetRef, format): SceneFragment  // 传资源句柄，不传原始 bytes
}
AssetRef { id: assetId; hash: string; path?: FileRef }  // 大数据走资源表，按句柄取
```
- **不传 `bytes`，传 `AssetRef`（文件/资源句柄）**。原因：requirements 定「位图原文走文件/资源旁路，不过命令通道」；若接口收 `bytes`，大 bitmap 就被塞进接口/命令路径，自破旁路约束。资源表（asset id + hash）在**阶段 2 就定义**，不等到阶段 5 打包 .cavo 才补。
- MVP 插件：`SvgLoader`、`DxfLoader`、`BitmapLoader`。
  - **位图 trace 用 imagetracerjs（Unlicense/公有领域），不用 potrace 系**——potrace 及其各 JS port 继承 GPL，一期全程无 GPL，故避开。
- 加格式 = 加一个 Loader 插件，不动内核。别家加密工程文件：能解则解、不保证。

### 2.2 ILaserCAM（激光路径生成，可换实现）

```ts
ILaserCAM {
  generate(state: SceneState): LaserJob   // SceneState → 激光加工指令
}
LaserJob {
  passes: LaserPass[]    // 加工遍的有序列表（执行顺序即数组顺序）
}
LaserPass {
  mode:    "cut" | "engrave" | "depth"  // 加工模式
  paths:   Path[]        // 本遍几何（已排序/空走优化）
  power:   number        // 功率
  speed:   number        // 速度
  repeat:  number        // 重复遍数（避免与 LaserJob.passes 数组同名）
  depth?:  DepthMap       // mode=depth 时的 2.5D 灰度→功率/深度
  sourceObjectIds: objectId[]  // 来源对象，便于预览/回溯
}
```
- **LaserAttr 与 LaserPass 的分工**（别混）：`SceneObject.laser: LaserAttr` 是**用户在对象/图层上设的意图**（模式、功率/速度映射、深度/灰度）；`ILaserCAM.generate` 按优先级 `object > layer > default` 把它**解析**成 `LaserPass`（每遍已定好的加工参数）。前者是输入意图，后者是 CAM 产出的执行单。
- **LaserJob 自带完整加工参数**（功率/速度/遍数/模式/来源/顺序），不只有几何。原因：CAM→加工文件生成→预览三处读**同一份已解析参数**（即 LaserPass），不回查 SceneState、不靠隐式约定——避免三处口径分家。
- MVP 实现 `ClipperLaserCAM`（自研，基于 Clipper2）：切割路径 + 排序/空走、雕刻填充、2.5D 灰度→功率。激光属性优先级 `object > layer > default`，CAM 读解析后的值。
- `LaserJob` 是中性加工 IR，再由加工文件生成环节输出**标准 G-code / 通用激光指令**——「从语义生成」，不是字符串翻译。MVP 不赌 M2 私有格式；M2 专有方言（含可能的加密/私有封装）适配推后。

### 2.3 IRenderer（PixiJS 呈现）

```ts
IRenderer {
  render(view: SceneView): void   // 据 SceneState 只读视图重绘
  previewLaserJob(job: LaserJob): void  // 预览加工路径/2.5D 效果
}
```
- 实现直调 PixiJS。几何来自几何库，呈现归渲染器——几何库不碰 GPU。
- 画布 2D/2.5D：同一画布 + 模式切换（2.5D = 深度/灰度叠加呈现），不做两个割裂工作区。

### 2.4 工程文件 .cavo 读写

- `save(state) → .cavo(zip)`：manifest.json(formatVersion 必带) / scene.json / assets/ / cam/ / thumbnails/ / agent/(预留)。
- `open(.cavo) → SceneState`：按 formatVersion 还原，向后兼容。

### 2.5 预留接口 + 桩（不阻塞主链路）

**AI 接入（R8，裁决 1/2）**：
```ts
IAgentHost {   // adapter 形状，贴合 mako 已冻结 Host Protocol：事件队列、opaque handle、长度前缀、不跨 FFI unwind
  createSession(): SessionHandle   // opaque handle
  submit(h: SessionHandle, goal): void
  pollEvents(h: SessionHandle): AgentEvent[]  // 拉事件队列，非回调宿主线程
  dispose(h: SessionHandle): void
}
```
- 用 **adapter 形状（createSession/submit/pollEvents/dispose）**，不用 `submitGoal/onEvent` 回调式——回调式与 mako「事件队列、不回调宿主线程、opaque handle」的约束不符，现在就对齐，省将来返工。
- MVP 桩：`StubAgentHost` 返回桩事件。真实现 = 把 mako Tool 调用翻译成 Command 投命令总线。等 mako C ABI ready 换真。

**设备下发（R9，裁决 3）**：
```ts
IDeviceDispatch {
  dispatch(job: LaserJob, target): DispatchResult
}
```
- MVP 桩：`StubDispatch`。真实现等 iot-kit 契约。桌面端接设备的设计归 maker-desktop，不上报。

---

## 3. 设计边界（这次不做什么）

- 不做 3D / 切片 / 几何内核 / 进程隔离（二期 maker-3D）。
- 不做 mako / iot 真实现（预留接口 + 桩）。
- 不做追平 xTool 全集、交互打磨、性能优化、安全硬化。
- Command 集合只覆盖 MVP 编辑动作；更多编辑后迭代加 Command，不动内核。

---

## 4. 为什么这样设计（本质小结）

- **一个事实源 + 一个改它的入口**：所有功能收敛成「构造 Command 改 SceneState」，避免功能各自为政、状态多 owner。这是人机同权、撤销、AI 接入、落盘的共同地基——不是四个系统，是一根轴的分化。
- **几何 IR 居中**：导入/编辑/CAM/渲染不两两耦合，加格式/加输出都是加转换器。
- **依赖倒置 + 微内核**：内核稳定，具体库（Clipper2/imagetracerjs/PixiJS/mako/iot）都在外围可换，一期轻栈、二期重核（maker-3D）都挂同一套接口。
