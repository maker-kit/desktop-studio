# 桌面三维场景实施规格

状态：开发中。视觉与交互基线为 `ba8caa9` 的原型和 `33e0460` 的实施分工；本文件只记录桌面接线、依赖与实际缺口，不复制 SDK 的领域规格。

## 范围与事实来源

先贯通单板榫卯桌的三维部件与二维排版，再用同一三维视口接入玻璃内雕。右侧沿用编辑/加工，AI 沿用左侧 mako-tools，手动和 AI 共享 SDK 事务、修订、失效与保存。不开通用 CAD、装配求解或家具平台，不使用 Qt Quick 3D，不把 HTML 演示算法复制进生产。

工程唯一事实是 maker-sdk 的 `.cavo v3`，三维采用 `space3d`：毫米、右手系、Z 向上，column-major 矩阵，`world = parentWorld * local`。二维仍为毫米、左上原点、Y 向下。两种视口保持各自相机/缩放；显示转换不修改工程。相机、拾取、高亮、操作柄、爆炸偏移、装配步骤属于桌面派生显示，不写回节点装配位置。拖动中暂态预览，释放提交一个带 expectedRevision 的 SDK 原子事务，取消/冲突恢复 SDK 快照。

范例集中于 `example/proj`，通用加载，不按范例 ID 在 QML 或控制器分支造几何。真实工程使用原尺寸；原有 1:10 桌子数据在 SDK 全尺寸板件就绪后替换。视口首先改为从工程 canvas 和实际内容计算适应范围，消除固定 400×280 限制。

## 现有 SDK 接线

基础接线原使用 SDK `8109ef1d2a4cc2435c996d217bb638cdb7e8c1ef`（GLB 保存哈希问题已修复）。最新已交付 SDK 为 `c6f1b2c3f4297ec77f3681325d5f7135148a0e0e`，动态库 SHA-256 `b54a377a35037dd8d05ec1ce017189a2ad69151c94f3dd4ea13526575517cb3c`，已用现有 mesh 导入、历史、保存重开与离屏 Main 接线做兼容检查。新增 points task 与 `space3d v2` surface binding 已由 SDK 提供，桌面领域接线仍待完成，不能视为已经可体验。构建 manifest 中的 source checkout revision 仅记录配置时源码状态，不能代替预构建动态库的交付版本。

| 能力 | 桌面消费方式 | 当前状态 |
| --- | --- | --- |
| 快照/定义/实例/层级 | `maker_project_scene` 的 space3d | 已接稳定 ID、父子层级、世界矩阵与镜像状态，右侧树选择与视口共享选中态 |
| 节点变换/重挂 | 现有 apply：set3dNodeTransform / reparent3dNode | 已接精确作者 double 矩阵、expectedRevision 与反向历史；右侧局部位置编辑不改线性变换 |
| GLB/受限 glTF | `maker_project_start_import_gltf` + task/reader 所有权 | 已接异步适配、导入入口与错误交互；导入无删除逆操作，成功后重置历史 |
| 几何资产 | `maker_project_open_asset_reader`，按源 revision/hash 读取 | 已解码不可变 C++ MeshAsset，按 hash 共享 CPU/GPU 网格；大几何不进 QML |
| 保存重开 | 现有 save/HEAD/check/archive | GLB 真实 SDK 保存重开检查通过，共用工程格式 |

不得从资产文件旁路建立另一套工程模型；大几何不经 QML QVariant 数组传输，渲染缓存按资产 hash 复用，实例仅持矩阵和稳定 ID。

## 渲染集成与依赖审核

既定渲染器为 Filament，只属于桌面应用。总架构已批准固定 Filament 1.80.0，commit `c26a2a880bec5862522af18dcaead96910719fb0`，官方 macOS 包 SHA-256 `b514ec6dc8d6026e70f6e0dc9673b1c5748060a4be5137aea8502a46d740fb6b`。构建通过显式 `CAVO_FILAMENT_ROOT` 使用外部依赖，校验全部静态库、Engine 头文件及同版本 matc 的哈希；不自动下载或 vendor。未配置或环境不支持时明确显示渲染不可用。

依赖来源、哈希与最终链接闭包见 `app/scene3d/filament-provenance.json`，完整 Filament/传递依赖及 compiler-rt 许可保存在 `filament-notices.txt`，随配置后的分发安装。GLB 导入属于 SDK，不接 gltfio，不引入移动端打包。

正式生产接缝为 Filament 离屏原生 Metal 纹理经公开 `QSGMetalTexture` 合成到 Qt Quick。禁止 native 子窗口、Qt Quick 3D、自制软件渲染或 CPU 读回替代。两侧使用同一 Metal device、各自 command queue；三槽纹理分别跟踪 Filament 完成、Qt Scene Graph 持有和 Qt GPU 完成，在全部释放后才复用。工程 root/revision 与输入 generation 隔离旧帧。Objective-C++ 仅封装 Metal 接缝，不泄漏到工程领域。

三维视口共用相机、GPU 几何、稳定 ID 拾取、高亮和变换操作柄。三角网格和点集使用明确不同的渲染拓扑。空间/体积检查消费 SDK 世界 bounds/诊断；不得把屏幕投影当几何判断。

先前独立真实窗口探针已证实 WindowContainer 抢占原位置 QML 浮层输入，因此放弃该路径。此前原生纹理合成探针曾覆盖同 device、独立 queue、多帧复用与浮层点击，但这些结果不能代替产品集成 GPU 验证。当前产品源码已接中央 SceneViewport、网格缓存、拾取、高亮、相机及右侧编辑，并通过构建与离屏 Main/SDK 检查；实际 GPU 产品渲染仍未验证。透明玻璃、点集、gizmo 与两个场景的领域 UI 仍未完成。

## 单板榫卯桌

真实整桌 1200×700×740 mm，一张 2440×1220×18 mm 板材提供桌板 1、侧腿板 2、横梁 2，顶部榫头、四个桌板榫眼、腿板榫眼及横梁端榫由领域数据提供，无外购连接件。定义/实例 ID 贯穿三维整体/爆炸/装配、部件树与二维排版。

整体尺寸与部件参数编辑通过 SDK 重新生成或编辑板件；二维排版是同一板件的派生布局，不把三维装配矩阵写成排版位置。边界/间距诊断及同源切割计划由 SDK 返回；未接入时禁用相应预览并显示真实原因。材厚实测、公差、刀具内角避让和承载未经验证，不输出可投产声明。

## 玻璃内雕

同一视口显示玻璃材料体、SDK 点资产或已导入 mesh。材料默认 60×40×80 mm、底面中心原点；尺寸、余量、模型变换、保守体积诊断由领域状态驱动。GLB mesh 只显示 mesh，不能充当加工点。

预览必须来自 SDK 作者坐标模拟计划，锁定源 revision、资产 hash、材料/参数和 planHash；点阵、剖切和点序消费同一个计划。返回编辑显式失效，切换右侧 Tab 不解锁。软件产物固定 physicalMachine:false，物理协议/校准未验证不阻塞软件能力，也不开放真实设备执行。

## 跨仓缺口与实施顺序

SDK 已交付的领域接缝与桌面待办：

1. SDK 已提供单板桌参数→五件带榫槽的名义板件/mesh/2D轮廓、稳定对应 ID 与独立排版姿态；桌面需接参数编辑、部件视图与真实范例，应用不承担板件生成算法。
2. 单板排版边界/间距诊断与同源切割计划/预览；当前激光 2D CAM 不能宣称为 18 mm 板材铣削计划。
3. SDK 已提供 CSV 点资产 reader 与 `maker_project_start_engrave_points`，返回冻结 revision/planHash 的 world-mm CBOR Sequence 预览；桌面需接不可变点缓存、Filament 点拓扑、玻璃材料体/余量及点序播放。现有 mesh reader 不等于内雕计划，旧 `CAVOPTS` 范例需通过正式 SDK 格式更新。
4. 删除/替换三维节点/定义与导入撤销所需反向事务。当前节点变换/重挂可以先接，缺失删除不能用隐藏冒充。
5. SDK 已提供 `setSurfaceBinding` definition/instance scope 与反向删除；桌面需支持 space3d v2、表面二维编辑、SDK frame 映射和同源预览，不将它混为 18 mm 板材加工。

桌面基础快照/reader/GLB/事务历史已提交 `84949ac`，2D 原型纠偏已提交 `bb67d63`。继续在已有真实 mesh 接缝上完成场景产品路径，按 SDK 实际交付逐步接点集与板件，不等待全部领域能力齐备，也不把基础视口完成当作场景 2/3 完成。

当前验证严格禁止可见窗口、激活应用、抢焦点、原生输入、截图、录屏或浏览器证据；只用源码、构建、headless/offscreen 验证，不停止或重启用户应用。实际 GPU 产品检查保持未验证，只有人类明确授权后才能进行。离屏 SDK/UI 测试不能替代 GPU 渲染验收。只本地提交，保留既有 past/v1、layout 与 session 用户改动。
