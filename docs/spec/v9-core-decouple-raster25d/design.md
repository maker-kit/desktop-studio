# V9 · 核平台无关化 + 真 2.5D — Design

> 依据 requirements.md。本文说清四件：①平台 service 接口形状；②4 文件各注入什么、怎么改；③核独立编译边界怎么立；④真 2.5D 灰度→功率映射算法。
> 原则：依赖倒置（准则四）、奥卡姆（准则二，不加用不到的抽象）、不碎片化（准则一，同能力一个接口）。

---

## 第一部分 · 解耦

### 1.1 本质一句话

核现在的耦合不是 import，是**直接摸全局浏览器对象**。所以修法不是"挪代码"，是**把 4 个全局能力收敛成一个注入的 `CorePlatform` 门面**：核向门面要能力，平台（Electron renderer / 测试）实现门面。依赖方向没变（UI→core），只是把"环境自带"改成"显式接收"。

### 1.2 平台 service 接口（`src/core/platform.ts`，新增）

一个门面接口聚合 4 类能力——**不按文件拆 4 个接口（那是碎片化）**，按能力聚合成一个 `CorePlatform`，纯数据进出，签名里**零 DOM 类型**：

```ts
// src/core/platform.ts —— 核唯一的平台能力入口。实现由 UI/测试注入。
export interface RasterImage {
  width: number;
  height: number;
  rgba: Uint8Array;   // 长度 = width*height*4
}

// SVG 解析产出的平台无关节点（不暴露 DOM Element）。
export interface SvgNode {
  tag: string;                      // 小写标签名
  attrs: Record<string, string>;    // 属性名→值
  children: SvgNode[];
}

export interface CorePlatform {
  // —— 文件/字体 IO（text.ts / 下载）——
  readFile(path: string): Promise<Uint8Array>;
  fontPaths(): Promise<string[]>;
  download(name: string, bytes: Uint8Array, mime: string): void | Promise<void>;

  // —— 位图解码（bitmap.ts / 真 2.5D 共用）——
  decodeImage(bytes: Uint8Array, mime: string): Promise<RasterImage>;

  // —— 位图描摹（bitmap.ts）——
  traceBitmap(bytes: Uint8Array, mime: string): Promise<string>;  // → SVG 字符串

  // —— XML/SVG 解析（svg.ts / bitmap.ts 清洗）——
  parseSvg(text: string): SvgNode;            // 根节点
  serializeSvg(node: SvgNode): string;        // 清洗后回写（bitmap removeLightPaths 用）
}

// 注入入口：应用启动 / 测试 setup 调一次。
let platform: CorePlatform | null = null;
export function setCorePlatform(p: CorePlatform): void { platform = p; }
export function corePlatform(): CorePlatform {
  if (!platform) throw new Error('CorePlatform not injected');
  return platform;
}
```

要点：
- `SvgNode` 把"可遍历的元素树"抽象成平台无关结构——`svg.ts` 的 `walkSvg` 从吃 `Element` 改成吃 `SvgNode`（纯字段访问，逻辑不变）。这样**DOM 解析被关在平台实现里**，核只认 `SvgNode`。
- `decodeImage` 一个方法同时服务 bitmap 描摹回退和真 2.5D 的灰度解码——**同能力不切碎**。
- `traceBitmap` 把"主进程 vtracer + imagetracerjs 回退"整条链收进平台实现；核只要"bytes→SVG"。

### 1.3 四个文件各改什么（行为等价）

| 文件 | 现状摸的全局 | 改成 |
|---|---|---|
| `loaders/svg.ts` | `new DOMParser().parseFromString` + 遍历 `Element`（getAttribute/children/nodeName） | `corePlatform().parseSvg(text)` 得 `SvgNode`；`walkSvg` 参数 `Element`→`SvgNode`，`element.getAttribute(k)`→`node.attrs[k]`、`element.children`→`node.children`、`nodeName`→`node.tag`。**路径数学/矩阵全不动。** |
| `loaders/bitmap.ts` | `window.cavoNative.traceBitmap`、`Blob`+`createImageBitmap`+`canvas.getImageData`、`DOMParser`/`querySelectorAll`/`XMLSerializer` | 描摹→`corePlatform().traceBitmap`；解码→`corePlatform().decodeImage`（回退路径的 imagetracerjs 移到平台实现里）；`removeLightPaths` 清洗→`parseSvg`+遍历 `SvgNode` 删浅色 path + `serializeSvg`。`isLightColor`/`isMeaningfulObject` 纯函数不动。 |
| `loaders/text.ts` | `window.cavoNative.fontPaths/readFile` | `corePlatform().fontPaths()` / `corePlatform().readFile(path)`。opentype 解析、字形→几何全不动。 |
| `project.ts` | `downloadBytes` 里 `Blob`/`URL.createObjectURL`/`document.createElement('a')` | `downloadBytes` 改为 `corePlatform().download(name, bytes, mime)`。`saveCavo`/`loadCavo`（fflate）本就纯，不动。 |

**纯算法零改动**是解耦不出回归的关键：改的只是"从哪拿平台能力"，不是"算什么"。

### 1.4 平台实现（UI 侧，`src/renderer/.../platform/`，新增）

renderer 实现 `CorePlatform`，把现在散在核里的 DOM 逻辑**原样搬过来**：
- `parseSvg`：`DOMParser` → 递归把 `Element` 转成 `SvgNode`。`serializeSvg`：`SvgNode` → 字符串（或用 `XMLSerializer` 等价回写）。
- `decodeImage`：现 `imageDataFromBytes`（Blob+createImageBitmap+canvas）搬来。
- `traceBitmap`：现 `traceToSvg`（cavoNative.traceBitmap 主选 + imagetracerjs 回退）搬来。
- `readFile/fontPaths/download`：包 `window.cavoNative` + 现 `downloadBytes` 的 anchor 逻辑。
- 启动注入：`main.tsx`/`App` 初始化时 `setCorePlatform(new RendererPlatform())`，在任何导入/CAM 调用前。

测试侧：vitest 环境是 jsdom，可提供一个基于 jsdom 的实现（或在 test setup 注入），保证现有 loaders/text 单测不退化。**测试用例改动限于"注入 platform"这一行 setup，不改断言。**

### 1.5 核独立编译边界（R4）

不拆仓、不迁目录，只在 `src/core` 内补两个边界文件 + 调一处 import：

1. **`src/core/package.json`**（新增）：声明核的依赖子集——`clipper2-wasm` / `fflate` / `opentype.js`。**不含** pixi/react/electron。标 `"type": "module"`、`exports` 指向核入口（可加 `src/core/index.ts` 汇总导出）。
2. **`src/core/tsconfig.json`**（新增）：`include: ["."]`，**`lib: ["ES2022"]`（无 `DOM`/`DOM.Iterable`）**，`moduleResolution: "Bundler"` 可留但不依赖 Vite 专用语法。这是平台无关的**门禁**：残留任何 `window/document/Blob` 会在此 `tsc` 报错。
3. **`geometryOps.ts` 去 Vite 耦合**：现 `import wasmDataUrl from 'clipper2-wasm/dist/es/clipper2z.wasm?inline'` 是 Vite 专用。改为**核不内联 wasm**——`initGeometryOps(wasmBinary?: Uint8Array)` 接收二进制由调用方传入（UI 侧用各自打包器加载 wasm 再传入；或从 clipper2-wasm 包的标准入口加载）。核侧只 `Clipper2Z({ wasmBinary })`，不认 `?inline`。`types.d.ts` 的 `declare module '*.wasm?inline'` 移出核的类型范围（留给 renderer tsconfig）。

> 根 tsconfig 保持编译整个 app（含 DOM）不变；核 tsconfig 是**附加的更严门禁**，CI/本地跑 `tsc -p src/core/tsconfig.json --noEmit` 验证平台无关性。一期仍是一个仓、一个 app 构建，只是核多了一道可独立编译的校验。

### 1.6 依赖方向防回退（R5）

加一条可执行校验（脚本或测试）：grep `src/core/**/*.ts`（排除 `*.test.ts`）命中 `window.|document.|DOMParser|XMLSerializer|createImageBitmap|new Blob|URL.createObjectURL` 或 import `pixi|electron|react|../render|../renderer|../shell` 即失败。挂进 `npm test` 或单独 script，防后续回潮。

---

## 第二部分 · 真 2.5D

### 2.1 本质一句话

伪 2.5D：功率 = `对象标量 grayscale / 100 × power`，整个对象一个值。
真 2.5D：功率 = `f(该加工点所在像素的灰度)`，**每个点不同**。
所以核心是把"一张灰度栅格"按扫描行扫过去，**边扫边按像素灰度定功率**，相邻同功率合并成段，输出段级变功率 G-code。

### 2.2 数据来源（R6）

位图导入链路 `bytes→trace→SVG→丢像素` 保留不动（那是矢量用途）。真 2.5D 新开一条**取栅格**的路：
- 对象若由位图导入，其源 asset 的 `bytes+mime` 仍在 `project.assets`（`addAsset` 存了原始字节）。
- 新增：`RasterSource = { gray: Uint8Array /*0–255, 长 w*h*/, width, height, worldRect: Rect }`。
- 由 `corePlatform().decodeImage(bytes, mime)` 得 RGBA → 取灰度（复用 `imageOps` 的灰度加权 `0.299R+0.587G+0.114B`，**灰度算法与现有一致，不新造**）→ 配合对象 transform 得 `worldRect`（图像在画布 mm 坐标的位置与大小）。
- `SceneObject` 需能关联其源 asset（现有 `assets` 按 hash 存；若对象未留 assetId，design 落点：导入位图时在对象上记 `sourceAssetId`，最小字段，供 CAM 回取栅格）。**这是本期唯一的 scene 数据扩展，报备为"真 2.5D 必需"。**

### 2.3 灰度→功率映射（R7，纯函数）

```ts
// src/core/raster.ts（新增）—— 纯函数，零平台依赖。
export interface RasterMap {
  minPower: number;   // 白端功率（默认 0 = 不烧）
  maxPower: number;   // 黑端功率（默认取 laser.power）
  gamma: number;      // 灰度→功率曲线，默认 1（线性）
  white: number;      // ≥此灰度视为白、跳过（默认 250）
}

// 灰度 0(黑)–255(白) → 功率 0–100。深色高功率。
export function grayToPower(gray: number, m: RasterMap): number {
  if (gray >= m.white) return 0;                    // 白跳过
  const t = 1 - gray / 255;                          // 0(白)..1(黑)
  const shaped = Math.pow(t, m.gamma);
  return m.minPower + (m.maxPower - m.minPower) * shaped;
}
```

### 2.4 扫描 + 段合并（R7）

```
对 worldRect 按 lineInterval(mm) 逐行(y)：
  该行对应图像的一行像素（worldRect→图像像素行做坐标映射，最近邻）
  沿 x 遍历像素：grayToPower 得每像素功率
  把连续「同功率(量化到步进，如 1%)」的像素合并成一段 {x0,x1,power}
  功率=0 的段跳过（空走，不发光）
  双向扫描(scanMode='bi')时奇偶行方向交替，减空走
产出：RasterPass = 一串 {y, segments:[{x0,x1,power}]}（已是世界 mm 坐标）
```

- **段合并**是控制 G-code 体积的关键：不是每像素一条指令，是"同功率连续像素一段"。
- 行间距 `lineInterval` 对应 DPI（如 0.1mm ≈ 254 DPI），给合理默认，UI 可调。

### 2.5 CAM 集成（R7/R8）

- 新增模式 `raster`（扩 `LaserMode`）。`CamUnit` 增可选 `raster?: RasterSource`（位图对象在 `extractCamUnits` 时解码填充；非位图对象无此字段）。
- `buildPass`：`mode==='raster'` 分支 → 调扫描+映射产出**段级变功率**的路径表示。为承载"每段不同功率"，`LaserPass` 增可选 `rasterRows?: RasterRow[]`（`{y, segments:[{x0,x1,power}]}`），与现有 `paths`/单一 `power` 并存——raster pass 用 `rasterRows`，其余模式照旧用 `paths`。**不动现有 cut/engrave/depth 的产出结构。**
- `laserJobToGcode`：`pass.rasterRows` 存在时走栅格分支——每段 `G0` 到段首、`M3 S{grayToPower→S}`、`G1` 到段尾、功率变化处换 `S`；行间 `G0` 空走。现有矢量分支完全不变。

### 2.6 可验证产出（R8）

单测构造一张**黑→白水平渐变**灰度图（如 256×1，gray[x]=x）：
- 断言：栅格雕刻产出的段功率**随 x 递减**（左黑高功率→右白功率 0），白端跳过。
- 导出 G-code 断言：一行内 `S` 值随 X 单调变化（非整行同一 S）。样例 G-code 落 `docs/spec/v9-.../sample-raster.gcode` 佐证。

### 2.7 UI 最小接通（R9）

- LaserPanel 的 mode 下拉加 `raster`（i18n 文案）。选中位图对象 + raster 模式 → 预览/导出走通。
- 映射参数：`lineInterval` + `maxPower`(默认取 power) + `gamma`(默认 1) + `white`(默认 250) 给默认，UI 至少暴露 `lineInterval`。不做曲线编辑器。
- 预览链路必须与导出一致：`extractCamUnitsWithRaster` 解码源资产 → `runCam(units)`（Worker/fallback）→ Pixi 预览同时绘制 `paths` 与 `rasterRows`。不能再走同步 `laserCAM.generate(scene)`，否则 raster 无源栅格、预览为空。

---

## 3. 奥卡姆边界（明确不做，防膨胀）

- 不抽 4 个独立接口——一个 `CorePlatform` 门面（准则一不碎片化）。
- 不迁目录、不拆仓——只在 `src/core` 内补 package.json/tsconfig（一期不拆仓）。
- 不改描摹/灰度/zip/布尔算法本身——解耦只换"从哪拿能力"。
- 真 2.5D 不引新依赖、不做 dithering 多选、不做曲线编辑器——一条线性+gamma 映射立住即可。
- 不碰 agent/device 桩、不做矢量导出/曲线原语/厂商指令。

## 4. 风险与上报

- **最大改动点**：`SceneObject` 加 `sourceAssetId`、`LaserMode` 加 `raster`、`LaserPass` 加 `rasterRows`、`CamUnit` 加 `raster`。都是**向后兼容的可选扩展**（旧 .cavo 无这些字段照常打开，`formatVersion` 不需升或仅 minor）。若总架构认为 scene 扩字段需单独批，此处停等。
- 解耦若发现第 5 个文件也摸全局 DOM（预判无，4 文件已全覆盖），停等上报。
- 预计**零新依赖**。
