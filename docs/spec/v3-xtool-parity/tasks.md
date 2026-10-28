# V3 — xtool 功能追平（一期四件）— Tasks

> 依据 requirements.md + design.md。整包执行，R1 参数模型先定型（R2 依赖它）。每件自带单测。

## 阶段 1：R1 CAM 补齐（先做，定型参数模型）
- [x] 1.1 `types.ts`：`LaserMode` 加 `engrave-line`；`LaserAttr` 加 kerf/zOffset/airAssist/scanMode/overcut/resumeFromBreak（全可选）；`DEFAULT_LASER` 补默认。
- [x] 1.2 `cam.ts`：`generateLaserJob` 改三/四分支——engrave-line 走描边+grayscale 折算；engrave/depth 的 scanMode='uni' 禁翻转；cut 接 kerf（offsetGeometry 半割缝）+ overcut 末段延长。
- [x] 1.3 `cam.ts`：`LaserPass` 透传新参数；`laserJobToGcode` 映射 airAssist(M8/M9)、zOffset(G0 Z)、resumeFromBreak(注释)。
- [x] 1.4 `project.ts`：`FORMAT_VERSION` 1→2；`loadCavo` 改为"≤当前版本升级加载，缺省补默认"，>当前版本才报错；保存写 v2。
- [x] 1.5 UI：加工面板 3 个 tab（线条雕刻=engrave-line / 填充雕刻=engrave，含"深度雕刻2.5D"子开关→depth / 线条切割=cut）+ 按参数矩阵显隐工艺参数项。
- [x] 1.6 单测：engrave-line 描边、scanMode uni、kerf/overcut 进路径、新参数进 gcode、v1 工程升级加载。

## 阶段 2：R2 材料预设（接 R1 参数模型）
- [x] 2.1 `core/material.ts`：`MaterialPreset` 类型 + `MATERIAL_PRESETS` 内置表（≤6，含未知材料占位）+ `applyMaterial`。
- [x] 2.2 接入：选材料=对选中对象/图层按推荐参数走 `SetLaserAttrCommand`（可撤销）；未知材料回退 DEFAULT_LASER（行为不变）。
- [x] 2.3 UI：材料 select（替"未知材料"占位），选后参数填充、用户可手改覆盖。
- [x] 2.4 单测：applyMaterial 并参数、未知材料回退、预设表读取。

## 阶段 3：R3 节点编辑（独立，不碰加工）
- [x] 3.1 `core/nodeOps.ts`：insertNode/deleteNode/moveNode/breakNode/simplify（RDP）五个纯函数 + locator 定位。
- [x] 3.2 接入：节点改动经 `ReplaceGeometryCommand` 提交（一次拖拽=一步 undo）。
- [x] 3.3 UI/render：节点编辑模式切换 + 选中对象节点画可拖手柄 + 操作工具条（插入/删除/断开/简化）+ 退出。
- [x] 3.4 单测：五操作各出正确 Geometry2D；ReplaceGeometryCommand apply/invert 往返还原。

## 阶段 4：R4 文字排版（链路已通，补可编辑性）
- [x] 4.1 `types.ts`：`SceneObject` 加可选 `text { content, fontPath, size, lineHeight? }`。
- [x] 4.2 `loaders/text.ts`：`textToFragment` 写入 text 元数据；支持 `\n` 多行 + lineHeight 逐行 Y 偏移。
- [x] 4.3 接入：改内容/字体/字号 → 重新 textToFragment → 同一步替换几何 + 更新元数据。
- [x] 4.4 UI：文字弹窗加字体 select（availableFontPaths）+ 字号 + 行距；选中文字可再次编辑预填。
- [x] 4.5 单测：size/lineHeight 影响几何、多行偏移、text 元数据序列化往返。

## 阶段 5：收口
- [x] 5.1 i18n：新增文案（三类加工/工艺参数/材料名/节点工具/文字项）补 en+zh，无裸英文。
- [x] 5.2 `npm test` 全绿（覆盖 R5 全部）。
- [x] 5.3 `npm run build` 过。
- [x] 5.4 旧 .cavo（v1）回归：打开不报错、参数取默认、对象不丢。

**产出**：三类加工+工艺参数、材料预设填参、节点编辑、文字可编辑；旧工程兼容；单测全绿 + build 过（验收 1–6）。

## 不在本 spec
多画布、素材库、案例库、生成器、智能排料、图像调节/抠图、加工台夹具模式；曲线节点、富文本、云材料库、材料测试阵列；AI/设备/云（留 mako/iot/云）。
