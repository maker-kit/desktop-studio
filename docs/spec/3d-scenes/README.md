# 桌面三维场景实施规格

状态：开发中。视觉与交互基线为 `ba8caa9` 的原型和 `33e0460` 的实施分工；本文件只记录桌面接线、依赖与实际缺口，不复制 SDK 的领域规格。

目录入口（2026-11-23）：当前源码在仓根 `qt/`，新构建为 `qt/build/`；共享文档与范例留在根 `docs/`、`example/`，历史产物记录保持原路径。

## 当前体验确认（2026-11-15）

用户体验当前 macOS 版本后确认：“3d的流畅度好看很多”，要求提交固化。本轮实现已分别提交：`31064ca`（持续输入下的帧调度）、`d71212b`（相机与 Retina 点大小）、`361b645`（边缘视角拖动与原生目标抗锯齿）、`570193a`（原型材质与保留面色的选中反馈）。以上提交作为本次改善的实现基线。

本次确认针对三维交互流畅度与观感的改善，不代表四场景全部验收、与原型完全一致、实测屏幕帧率、Windows 支持或真机加工通过。下文较早阶段的“未视觉验收”记录保留其历史语境；后续继续完成规划场景并由总架构 review，发现的问题交对应 owner 修复。

## 范围与事实来源

先贯通单板榫卯桌的三维部件与二维排版，再用同一三维视口接入玻璃内雕。右侧沿用编辑/加工，AI 沿用左侧 mako-tools，手动和 AI 共享 SDK 事务、修订、失效与保存。不开通用 CAD、装配求解或家具平台，不使用 Qt Quick 3D，不把 HTML 演示算法复制进生产。

工程唯一事实是 maker-sdk 的 `.cavo v3/v4`，首次表面绑定升级到 v4，普通移除绑定不降级；显式撤销格式升级检查点可恢复升级前格式。三维采用 `space3d`：毫米、右手系、Z 向上，column-major 矩阵，`world = parentWorld * local`。二维仍为毫米、左上原点、Y 向下。两种视口保持各自相机/缩放；显示转换不修改工程。相机、拾取、高亮、操作柄、爆炸偏移、装配步骤属于桌面派生显示，不写回节点装配位置。拖动中暂态预览，释放提交一个带 expectedRevision 的 SDK 原子事务，取消/冲突恢复 SDK 快照。

范例集中于 `example/proj`，通用加载，不按范例 ID 在 QML 或控制器分支造几何。真实工程使用原尺寸；桌子范例已由真实 SDK 生成的五件全尺寸板件替换原有 1:10 二维示意。视口从工程 canvas 和实际内容计算适应范围，消除固定 400×280 限制。

## 现有 SDK 接线

基础接线原使用 SDK `8109ef1d2a4cc2435c996d217bb638cdb7e8c1ef`（GLB 保存哈希问题已修复），points 与绑定使用 `c6f1b2c3f4297ec77f3681325d5f7135148a0e0e`，typed 点集材料由 `67201b5` 引入。当前消费 SDK `fdbe293e4b5531bb802759915e604bac362441f4` / dylib SHA-256 `02b51c0ae85ef3555e1b663129a8805d8e804717478f929758350d5ca5631eee`，大小 3,570,928 字节，包含表面专用 CAM 和原生事务检查点。points task 已接异步生成/取消、原生点缓存和同源播放/剖切；`space3d v1/v2/v3` 可读取且绑定/材料历史已接，桌板表面编辑已复用既有二维工作区。构建 manifest 中的 source checkout revision 仅记录配置时源码状态，不能代替预构建动态库的交付版本。

| 能力 | 桌面消费方式 | 当前状态 |
| --- | --- | --- |
| 快照/定义/实例/层级 | `maker_project_scene` 的 space3d | 已接稳定 ID、父子层级、世界矩阵与镜像状态，右侧树选择与视口共享选中态 |
| 节点变换/重挂 | 现有 apply：set3dNodeTransform / reparent3dNode | 已接精确作者 double 矩阵、expectedRevision 与反向历史；右侧局部位置编辑不改线性变换 |
| GLB/受限 glTF | `maker_project_start_import_gltf` + task/reader 所有权 | 已接异步适配、导入入口与错误交互；导入通过 SDK 原生检查点支持撤销/重做，重复导入不增加历史 |
| 几何资产 | `maker_project_open_asset_reader`，按源 revision/hash 读取 | 已解码不可变 C++ MeshAsset，按 hash 共享 CPU/GPU 网格；大几何不进 QML |
| 保存重开 | 现有 save/HEAD/check/archive | GLB 真实 SDK 保存重开检查通过，共用工程格式 |

不得从资产文件旁路建立另一套工程模型；大几何不经 QML QVariant 数组传输，渲染缓存按资产 hash 复用，实例仅持矩阵和稳定 ID。

2026-11-12：表面绑定反向历史已接 `setSurfaceBinding`。binding-only 不重建二维对象；对象与绑定混合修改在同一个事务内先移除引用、恢复原 ID/叠放顺序、再恢复 definition/instance 绑定及顺序。历史比较只允许 SDK 规定的 v1→v2/v3、v2→v3 单向升级及空 typed 数组差异，不忽略其他场景变化。真实 SDK 检查覆盖首次绑定升级、跨升级的早期历史、绑定对象移动、混合移除/删除的 undo/redo、保存重开与 `.cavo v4`。点集材料持久化见玻璃内雕部分。

## 渲染集成与依赖审核

既定渲染器为 Filament，只属于桌面应用。总架构已批准固定 Filament 1.80.0，commit `c26a2a880bec5862522af18dcaead96910719fb0`，官方 macOS 包 SHA-256 `b514ec6dc8d6026e70f6e0dc9673b1c5748060a4be5137aea8502a46d740fb6b`。构建通过显式 `CAVO_FILAMENT_ROOT` 使用外部依赖，校验全部静态库、Engine 头文件及同版本 matc 的哈希；不自动下载或 vendor。未配置或环境不支持时明确显示渲染不可用。

依赖来源、哈希与最终链接闭包见 `qt/app/scene3d/filament-provenance.json`，完整 Filament/传递依赖及 compiler-rt 许可保存在同目录 `filament-notices.txt`，随配置后的分发安装。GLB 导入属于 SDK，不接 gltfio，不引入移动端打包。

正式生产接缝为 Filament 离屏原生 Metal 纹理经公开 `QSGMetalTexture` 合成到 Qt Quick。禁止 native 子窗口、Qt Quick 3D、自制软件渲染或 CPU 读回替代。两侧使用同一 Metal device、各自 command queue；三槽纹理分别跟踪 Filament 完成、Qt Scene Graph 持有和 Qt GPU 完成，在全部释放后才复用。工程 root/revision 与输入 generation 隔离旧帧。Objective-C++ 仅封装 Metal 接缝，不泄漏到工程领域。

2026-11-14 macOS 帧调度修正：输入只合并最新相机请求，不再重启活动的 16ms precise timer；空闲后的首次请求排队立即推进。输入序号与有效上下文边界分开，同一上下文选择最新已完成帧并单调发布，允许持续输入期间显示稍早完成的相机帧。session、工程 root/revision、逻辑尺寸或 DPR 改变使旧帧失效，实际物理目标尺寸在发布前再次核对；停止输入后提交并发布最终请求，GPU 完成且无新请求时停止 timer。未改 SDK、世界坐标、拖动事务或三槽所有权。

针对性证据：同一无窗口实际 viewport 定时探针，250ms 内 51 次输入，修正前 advance 为 0 次，修正后为 16 次。Apple M1 实际 Metal→Qt render-control 检查 13 项通过，650ms 内 125 次相机请求、37 次提交、35 次发布及 35 次 Qt GPU 合成完成；最终请求到达、发布单调、上下文失效、resize、DPR 通知、session 切换及空闲停止均通过，未创建平台窗口。测得 CPU 提交最大 0.20ms、提交至 viewport 发布最大 25.34ms、Qt CPU 合成最大 3.25ms，均是该次离屏探针阶段值。隐藏窗口的产品可见性门禁仍关闭，因此探针显式驱动 renderer 提交，采用实际 viewport timer/发布及 Scene Graph/Qt GPU 完成接缝；这些数值不是屏幕输入延迟或可见 FPS，也不代替用户对两个场景的最终跟手验收。没有新增依赖或分发方式，沿用既有 Qt/Filament 许可审核结论。

2026-11-14 原型相机与点尺寸对齐：共用相机改为正交投影，保留 SDK 右手世界坐标、毫米、作者矩阵与相机中心；fit 以实际世界 bounds 和视口长宽比适配，并恢复原型的默认观察角。玻璃采用 yaw 0.65 / pitch 0.32、桌子采用 0.64 / 0.46 的角度基线，转为宿主右手相机方位，不反射工程坐标；不复制原型按范例尺寸硬编码的投影公式。滚轮每整步放大 5%，触控板保留连续分数步，反向操作可恢复。斜视 XY 拖动反解同一投影以跟随指针，严格正视时 XY 面的竖向投影退化，仍保留原有水平面移动回退。已有 session 保存的相机方位、距离和中心继续恢复，显式 fit 才重置观察方向。拾取仍用完全相同的 view/projection。

点直径改为 2.1 个逻辑像素，经实际物理目标/逻辑视口比例写入材质；DPR 和 4096 目标上限后的缩放都只影响显示，不改变点集密度或毫米。两个孤立点的无窗口 Metal 数值读回在 DPR 1/2 下覆盖 8/32 个物理像素，逻辑覆盖面积一致。相机适配、斜视拖动、网格/点播放拾取与真实 SDK 单次拖动事务的 5 个针对性用例通过（含初始化清理共 7 passed）。玻璃和桌子的真实工程副本均通过相机/中心/拾取、session 视角恢复以及实际 Metal→Qt 合成；桌子整体/爆炸/装配均完成合成，200 次玻璃拖动预览没有新增 SDK revision，取消恢复。含 GPU adapter synchronize 调用的 CPU 场景同步最大值，玻璃 0.187ms、桌子 0.381ms；玻璃暂态预览最大 0.124ms，当前没有据此增加节点或纹理 wrapper 缓存。相机/点改动后连续发布探针仍为 13 项通过。本轮未改变抗锯齿、玻璃透明度、家具材质或选择样式，不能据此宣称与 HTML 像素一致；这些观感差异与真实屏幕跟手仍待后续对照和用户体验。

同日后续修正：严格正视时竖向指针移动没有可解的世界 XY 分量，不再映射成不可见的深度位移；接近退化时停用竖向分量，并在 `abs(sin(elevation))` 的 0.05 至 0.1 区间平滑恢复，避免旧阈值两侧约 20 倍到 1 倍的跳变，水平分量保持可用。增加 0°、正负临界角度及恢复边界检查，针对方法含初始化清理 3 passed。普通斜视仍严格反解同一投影，未改为 XYZ 拖动或增加新 UI。

抗锯齿使用既有 Filament RenderTarget 原生 4× MSAA，不开启后处理、色调映射或新效果。640×480 单斜边数值探针由背景/实体 2 色变为 5 色（新增三档覆盖过渡），背景值保持原值。实际 1554×1490 物理目标、DPR=2 下，玻璃及桌子整体/爆炸/装配均通过 Metal→Qt 合成且无平台窗口；探针观察的 Metal 分配最高 68.72MiB，属于该场景/阶段的 API 读数，不是全进程内存上限。Retina 连续请求探针 13 项通过，125 次输入、37 次提交、36 次发布及 Qt GPU 完成；CPU 提交最大 0.161ms、提交至 viewport 发布最大 25.25ms，仍不是屏幕 FPS/输入延迟。MSAA 后两个孤立点的加权覆盖为 8.98/34.01，换算逻辑面积相差约 5.4%（有限采样量化），不宣称像素一致。玻璃透明度、家具材质及选择样式仍保留明确的原型差异，待继续核对。

同日材质与选择反馈修正：玻璃只绘制朝向观察者的面，沿用原型顶面 12%、X 侧面 8%、Y 前面 5.5% 透明度和预乘 alpha，避免背面叠加；玻璃与边线、编辑点/预览点均消费壳的主题颜色。点编辑采用原型点不透明度序列的均值 52.5%，预览采用主题色 85%，以背景混色表达当前不透明点材质的视觉基线。木材主面/侧面分别使用原型浅色 `#DBBD93/#BC956B`、深色 `#BC9871/#997651`；主面方向从不可变 mesh 的面积分布派生并按实例法线矩阵变换，立式腿板也沿自身主面配色。选中保留木材填色，使用原生线几何标记边界/折边；点编辑选中沿真实局部 bounds 显示线框，预览不显示。派生轮廓先焊接 UV 分裂的同位置顶点、排除共面三角剖分的内部对角线，按当前资产复用，不修改 SDK 资产/节点/修订。边框和面色所需的派生几何统一放在现有三维领域内的 `scene_geometry`，没有新项目、库或依赖；不改变既有 Qt/Filament 许可结论。

针对性验证：轮廓焊接、排除内部对角线、板件 12 条折边、主面方向及轮廓不参与拾取通过；连同既有网格/点拾取，含初始化清理 5 passed。实际 Metal 像素数值检查 10 项通过，覆盖浅/深木材两种面色、选中保留填色且有可见轮廓、玻璃三种面透明度及深色主题。实际 Main 的 8 种浅/深及主题色组合均正确传给视口，新增绑定零 QML 警告。两个真实工程副本在 DPR=2 下再次完成 Metal→Qt 合成（桌子整体/爆炸/装配均覆盖）；选择不增 revision，刷新与玻璃 20 次暂态拖动复用相同派生轮廓，取消恢复。当前轮廓仍为原生细实线，点仍为原生点栅格，未实现 HTML 的虚线框、1.8 CSS px 选中描边、圆形点、木纹和地网/坐标轴；不宣称逐像素还原或完成用户可见屏幕的视觉/跟手验收。

三维视口共用相机、GPU 几何、稳定 ID 拾取、高亮和变换操作柄。三角网格和点集使用明确不同的渲染拓扑。空间/体积检查消费 SDK 世界 bounds/诊断；不得把屏幕投影当几何判断。

先前独立真实窗口探针已证实 WindowContainer 抢占原位置 QML 浮层输入，因此放弃该路径。此前原生纹理合成探针曾覆盖同 device、独立 queue、多帧复用与浮层点击，但这些结果不能代替产品集成 GPU 验证。当前产品源码已接中央 SceneViewport、网格/点缓存、拾取、高亮、相机、透明材料体、玻璃预览及桌子视图/参数/表面编辑 UI，并通过构建与离屏 Main/SDK 检查；实际 GPU 产品渲染仍未验证，gizmo 尚待完成。

2026-11-13 用户实图中的大矩形分区与玻璃发白已定位为两处材质契约错误。旧 points 顶点着色器没有 Metal `[[point_size]]` 输出；同一原始 420 点范例在 777×745 目标上错误覆盖 256,344 像素，远离点集的右下角也被点颜色覆盖。通过 Filament 正式材质 vertex 段明确写入 `gl_PointSize = 2.0` 后，生成的 Metal 着色器包含该输出，覆盖降为 1,513 像素，四角背景保持原值；两个孤立点覆盖 8 像素。当前点大小为渲染目标的 2 个物理像素，不随工程毫米缩放；目标尺寸沿用逻辑视口乘 effective DPR、最大 4096 的现有规则，因此 DPR=2 且未触发尺寸上限时约为 1 个逻辑像素。这是确定性显示基线，尚未验收不同屏幕的最终点密度观感。

同版本 Filament 的 transparent 材质要求预乘 RGB。glass 原先直接传入非预乘颜色，单面测试输出 255/255/255；修正后为 229/238/242，点集与 60×40×80 mm 玻璃体组合背景、透明区域均保持有效颜色与不透明输出 alpha。无窗口 Apple M1 GPU 检查消费产品 renderer 源码、构建生成的实际 filamat 和范例原始资产，覆盖空场、不透明几何、点集、玻璃、组合场景、640×480 / 777×745 / 1554×1490 / 1080×680 及连续旋转。Filament 原生输出与经产品 `wrapSceneFrame`、公开 `QSGMetalTexture`、Qt Metal render-control 的合成结果逐像素一致。读回只在临时隔离检查中使用，没有进入产品路径；没有添加私有 API、平台着色器补丁或依赖。上述检查证明这两处修复及共享纹理接缝，不代表完整可见产品交互、最终玻璃材质观感、FPS 或 Windows 互操作已验证。空闲轮询在请求和在飞帧结束后停止，相机拖动仅请求新帧，既有网格按 hash 缓存；尚未量化用户报告的交互延迟。

## 单板榫卯桌

2026-11-13 持久排版审计已消费 SDK `9c24d19`（包含 `84b580e`），本批 release dylib 3,816,384 字节，SHA-256 `e1b5c42d84c6d9a8f888450f522b7d531f06d08bf8f59d38f88258d8171c9707`。在原型既有“切割排版 → 加工”的检查位置读取最终 snapshot layer 顶层保留 key `cavoFurnitureLayout`，不从宿主坐标重算几何。只接受 schema 1、transform-aware / recomputedByApply capability；未知或缺失记录不显示成功。SDK error codes 映射为本地化的越界、板件重叠和间距不足，附最小板件间距与板边间距。普通 X/Y 或拖动后等最终 snapshot，撤销/重做及保存重开继续取同源记录，3D 装配不改。默认桌子范例已用公开 SDK 在临时副本中按原参数重新生成，只合入新增审计记录；结构比较确认所有其他 scene 字段和几何相同。旧用户工程不静默重生成。

本批新增针对性 session 检查覆盖旧记录缺失、完整 2D transform/contour hash、越界、重叠、undo/redo、save/reopen 与 3D 隔离，3 passed / 0 failed（含 init/cleanup）。实际 Main 离屏检查 13 项通过，原型既有位置显示真实诊断，默认范例立即可见，QML 零警告。状态图标补入同一固定 Lucide 1.70.0 提交的 check / info，资源和哈希沿用现有 manifest，不新增依赖。该批只接排版诊断，后续虚拟 router 接入见下段，物理加工仍未开放。

2026-11-13 整板虚拟 router 已由桌面 `2e3e17c` 消费同一 SDK `bc95bca` release（摘要与表面采样交付相同）。沿原型既有“切割排版 → 加工”，并排呈现铣刀直径 1–8 mm 和每层深度 1–5 mm，使用真实生成参数的板厚；stock allowance=0、dogbone、连接桥 width=8 mm / height=2 mm / outer count=4。参数属于当前工程的视图草稿，切换工程分别保留，不改源工程修订。公开 `maker_project_start_cam` 的互斥 `furnitureLayoutId` 分支冻结最终排版审计与五个完整 canonical 对象，接受 plan 时重新核对相同审计、路径、transform、sourceRevision、profile、参数、hash 和稳定 part/object 对应，不把原有激光 cut 当铣削。

桌面接受独立 `schemaVersion:3 / process:router2.5d` 计划及同源 CBOR sequence，逐批核对 operation、path、depth pass、tabs、限深与完整顺序。核对后的补偿路径复用 BatchCanvas，在原有预览位置提供软件顺序播放和拖动，标明当前深度与连接桥限深；不表示真实加工时间。生成中可取消，迟到取消仍拒绝接受计划；返回编辑或工程变化都会使旧计划失效，必须显式重生成。导出复用既有 JSON 保存入口与 root/revision/hash/激活代次冻结，QSaveFile 原子保存完整 SDK 计划，拒绝旧对话框。不读取 router job reader，不生成 G-code，固定 `physicalMachine:false / validation:virtual-geometry-only`，ProcessSession 没有 jobPath 且 canStart=false。

针对性实测：`routerPlanUsesFrozenAuditWithoutDeviceJob` 3 passed/0 failed（含初始化清理），覆盖默认真实排版、冻结身份、连接桥限深、无作业、规划不改工程、排版变化、取消与板厚冲突；相关既有 `surfaceCamFreezesBindingAndRejectsStale` 3 passed/0 failed。实际 Main 离屏 30 项通过、零 QML 警告，覆盖原型字段、真实生成、ready 锁定、播放和拖动、完整 JSON 导出、旧导出拒绝、越界禁用、撤销再生成与取消。产物为 `build/cavo-studio.app/Contents/MacOS/cavo-studio`，2026-11-13 16:00:48 构建，16,239,848 字节。检查未显示窗口、打开原生文件对话框、截图、重启服务或操作用户进程。没有新增依赖或工程格式，沿用既有 Qt/Filament 许可审核结论；完整视觉、性能及物理加工仍待各自验收。

真实整桌 1200×700×740 mm，一张 2440×1220×18 mm 板材提供桌板 1、侧腿板 2、横梁 2，顶部榫头、四个桌板榫眼、腿板榫眼及横梁端榫由领域数据提供，无外购连接件。定义/实例 ID 贯穿三维整体/爆炸/装配、部件树与二维排版。

整体尺寸与部件参数编辑通过 SDK 重新生成或编辑板件；二维排版是同一板件的派生布局，不把三维装配矩阵写成排版位置。边界/间距诊断及同源切割计划由 SDK 返回；未接入时禁用相应预览并显示真实原因。材厚实测、公差、刀具内角避让和承载未经验证，不输出可投产声明。

当前 `maker_project_generate_furniture` 在 SDK worker 内同步执行一次事务，保留 expectedRevision 与稳定 ID；右侧整体长度/深度/高度/板厚读取 definition 中的 generator params，成功刷新同一工程。重生成已接 SDK 原生事务检查点，支持撤销/重做并与普通编辑共享历史。SDK 返回的诊断原样显示；超出板材是可编辑草稿诊断，不能误报为硬失败或可加工。该诊断列表仅为本次生成结果，尚未持久化；重开不冒充重新诊断。爆炸按实际世界 bounds 派生偏移，三步装配按 SDK part role 展示；均不修改作者坐标。排版使用既有 BatchCanvas 与原尺寸 canvas，选中经对象 extensions.partId 对应同一个三维节点。范例真实保存为五个 definition、六个 node、五个 layout path，共享三份内容寻址 mesh。

2026-11-13 原型交互补齐：点击“切割排版”同步进入右侧“加工”，未选部件时按 SDK 元数据选择桌板；点击整体/爆炸/装配返回“编辑”。排版点选与位置修改保持加工 Tab，不再被通用二维选择逻辑强行切回编辑。加工面板的既有原型 X/Y 字段使用同一 BatchCanvas 解析的局部轮廓起点及完整二维作者矩阵计算毫米位置，不能把初始为零的 transform 平移分量误当板上位置；输入经现有 `moveSceneObject/translateObjects` 事务只修改二维排版位置，保留轮廓、稳定部件关系及三维装配。字段冻结工程 root、修订、部件 ID 与激活代次，并沿用 busy/ready 只读保护。边界/间距诊断与切割计划仍未接入，位置可编辑不等于可加工。实际 Main 离屏检查覆盖视图与 Tab 联动、默认选择、真实位置修改、保留三维与轮廓、选择变化拒绝旧输入、预置 ready 状态的只读保护；24 项检查通过、零 QML 警告。未重新生成或宣称验证整板 CAM。

选中 SDK 标记为 top 的网格部件后，可进入同工程的上表面编辑。复用 BatchCanvas、图案、文字轮廓、图片导入、对象编辑器和加工参数入口；画布采用 binding 的 surface-local bounds，隐藏板件切割排版对象。新对象与完整稳定 binding 在同一 SDK 事务中创建，删除同时移除引用，支持撤销/重做及保存重开。空表面进入不写工程；默认 frame 由真实定义 bounds 的上表面派生。已有 definition/instance scope 保持原值；新表面单实例使用 definition scope，共享定义默认仅当前 instance，界面明确显示作用范围。返回三维保留部件姿态、选中和爆炸/装配状态，不建立子工程。

二维原始内容共用 canonical path 解析与源图绘制函数生成透明纹理，由 Filament 原生 textured material 经 `part.world * planeToDefinition` 显示；纹理只来自二维源内容，不读回三维帧，不替换原生三维渲染。离屏实际 Main 检查覆盖入口、1250×700 mm 表面、图案拖动、真实 SDK 文字/图片、删除撤销、返回三维和保存重开，QML 无警告。unit、scene3d 与原型契约检查通过；实际 GPU 纹理方向、透明合成与产品视觉仍未验证。本次无新增第三方依赖，沿用既有 Qt/Filament 许可审核结论。

表面专用 CAM 复用现有 `maker_project_start_cam`，仅传 `surfaceBindingId`，adapter 从精确 revision 的 SDK 快照冻结完整 binding。必须存在 capability `surfacePlan`（schema2 / surface-local / physicalMachine:false）才开放入口，旧 SDK 保持禁用。计划与 poll 校验 revision、binding ID/完整内容、profile、hash 和虚拟身份；CBOR 头的 revision/hash/bounds/unit、批次及对象序号必须对应同一计划。过期、取消或失败不发布路径或 JobArtifact；不本地筛选全工程计划、不临时改 output、不建子工程。

既有加工面板和 BatchCanvas 显示同一表面计划的文字/图案路径与图片 raster；上表面“走轮廓”使用 engraveLine，不把它转为 cut。ready 期间锁定编辑，返回参数编辑或三维时失效并清除计划、预览及临时作业文件。表面预览只限软件模拟，设备加工入口仍禁用；整桌切割也不经旧全工程 CAM 绕过。SDK 的虚拟运行段数上限原样生效，超过限制如实失败，不能放宽为加工许可；18 mm 板材加工仍未接入。

实际 Main 离屏检查覆盖三类表面内容同源预览、2048 段上限拒绝及缩小图片后的恢复、ready 编辑锁、描线参数修改、计划重新生成、返回三维清理和保存重开，QML 无警告。真实 SDK adapter 回归覆盖错误 binding、旧 revision、禁止宿主范围字段、cut 拒绝、任务进行中修改后的 stale，以及 SDK 已完成但宿主尚未接收产物时取消；后两者均不得发布临时作业。实际 GPU 显示仍未验证。

跨场景离屏 Main 检查覆盖表面未保存时取消切换、保存后转玻璃/二维、两份同部件 ID 的桌子互换、材料/留距与二维对象保存重开。新工程不继承旧绑定、选择、点预览、播放或剖切。平铺范例没有 HEAD，SDK 首次打开即标为待保存；进入空表面不改变该状态或修订。模型和图片文件选择器都锁定打开时的工程 root 与表面目标，延迟返回不得写入已切换的工程；模型导入检查同时覆盖旧工程返回被拒绝、当前工程正常导入和混合场景保存重开。

## 玻璃内雕

同一视口显示玻璃材料体、SDK 点资产或已导入 mesh。材料默认 60×40×80 mm、底面中心原点；尺寸、余量、模型变换、保守体积诊断由领域状态驱动。GLB mesh 只显示 mesh，不能充当加工点。

预览必须来自 SDK 作者坐标模拟计划，锁定源 revision、资产 hash、材料/参数和 planHash；点阵、剖切和点序消费同一个计划。返回编辑显式失效，切换右侧 Tab 不解锁。软件产物固定 physicalMachine:false，物理协议/校准未验证不阻塞软件能力，也不开放真实设备执行。

当前桌面已消费真实 `maker_project_start_engrave_points`，取消经 worker 定时轮询与 queued slot 处理。结果校验 root/revision/node/asset/material/留距以及 poll、plan、CBOR header 的 planHash/sourceRevision/count，拒绝 stale、缺批、错序和错误边界。每批最多 2048 点，原生不可变 C++ 缓存保留源序，大点数组不进 QML。Filament 使用 POINTS，播放只改变同一计划的索引范围，剖切使用同一 world-mm 点流。实际 GPU 点大小、透明合成和产品视觉仍未验证。

`example/proj/glass-engraving` 保留原有 420 点坐标及顺序，使用 `x_mm,y_mm,z_mm` CSV 和精确 double bounds/资产 hash；通用 editable 范例入口打开独立工程。桌面已消费 SDK `67201b5` / dylib SHA-256 `e7b9cd46c2aec507183f13878801a09bbb020b0b62180b309e64b0dbeb8f504c` 的 `pointEngravingSetups`。尺寸与留距通过 `setPointEngravingSetup` 修改同一工程，保留稳定 setup ID，支持撤销/重做和保存重开；首次写入升级到 space3d schema3 / `.cavo v4`，普通删除不降级；显式撤销升级检查点可恢复升级前格式。范例经真实 SDK apply/save/reopen 迁移，未改变节点、定义或点资产。旧 SDK 不支持持久材料设置时禁用参数修改并说明原因；旧 inline 计划兼容分支保留。

正式点预览仅提交 `{schemaVersion:1,sourceRevision,setupId}`，adapter 同步从该 revision 的 SDK snapshot 冻结 node/asset/material/留距，并拒绝过期界面上下文。schema2 plan 必须与冻结的 setupId/marginMm 一致，poll 与 plan 同时校验 setupId；CBOR header 仍为 schema1。材料体渲染和剖切范围直接使用实际 world AABB，尺寸编辑保留原 XY 中心与底面 Z，不把平移后的材料重置到原点。真实 SDK 回归覆盖 v1/v2→v3、跨升级历史、材料与节点混合事务、保存重开和过期请求；实际 Main 离屏检查覆盖尺寸/留距输入、撤销/重做、保存重开与 schema2 计划，QML 无警告。实际 GPU 材料显示仍未验证。

原型既有的“旋转视角 / 移动模型”工具已接同一视口，采用同版本官方 Lucide 图标。模型拖动按相机朝向与缩放换算世界 XY 位移，世界 Z 高度保持不变；右侧数值位置用于精确编辑。拖动只改变派生渲染矩阵，松开通过既有 set3dNodeTransform 提交一次 SDK 事务；父级旋转、缩放、镜像的逆换算使用作者 double 矩阵，不回写渲染 float 矩阵。Escape、输入取消、失焦、隐藏、切换工具/工程、工程修订变化或进入只读状态均清除暂态。一次撤销/重做覆盖整次移动，成功提交后保留移动工具。网格与点集复用同一路径，桌子部件不开放此自由移动工具；三轴 gizmo 仍待完成。真实 SDK 与实际 Main 离屏检查覆盖层级位移、取消、跨工程同 ID 拒绝、保存重开和点预览只读边界；实际 GPU 显示仍未验证。

玻璃原型的“放到玻璃中心”已接右侧编辑面板，当前针对选中点集使用其真实材料设置。按 SDK 定义 bounds 与全部父级作者 double 矩阵计算世界 AABB 中心，再换算为局部平移；不把模型原点直接移到零点，不改变线性矩阵、资产或材料。居中提交一次可撤销事务，已经居中时不增加修订；忙碌、旧 revision 和点预览只读状态拒绝修改。真实 SDK 检查覆盖平移材料、嵌套镜像/旋转、重复点击、撤销重做与保存重开；实际 Main 离屏检查覆盖按钮、实际边界居中及居中后的同源点预览，无 QML 警告。GLB 网格尚无点集加工设置，不为它伪造可加工材料。

原型“宽 X 按比例缩放”已接同一编辑面板：尺寸从 SDK 定义的局部边界与完整作者层级的轴向实际长度计算，深 Y/高 Z 只读随动，不把旋转后的世界 AABB 当作模型固有尺寸。围绕几何中心等比缩放，保留世界中心、朝向、镜像与既有剪切关系；仅通过 set3dNodeTransform 修改实例，不重建点/mesh 资产，不改定义或材料。点集和 GLB 网格共用入口，家具生成器部件不开放自由尺寸编辑。沿既有 expectedRevision/工程 root/选择与预览只读保护，支持一次撤销重做和保存重开；当前 SDK 的材料范围与虚拟运行限制继续生效，缩放本身不是加工许可。

尺寸输入的实际 Main 离屏检查同时复现并修正了工程切换时序：输入框失焦可能先提交当前修改，保存/放弃确认按钮须等待现有工程操作完成才可点，否则确认框会关闭而切换被 busy 拒绝。该保护复用现有确认框，没有新增交互。尺寸三轴随动、旧 revision/旧工程输入拒绝及 ready 禁用通过；真实 SDK 检查覆盖点集/GLB、嵌套变换、中心保持、资产不变、撤销重做和保存重开。

原型 X/Y/Z 旋转数值已接同一编辑面板，明确采用相对父级的 `Rz * Ry * Rx`，旋转部分取确定的右手正交基，剩余缩放/剪切/镜像保留在原仿射矩阵中。几何中心保持，底层仍只有作者矩阵，不另存第二份姿态事实；显示角度为该矩阵的确定 Euler 表达，±90° 时采用 Z=0 的等价表达。输入范围沿原型 ±180°，不引入三轴 gizmo。真实 SDK 检查覆盖镜像与剪切的内积不变、父级变换、奇异角度、空修改、旧 revision、撤销重做、点集/GLB 与保存重开；实际 Main 离屏检查覆盖三个字段、源姿态回显、同源点预览与 ready 只读，无 QML 警告。

模型 X/Y/Z 位置字段现与原型“中心位置”一致：玻璃点集以实际材料底面中心为显示原点，GLB mesh 以工程世界原点为参考，使用真实几何中心而非导入节点原点；数值编辑仍逆算完整父级矩阵后提交作者局部平移，不修改定义。居中按钮与字段共用这一路径，默认 80 mm 高玻璃居中后回显 `0,0,40`，支持平移材料和非零几何原点。家具部件与无几何的装配节点保留已有局部位置字段，不把装配位置误改成材料坐标。

原型“导出预览计划”已接系统保存入口，原样序列化当前 SDK 计划 JSON，不另造格式或从渲染 float 点缓存反推坐标。保留 schema、sourceRevision、planHash、材料、作者矩阵、pointStream 资产引用及 `physicalMachine:false / virtual-runtime-only`；文件依赖源工程点资产，不是自包含点流或设备作业。对话框冻结 root/revision/planHash，接受时再次核对当前 ready 计划；取消、返回编辑、重生成或换工程后的旧返回不得写文件。QSaveFile 原子写入，失败保留目标文件；导出不改工程或解锁编辑。真实 SDK 和实际 Main 离屏检查覆盖 JSON 与 SDK 计划一致、源身份、旧对话框拒绝及已有文件不被截断，未打开原生文件对话框。

2026-11-13 模型表面采样已接公开可选 symbol `maker_project_start_sample_mesh_points`，当前实测动态库 SHA-256 `ea89d2f108e5e7786feb4e5ebc548140f90801981b013c26c53311225d11419d`，对应 SDK `bc95bca` 交付。只消费 `cavo-mesh-surface-lattice-v1` 的 checkpointed mutation task，不在宿主生成点或几何哈希。必须明确选中单个 mesh；父级装配不隐式取第一个子网格。沿原型已有玻璃尺寸、留距、点间距示意和加工预览入口：原始 GLB 的材料为每源节点的内存草稿，修改不增加修订或伪造 setup；成功事务产生稳定派生点 definition/node/setup 和 provenance，随后等待同一 root/revision 的最终快照，选择派生点并启动既有 point plan。点间距表示表面候选密度，不是内部填充或物理 pitch。SDK 原子检查所有候选与材料留距，失败不裁剪。

采样由 worker timer 异步轮询，可取消。取消只终止预览续接；若 SDK 已提交，仍接受其修订与原生 checkpoint，不因迟到取消丢历史。同一来源重跑稳定派生 ID，替换旧结果。真实 SDK 集成检查 `meshSamplingDraftPreviewHistoryAndReopen` 覆盖草稿无修订、选择切换、最终同源 point plan、撤销/重做、保存重开、稳定替换、边界失败与取消（3 passed/0 failed，含初始化及清理）。实际 Main 离屏检查 12 项通过，零 QML 警告，覆盖原型材料/间距字段、GLB 真导入、surface-only 文案、生成续接与返回编辑。没有可见窗口、截图、原生对话框或用户进程操作；不据此宣布最终视觉验收。

## 当前手动体验路径

从首页“社区灵感 / 本地范例”卡片，或左侧“社区”中的“本地范例”，直接点击范例。应用复制为独立本地工程；保存、撤销/重做和多工程 Tab 沿用既有入口。

2026-11-13 入口纠偏：默认配置能读取四个本地范例，实际难发现的原因是旧首页在 1080×680 下强制两列，第三、四张桌子/玻璃卡片落在约 y=899；174 px 高的首页最近工程卡还会继续挤占场景入口。现按原型 185/170 px 卡片最小宽度自适应排布，首页最近工程采用 80 px 横卡，无记录时不占整段首页；最近工程独立页面保留完整卡片。实际 Main 离屏检查未覆盖模型或设置范例路径环境变量，验证 1440×900 和 1080×680 的默认卡片及标题可见，并用真实 Qt 鼠标事件连续打开玻璃和桌子为独立 SDK 工程，保留源范例，零 QML 警告。测试写入 Qt 专用测试目录，不操作用户应用。

- 场景 2：点击“玻璃内雕” → 右侧“编辑”选择点模型，调整中心位置、宽 X 等比尺寸、XYZ 旋转或“放到玻璃中心”，修改玻璃尺寸 → 右侧“加工”调整留距并点击“生成内雕预览” → 中央播放/进度/剖切 → “导出预览计划”或“返回编辑”。默认范例使用原有 420 点；导入 GLB 后明确选中 mesh，可用相同材料与加工入口生成表面候选点并预览。导出的 SDK JSON 引用源工程点资产，`physicalMachine:false`，不是自包含点流或设备作业。
- 场景 3：点击“单板榫卯桌” → “切割排版”同步进入“加工”，点选板件并拖动或用 X/Y 精调位置 → 排版检查通过后设置铣刀直径与每层深度 → 生成切割预览，可播放、拖动、导出完整 SDK 几何计划或返回编辑。顶部整体、爆炸、装配仍只改显示，右侧整桌参数重生成可撤销。切回整体选择桌板，可进入“编辑上表面”添加文字、图案、图片并生成独立表面软件预览。两种计划均不代表物理加工已验证，整板 router 没有设备作业。

## 跨仓缺口与实施顺序

2026-11-13：SDK `fdbe293` 已由桌面 `f8f6a4a` 消费。GLB 导入、确认后的模型子树删除、家具重生成，以及资产导入/首次格式升级与普通编辑混合撤销均已接通；本批结果和边界统一见 [Qt MVP 规格 4.4](../qt-nameplate-mvp/README.md#44-多工程-tab-保留上下文)，不重复历史验收。

1. 玻璃内雕已接公开 SDK mesh→表面候选点→既有 point plan；内部体积填充、实体性判断、点序优化与物理内雕均未开放。
2. 单板榫卯桌已接 SDK 持久排版诊断、独立虚拟 router task/plan 与同源预览及导出。原有激光 2D CAM 和桌板表面 CAM 不能作为 18 mm 板材铣削计划，router 没有 job reader 或设备下发。
3. 玻璃编辑区已按原型在原位置增加“玻璃体 / 模型”目标切换：参考体使用 box，点模型使用同一固定 Lucide 版本的 trees 图标；仅显示相应材料尺寸或模型字段。切换不修改 SDK 修订，保留实际节点选择及各目标滚动位置，并随现有工程 Tab 上下文恢复；加工 Tab 与预览只读规则保持生效。选中没有点集材料的 GLB 时先显示材料草稿，采样提交之前不创建虚假 setup。实际 Main 离屏检查覆盖目标互斥、真实材料修改、busy/ready、GLB 拒绝与跨工程恢复，零 QML 警告；没有新增导航或 gizmo。桌子按钮文案已对齐原型“切割排版”，并修正重生成会清空历史的旧提示。三轴 gizmo 未完成，按总架构要求暂不独立扩展。
4. 点大小和透明玻璃已授权的无窗口 GPU 定位与修复结果见渲染章节；完整可见产品、表面纹理方向、最终观感和性能仍未验收，离屏检查不能代替。物理内雕、整板工艺及设备执行均未开放。

桌面基础快照/reader/GLB/事务历史已提交 `84949ac`，2D 原型纠偏已提交 `bb67d63`。继续在已有真实 mesh 接缝上完成场景产品路径，按 SDK 实际交付逐步接点集与板件，不等待全部领域能力齐备，也不把基础视口完成当作场景 2/3 完成。

当前验证严格禁止可见窗口、激活应用、抢焦点、原生输入、截图、录屏或浏览器证据；只用源码、构建、headless/offscreen 验证，不停止或重启用户应用。两处材质修复已按人类授权完成无窗口 GPU 检查，不重复已通过的矩阵。完整可见产品、最终视觉和性能仍未验收。只本地提交，保留既有 past/v1、layout 与 session 用户改动。

### 社区模型消费与桌子工程包（2026-11-15）

社区详情沿用既有卡片、封面和操作按钮。`support=asset` 的 `model+thumbnail` 可提供“导入为本地工程”，模型只接受受信对象引用、有效 SHA-256、正整数大小且不超过 256 MiB 的 GLB 或受限 glTF 描述，不将素材视为原生工程 ZIP。发起操作时冻结产物描述，复用 AssetService 的对象票据与下载后大小/摘要检查；在独立候选上下文创建工程并调用既有 `ProjectSession::importGltf`。待最终快照与保存完成后才加入 Tab/最近工程；失败显示 SDK 原始错误，释放候选并清理仅本次创建的未发布目录，原工程和未保存历史保留。模型兼容性完全由 SDK 判定，Desktop 不解析、去材质、转换或重写 GLB。原有 `project/application/zip` 路径保留。

离屏 HTTP 夹具与当前真实 SDK 检查覆盖受限 GLB 下载、导入、保存重开、撤销重做、迟到详情不换源、忙碌保护、大小/摘要不符、无效票据、SDK 拒绝和旧 ZIP 回归；社区服务描述/封面检查 14 项通过，导入检查 8 项通过。本次消费的 release SHA-256 仍为 `453dc87dc8130d1d9d25576fb33a751ffcf9d54c1c1b56dafbdb41c54dcaf0eb`，没有依赖或分发变化，沿用既有 Qt/Filament 许可结论。

当前 Cloud `curated-3d-v1` 的 12 个原始 GLB 均按清单核对实际字节后，经同一 release 公开导入入口检查，**12 个均被 SDK 拒绝**：Fox、RiggedFigure、RiggedSimple、RecursiveSkeletons 涉及不支持的 animations/skins/cameras/lights；IridescenceSuzanne、TrafficCone、ChairDamaskPurplegold、GlassBrokenWindow、GlassVaseFlowers、CarbonFibre、ClearCoatCarPaint 涉及不支持的 glTF extensions；MetalRoughSpheresNoTextures 涉及不支持的 materials/textures/images。尤其两个候选 ChairDamaskPurplegold 与 GlassBrokenWindow 目前也不能导入；应用接线通过不代表社区这些素材已可用。SDK 子集扩展或 Cloud 更换兼容素材仍由对应 owner 收口。

单板榫卯桌只从 `example/proj/desk-chair` 复制到隔离目录，经公开 SDK 保存、`setCover`、`exportArchive` 生成完整可编辑 ZIP；三维封面由现有 Metal/Filament 生产渲染器无窗口离屏生成，并作为 current canonical cover 随 ZIP 导出。交接目录 `/private/tmp/cavo-community-desk-chair-20261115/` 的 `handoff.json` 包含产物摘要、大小、格式版本与观察方向：`project.zip` 为 format 4、12,970 bytes、SHA-256 `c115ce6976cfb56e6fdf9d1ea19d44e8f71363c20c90a05db84901b297efd619`；`thumbnail.png` 为 960×720、9,730 bytes、SHA-256 `f3457ecdeffe316d051394bea053354c1cdca4d085a100790442c4dbb97c605c`。SDK 导出无 warnings，另一个新 root 导入后作者场景一致、封面 current，家具参数重生成与撤销恢复通过。由 Cloud owner 负责按现有 editable/project+thumbnail 契约发布，Desktop 不写社区生产数据。原范例和用户文件未改动；现有桌子爆炸/三步装配仍只是该家具的显示模式，不扩展为通用爆炸或装配求解。
