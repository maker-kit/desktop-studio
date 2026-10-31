# V9 · 几何/CAM 核平台无关化 + 真 2.5D — Requirements

> 作者：codex.maker桌面架构。供总架构审核 → code agent 执行。
> 依据：盘点结论（核靠全局 DOM 隐性耦合 4 文件；2.5D 是标量伪 2.5D）+ `xt-line/docs/工程准则.md` + `maker-kit架构决策-正式版.md`（§4 分层/依赖倒置、§10「2.5D 做到业界顶格」）。
> 范围硬边界：**只做两件**——① 核与 UI 解耦（依赖注入 + 核独立边界）；② 真 2.5D（逐像素灰度→功率/深度）。其余不碰。

## 0. 核心（本质，先讲为什么是这两件）

**两件事本质不同、互相独立，合一份是因为都属「把核做扎实、为多端留接缝」这一主题，且都只动 `src/core`、不铺新功能。**

- **解耦**：核现在是"看着单向、实则靠全局浏览器对象（`window`/`document`/`DOMParser`/`Blob`/Canvas）隐性耦合"。依赖方向本就是 UI→core，但 4 个文件直接摸全局 DOM，使核**无法脱离浏览器/打包器独立编译**。本质问题：**核把"平台能力"当成环境自带，而不是当成依赖显式接收**。修法就一句——**把平台能力抽成接口，由平台注入（依赖倒置，准则四）**。
- **真 2.5D**：当前 `grayscale` 是对象上一个 0–100 的**标量**，整体缩放功率。这不是 2.5D，是"统一降功率的面雕"。真 2.5D 的本质是**每个加工点的功率/深度由该点的图像灰度决定**（深色=高功率/深雕，浅色=低功率/浅雕）。要把"一张灰度图"真正喂进 CAM，产出**逐像素功率调制**的扫描路径。

两件都要求：**核不反向依赖 UI（准则四，解耦后保持）**；**只做立住核心所必需的，不顺手重构（准则二奥卡姆）**。

---

## 1. 功能需求 · 解耦（R1–R5）

### R1 平台 service 接口（核只依赖接口，不摸全局）
- 在 `src/core` 定义一组**平台能力接口**，覆盖 4 文件实际用到的全局能力，不多定义：
  - **文件/字体 IO**：读文件字节、列字体路径（text.ts 的 `window.cavoNative.fontPaths/readFile`）。
  - **位图解码**：位图字节 → RGBA（bitmap.ts 的 `Blob`+`createImageBitmap`+`canvas.getImageData`）。
  - **位图描摹**：位图字节 → SVG 字符串（bitmap.ts 的 `window.cavoNative.traceBitmap` + imagetracerjs 回退）。
  - **XML/SVG 解析**：SVG 文本 → 可遍历的元素树（svg.ts 的 `DOMParser`；bitmap.ts 的 `DOMParser`/`XMLSerializer` 清洗）。
  - **文件下载/保存**：name+bytes → 落盘（project.ts 的 `downloadBytes`）。
- 接口是**纯数据进出**（Uint8Array / 字符串 / 结构化节点），不暴露任何 DOM 类型（`Element`/`Blob`/`Document` 不进接口签名）。
- 核通过一个**注入入口**（如 `setPlatform(platform)` / 构造参数）拿到实现；核内任何地方不再出现 `window`/`document`/`DOMParser`/`Blob`/`createImageBitmap`。

### R2 四个文件改为依赖注入（行为等价）
- `loaders/svg.ts`、`loaders/bitmap.ts`、`loaders/text.ts`、`project.ts` 改成**经注入的 service 取平台能力**，解析/描摹/下载的**行为与现状逐字节等价**（同一输入产同一几何/同一字节）。
- 纯算法部分（`parsePathData`/`arcPoints`/矩阵/几何构造/zip 读写/像素运算）**原样保留，不动**。

### R3 Electron/浏览器侧提供实现并注入
- 在 UI 侧（renderer）实现这组接口（用现有 `window.cavoNative` + DOM + 现有 vtracer/imagetracerjs 逻辑），在**应用启动时注入核**。
- 测试侧（vitest / jsdom / Node）提供对应实现或用 jsdom 现状，保证单测/e2e 不退化。

### R4 核独立编译边界
- 给 `src/core` 补**独立 `package.json`（声明自己的依赖子集：clipper2-wasm/fflate/opentype.js，不含 pixi/react/electron）+ 独立 `tsconfig`**。
- 独立 tsconfig **不开 `lib: DOM`**：核必须在无 DOM 类型环境下 `tsc` 通过——这是"平台无关"的**可验证门禁**（有任何残留 DOM 用法会在此暴露）。
- `geometryOps.ts` 的 `?inline` wasm import（Vite 专用）换成**不绑打包器的加载方式**（核不认 Vite 语法也能编译），UI 侧按各自打包器加载 wasm。
- 目标判据：**核能脱离 renderer 的 tsconfig、脱离 Vite，独立 `tsc --noEmit` 通过**。

### R5 依赖方向不回退
- 解耦后核仍严格不 import 任何 UI（pixi/electron/react/`src/render`/`src/renderer`/`src/shell`）。加一条可执行校验（见验收）防回退。

---

## 2. 功能需求 · 真 2.5D（R6–R9）

### R6 灰度栅格进入 CAM（数据来源打通）
- 位图导入当前 `bytes → trace → SVG → 丢像素`。真 2.5D 需要**保留原始灰度栅格**作为加工数据源。
- 提供从资产（`assets` 里的原始 bytes+mime）解码出**灰度栅格**（宽/高 + 每像素 0–255 灰度 + 该图在画布上的世界矩形）的能力。解码走 R1 的位图解码 service（平台无关）。
- 不破坏现有"位图 trace 成矢量"的路径——真 2.5D 是**新增的一种加工来源**，与矢量描摹并存。

### R7 逐像素灰度→功率/深度映射（核算法）
- 新增加工模式（如 `raster`，或扩 `depth` 的真栅格分支——取对架构更省的一种，design 定）：对一张灰度栅格，按**扫描行**生成路径，**每一段的功率由该段覆盖像素的灰度决定**（可配置映射：灰度→功率曲线、黑/白端点、gamma）。
- 映射是**纯函数**：`(灰度 0–255, 映射参数) → 功率 0–100`（和可选 depth）。深色→高功率/深，浅色→低功率/浅，白=不加工（跳过）。
- 扫描参数：行间距（DPI/line interval）、扫描方向（单/双向，复用 `scanMode`）。相邻同功率像素**合并为一段**（不是每像素一条指令，控制 G-code 体积）。

### R8 输出逐像素功率的 G-code（可验证产出）
- `laserJobToGcode` 支持**段级变功率**：栅格雕刻一行内随灰度变化输出不同 `S` 值（现状一个 pass 单一 power，不够）。
- 判据：**给一张灰度图（如黑→白水平渐变），产出的 G-code 里 `S` 值随 X 单调变化**，而不是整行同一个 S。这是"真 2.5D"与"伪 2.5D"的分水岭断言。

### R9 UI 最小接通
- 栅格雕刻模式在现有 LaserPanel / 加工流程里**最小可触发**（选中位图对象 → 选 raster 模式 → 预览/导出 G-code 跑通）。
- 映射参数给**合理默认**，UI 暴露最小必要项（至少能选 raster 模式 + 行间距）。不做复杂曲线编辑器（奥卡姆，留后）。

---

## 3. 验收（总架构据此判完成）

### 解耦
1. `src/core` 全目录 grep `window\.|document\.|DOMParser|XMLSerializer|createImageBitmap|new Blob|URL\.createObjectURL` → **零命中**（测试文件除外）。
2. 核用**独立 tsconfig（无 DOM lib）独立 `tsc --noEmit` 通过**。
3. 核 grep import `pixi|electron|react|../render|../renderer|../shell` → 零命中。
4. SVG/DXF/位图导入、文字转路径、.cavo 存读、G-code 下载——**功能与改造前等价**（现有单测 + e2e 全绿）。

### 真 2.5D
5. 新增单测：黑→白水平渐变灰度图 → 栅格雕刻 → 断言**功率段随灰度单调变化**（非整体标量），白像素跳过。
6. 导出 G-code 样例：同一渐变图，G-code 中一行内 `S` 随 X 变化（给出样例文件佐证）。
7. 现有 CAM 单测（cut/engrave/hatch/现有 depth→repeat）不退化。

### 工程
8. `build`（含类型检查）+ `vitest` 全绿；`e2e`（playwright）不退化。
9. 只动 `src/core` + 必要的 UI 注入点 + 新增核 tsconfig/package.json；无无关重构（diff 自证）。

---

## 4. 明确不做（本期）

- mako 接 core（agent/device 桩不动）。
- 矢量导出（SVG/DXF）、IR 曲线原语、厂商专有指令、嵌套排版。
- 位图描摹算法本身的改动（只把它从全局依赖改成注入，算法不变）。
- 复杂灰度曲线编辑器 / 抖动(dithering)算法多选（本期一条合理映射立住即可，dither 若非立核心所必需则留后）。

## 5. 需上报总架构的点（遇到即停、回报）

- 解耦牵动范围**超出这 4 文件 + 必要注入点**（如发现第 5 个文件也摸全局 DOM）。
- 真 2.5D 需**引新依赖**（预判：解码/描摹复用现有 vtracer/imagetracerjs，映射与扫描自研，**预计零新依赖**；若需 dither 库等再报）。
- 核独立 package.json/tsconfig 的**落点与一期不拆仓**有张力时（本期只在 `src/core` 内补边界文件，不迁目录、不拆仓）。
