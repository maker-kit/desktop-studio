# V3 — xtool 功能追平（一期四件）— Design

> 依据 requirements.md。本质：四件都落在"扩数据模型 + 加 Command + 补 UI"三件套上，不新开架构范式。
> 守则：所有编辑经 Command 改 SceneState；几何统一落 `Geometry2D`；加工从 SceneState 纯函数生成（CAM 不是 Command）。

## 0. 本质与边界
- 四件独立、无硬依赖，可并行；共享的只有"数据模型往后兼容"这条红线。
- 动 core 的只有 R1（LaserAttr）、R2（新增 material 模块）、R3（节点 Command）、R4（SceneObject 加 text 元数据）。渲染/UI 各自补入口。
- 唯一跨件耦合：R2 的材料推荐参数复用 R1 扩展后的 `LaserAttr`，故 **R1 的参数模型先定型，R2 再接**。

---

## 1. R1 — CAM 补齐

### 1.1 数据模型（`core/types.ts`）
`LaserMode` 加第三类：
```ts
type LaserMode = 'cut' | 'engrave' | 'engrave-line' | 'depth';
```
`LaserAttr` 扩工艺参数（全部可选，省缺取默认，保证旧工程兼容）：
```ts
interface LaserAttr {
  mode: LaserMode;
  power: number; speed: number; repeat: number;
  depth?: number; grayscale?: number;
  // v2 新增，均可选
  kerf?: number;           // 割缝补偿 mm（cut）
  zOffset?: number;        // 焦点偏移 mm，正=下沉 负=抬升
  airAssist?: boolean;     // 气泵开关
  scanMode?: 'uni' | 'bi'; // 扫描方向（engrave/depth），默认 bi
  overcut?: number;        // 过切 mm（cut）
  resumeFromBreak?: boolean;// 断点续雕
}
```
`DEFAULT_LASER` 补默认（kerf 0 / zOffset 0 / airAssist true / scanMode 'bi' / overcut 0 / resumeFromBreak false）。

### 1.2 CAM 生成（`core/cam.ts`）
当前 `generateLaserJob` 是 `if cut / else hatch` 二分，改三分支：
- `cut`：现逻辑不变（闭合描边 + open 路径）；kerf 作用于路径偏移（调 `offsetGeometry` 外扩/内缩半条割缝）；overcut 在闭合路径末尾延长一小段。
- `engrave-line`（新）：**走轮廓描边**，同 cut 取 `flattenClosed + open`，但 power 走 grayscale 折算（像 engrave），不做 kerf/overcut。这是"沿线低功率雕"。
- `engrave` / `depth`：现 hatch 逻辑；scanMode='uni' 时扫描线不交替方向（现 sortPaths 会翻转，uni 下禁翻转），'bi' 保持。
- `LaserPass` 透传新参数（供 G-code 用）；`laserJobToGcode` 里 airAssist 映射 M8/M9、zOffset 发一次 G0 Z、resumeFromBreak 作为注释标记（真机续雕能力留 iot，本期只把参数带到输出）。

> **三类 tab vs 四个 mode 的口径**（避免歧义）：面向用户是 **3 个 tab**——线条雕刻 / 填充雕刻 / 线条切割，对齐 xtool。内部 `LaserMode` 有 4 值：`engrave-line`→线条雕刻 tab，`cut`→线条切割 tab，`engrave` 与 `depth` 同属"填充雕刻 tab"（depth 是填充雕刻里勾了"深度雕刻(2.5D)"时的子态，复用我们已有能力，不单列 tab）。

### 1.3 参数矩阵（哪个 mode 用哪些参数）
| 参数 | cut | engrave-line | engrave | depth |
|------|-----|--------------|---------|-------|
| power/speed/repeat | ✓ | ✓ | ✓ | ✓ |
| grayscale | — | ✓ | ✓ | ✓ |
| depth | — | — | — | ✓ |
| kerf | ✓ | — | — | — |
| overcut | ✓ | — | — | — |
| zOffset / airAssist | ✓ | ✓ | ✓ | ✓ |
| scanMode | — | — | ✓ | ✓ |

### 1.4 向后兼容（R1.3，红线）
- `LaserAttr` 新字段全可选 → 旧 scene.json 反序列化不缺不炸。
- **运行时回退靠 spread**：`resolvedLaser` 已是 `{ ...DEFAULT_LASER, ...layer.laser, ...object.laser }`。旧对象没有的新字段自动取 `DEFAULT_LASER` 的新默认值——这才是兼容的真正机制，CAM/gcode 读到的永远是补全后的完整 attr。前提：**DEFAULT_LASER 必须补齐全部新字段默认值**（见 1.1）。
- **`FORMAT_VERSION` 从 1 → 2**：`loadCavo` 现在是 `manifest.formatVersion !== FORMAT_VERSION` 硬失败。改为"≤ 当前版本则升级加载"（version 1 工程正常打开，新参数走上面的 spread 回退）；> 当前版本才报错。保存一律写 version 2。
- **mode 兼容**：旧工程 mode 只会是 'cut'/'engrave'/'depth'，都仍有效；新增的 'engrave-line' 只会出现在新存的工程里。

---

## 2. R2 — 材料预设

### 2.1 新模块（`core/material.ts`）
```ts
interface MaterialPreset {
  id: string; name: string;        // i18n key
  thickness?: number;              // mm，可选
  params: Record<LaserMode, Partial<LaserAttr>>; // 每种加工的推荐参数
}
```
- 内置表 `MATERIAL_PRESETS`（首发 ≤6：椴木胶合板3mm / 亚克力3mm / 皮革 / 牛皮纸板 / 松木 / 未知材料占位）。
- `applyMaterial(attr, preset, mode)`：把 preset 对应 mode 的推荐值并入 attr（用户已手动改的字段不覆盖——通过"是否材料默认态"标记，首发简化为"选材料即整体填充，之后手改生效"）。

### 2.2 接入（注意：SetLaserAttrCommand 是整体替换，不是合并）
- **现状**：`SetLaserAttrCommand(targets, attr)` 内部是 `object.laser = { ...attr }`——**整个覆盖**，且只收完整 `LaserAttr`。而 `applyMaterial` 产出的是 `Partial<LaserAttr>`（只给推荐字段）。直接喂会清掉用户其它字段、且类型不符。
- **做法**：选材料时，先取当前有效参数 `resolvedLaser(project, object)` 作底 → `applyMaterial` 把该材料对应 mode 的推荐值并上去，合成**完整 LaserAttr** → 再走 `SetLaserAttrCommand`。即"合并在 Command 之外完成，喂进去的是完整 attr"。可撤销（走 MutateCommand 快照）。
- "未知材料" → 不触发上述动作，保持 `resolvedLaser` 的 `{...DEFAULT_LASER, ...layer, ...object}` 回退（R2.3，行为不变）。
- 材料不持久成 SceneState 字段（首发），只作为"填参数的动作来源"；避免动 SceneState 根结构。

## 3. R3 — 节点编辑

### 3.1 Command（`core/commands.ts`）
几何仍是 `Geometry2D`（折线轮廓），节点编辑=改某对象某 contour 的点数组。**复用现有 `ReplaceGeometryCommand`**——节点操作本质是算出新 Geometry2D 后整体替换，天然可撤销。节点算法放纯函数 `core/nodeOps.ts`：
- `insertNode(geom, locator, point)` / `deleteNode(geom, locator)` / `moveNode(geom, locator, point)` / `breakNode(geom, locator)`（闭合→开放）/ `simplify(geom, tolerance)`（Ramer–Douglas–Peucker 减点）。
- `locator` = { kind:'closed'|'open', contourPath, index }，定位到具体点。
- **调用形态对齐现有签名**：`ReplaceGeometryCommand(ids: string[], geometries: Map<id, Geometry2D>, label)`。节点编辑是单对象，故 `new ReplaceGeometryCommand([objId], new Map([[objId, newGeom]]), 'Edit nodes')`。不要按 `(objectId, geometry)` 写——那不是现有签名。

### 3.2 交互（shell）
- 进入节点编辑模式：工具态切换（非 Command，纯 UI 态）；渲染层把选中对象的节点画成可拖手柄。
- 每次确定的节点改动 → 构造 `ReplaceGeometryCommand(objectId, newGeometry)` 经 store 执行（可撤销/重做）。移动中可用临时预览，落点才提交 Command（避免拖拽产生海量 undo，按一次拖拽=一步）。
- 退出模式回正常选择态。
- 不做曲线控制柄（几何无曲线段）、不强求剪刀（断开已覆盖基本诉求）。

## 4. R4 — 文字排版

### 4.1 元数据（`core/types.ts`）
`SceneObject` 加可选字段，保留文字可再编辑：
```ts
interface SceneObject {
  ...
  text?: { content: string; fontPath: string; size: number; lineHeight?: number };
}
```
- 可选字段 → 不影响旧工程/非文字对象；序列化随 scene.json 自动往返（R4.3）。

### 4.2 生成链路（`core/loaders/text.ts`）
- `textToFragment` 已有 `size`/`fontPath` 入参 → 产出的 object 一并写入 `text` 元数据。
- 多行 + 行距：`textToFragment` 支持 `\n` 拆行，按 `lineHeight * size` 逐行偏移 Y 调 `font.getPath`，合并几何。
- 改字体/字号/内容：UI 读对象 `text` 元数据 → 改值 → 重新 `textToFragment` → 替换几何 **并同步更新 `text` 元数据**。注意 `ReplaceGeometryCommand` 只改 `geometry`、不碰 `text` 字段，而几何与元数据必须同一步原子更新（否则撤销后两者不一致）。故此处**用一个 `MutateCommand`**（label 'Edit text'）在同一函数里既 set geometry 又 set text，走整树快照回滚，保证一致。不要拆成两个 Command。

### 4.3 交互（shell）
- 文字创建/编辑弹窗补：字体 select（来源 `availableFontPaths()`）、字号输入（替代写死 36）、行距输入。
- 选中已有文字对象可"编辑文字"再次打开弹窗，预填元数据。
- 不做字重合成/kerning/沿路径（R4.4）。

---

## 5. 测试策略（core 纯函数为主，对齐现有 Vitest）
- R1：`cam.spec` 加 engrave-line 走描边不走 hatch、scanMode uni 不翻转、kerf/overcut 进路径、新参数进 gcode；`project.spec` version 1 工程升级加载。
- R2：`material.spec` applyMaterial 并参数、未知材料回退。
- R3：`nodeOps.spec` 五操作各出正确 Geometry2D；经 ReplaceGeometryCommand 的 apply/invert 往返。
- R4：`text.spec` size/lineHeight 影响几何、多行偏移；元数据序列化往返（project.spec）。

## 6. 边界（不碰）
- 不动 SceneState 根结构（无多画布、材料不入 scene 字段）。
- 不碰 AI/设备/云链路；G-code 的 airAssist/zOffset/续雕只"带到输出"，真机行为留 iot。
- 不做曲线节点、富文本、云材料库。
