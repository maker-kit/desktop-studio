# 桌面三维场景实施规格

状态：开发中。视觉与交互基线为 `ba8caa9` 的原型和 `33e0460` 的实施分工；本文件只记录桌面接线、依赖与实际缺口，不复制 SDK 的领域规格。

## 范围与事实来源

先贯通单板榫卯桌的三维部件与二维排版，再用同一三维视口接入玻璃内雕。右侧沿用编辑/加工，AI 沿用左侧 mako-tools，手动和 AI 共享 SDK 事务、修订、失效与保存。不开通用 CAD、装配求解或家具平台，不使用 Qt Quick 3D，不把 HTML 演示算法复制进生产。

工程唯一事实是 maker-sdk 的 `.cavo v3/v4`，首次表面绑定升级到 v4，移除后不降级。三维采用 `space3d`：毫米、右手系、Z 向上，column-major 矩阵，`world = parentWorld * local`。二维仍为毫米、左上原点、Y 向下。两种视口保持各自相机/缩放；显示转换不修改工程。相机、拾取、高亮、操作柄、爆炸偏移、装配步骤属于桌面派生显示，不写回节点装配位置。拖动中暂态预览，释放提交一个带 expectedRevision 的 SDK 原子事务，取消/冲突恢复 SDK 快照。

范例集中于 `example/proj`，通用加载，不按范例 ID 在 QML 或控制器分支造几何。真实工程使用原尺寸；桌子范例已由真实 SDK 生成的五件全尺寸板件替换原有 1:10 二维示意。视口从工程 canvas 和实际内容计算适应范围，消除固定 400×280 限制。

## 现有 SDK 接线

基础接线原使用 SDK `8109ef1d2a4cc2435c996d217bb638cdb7e8c1ef`（GLB 保存哈希问题已修复），points 与绑定使用 `c6f1b2c3f4297ec77f3681325d5f7135148a0e0e`，typed 点集材料由 `67201b5` 引入。当前消费包含表面专用 CAM 的 SDK `c3caf35` / dylib SHA-256 `afb8390232efbdc9a8cf6583be6114cd19771a95e59bdd66f638ed40ae121767`，大小 3,512,080 字节。points task 已接异步生成/取消、原生点缓存和同源播放/剖切；`space3d v1/v2/v3` 可读取且绑定/材料历史已接，桌板表面编辑已复用既有二维工作区。构建 manifest 中的 source checkout revision 仅记录配置时源码状态，不能代替预构建动态库的交付版本。

| 能力 | 桌面消费方式 | 当前状态 |
| --- | --- | --- |
| 快照/定义/实例/层级 | `maker_project_scene` 的 space3d | 已接稳定 ID、父子层级、世界矩阵与镜像状态，右侧树选择与视口共享选中态 |
| 节点变换/重挂 | 现有 apply：set3dNodeTransform / reparent3dNode | 已接精确作者 double 矩阵、expectedRevision 与反向历史；右侧局部位置编辑不改线性变换 |
| GLB/受限 glTF | `maker_project_start_import_gltf` + task/reader 所有权 | 已接异步适配、导入入口与错误交互；导入无删除逆操作，成功后重置历史 |
| 几何资产 | `maker_project_open_asset_reader`，按源 revision/hash 读取 | 已解码不可变 C++ MeshAsset，按 hash 共享 CPU/GPU 网格；大几何不进 QML |
| 保存重开 | 现有 save/HEAD/check/archive | GLB 真实 SDK 保存重开检查通过，共用工程格式 |

不得从资产文件旁路建立另一套工程模型；大几何不经 QML QVariant 数组传输，渲染缓存按资产 hash 复用，实例仅持矩阵和稳定 ID。

2026-11-12：表面绑定反向历史已接 `setSurfaceBinding`。binding-only 不重建二维对象；对象与绑定混合修改在同一个事务内先移除引用、恢复原 ID/叠放顺序、再恢复 definition/instance 绑定及顺序。历史比较只允许 SDK 规定的 v1→v2/v3、v2→v3 单向升级及空 typed 数组差异，不忽略其他场景变化。真实 SDK 检查覆盖首次绑定升级、跨升级的早期历史、绑定对象移动、混合移除/删除的 undo/redo、保存重开与 `.cavo v4`。点集材料持久化见玻璃内雕部分。

## 渲染集成与依赖审核

既定渲染器为 Filament，只属于桌面应用。总架构已批准固定 Filament 1.80.0，commit `c26a2a880bec5862522af18dcaead96910719fb0`，官方 macOS 包 SHA-256 `b514ec6dc8d6026e70f6e0dc9673b1c5748060a4be5137aea8502a46d740fb6b`。构建通过显式 `CAVO_FILAMENT_ROOT` 使用外部依赖，校验全部静态库、Engine 头文件及同版本 matc 的哈希；不自动下载或 vendor。未配置或环境不支持时明确显示渲染不可用。

依赖来源、哈希与最终链接闭包见 `app/scene3d/filament-provenance.json`，完整 Filament/传递依赖及 compiler-rt 许可保存在 `filament-notices.txt`，随配置后的分发安装。GLB 导入属于 SDK，不接 gltfio，不引入移动端打包。

正式生产接缝为 Filament 离屏原生 Metal 纹理经公开 `QSGMetalTexture` 合成到 Qt Quick。禁止 native 子窗口、Qt Quick 3D、自制软件渲染或 CPU 读回替代。两侧使用同一 Metal device、各自 command queue；三槽纹理分别跟踪 Filament 完成、Qt Scene Graph 持有和 Qt GPU 完成，在全部释放后才复用。工程 root/revision 与输入 generation 隔离旧帧。Objective-C++ 仅封装 Metal 接缝，不泄漏到工程领域。

三维视口共用相机、GPU 几何、稳定 ID 拾取、高亮和变换操作柄。三角网格和点集使用明确不同的渲染拓扑。空间/体积检查消费 SDK 世界 bounds/诊断；不得把屏幕投影当几何判断。

先前独立真实窗口探针已证实 WindowContainer 抢占原位置 QML 浮层输入，因此放弃该路径。此前原生纹理合成探针曾覆盖同 device、独立 queue、多帧复用与浮层点击，但这些结果不能代替产品集成 GPU 验证。当前产品源码已接中央 SceneViewport、网格/点缓存、拾取、高亮、相机、透明材料体、玻璃预览及桌子视图/参数/表面编辑 UI，并通过构建与离屏 Main/SDK 检查；实际 GPU 产品渲染仍未验证，gizmo 尚待完成。

## 单板榫卯桌

真实整桌 1200×700×740 mm，一张 2440×1220×18 mm 板材提供桌板 1、侧腿板 2、横梁 2，顶部榫头、四个桌板榫眼、腿板榫眼及横梁端榫由领域数据提供，无外购连接件。定义/实例 ID 贯穿三维整体/爆炸/装配、部件树与二维排版。

整体尺寸与部件参数编辑通过 SDK 重新生成或编辑板件；二维排版是同一板件的派生布局，不把三维装配矩阵写成排版位置。边界/间距诊断及同源切割计划由 SDK 返回；未接入时禁用相应预览并显示真实原因。材厚实测、公差、刀具内角避让和承载未经验证，不输出可投产声明。

当前 `maker_project_generate_furniture` 在 SDK worker 内同步执行一次事务，保留 expectedRevision 与稳定 ID；右侧整体长度/深度/高度/板厚读取 definition 中的 generator params，成功刷新同一工程。SDK 尚无完整几何逆操作，重生成会清空历史，界面明确提示。SDK 返回的诊断原样显示；超出板材是可编辑草稿诊断，不能误报为硬失败或可加工。该诊断列表仅为本次生成结果，尚未持久化；重开不冒充重新诊断。爆炸按实际世界 bounds 派生偏移，三步装配按 SDK part role 展示；均不修改作者坐标。排版使用既有 BatchCanvas 与原尺寸 canvas，选中经对象 extensions.partId 对应同一个三维节点。范例真实保存为五个 definition、六个 node、五个 layout path，共享三份内容寻址 mesh。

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

`example/proj/glass-engraving` 保留原有 420 点坐标及顺序，使用 `x_mm,y_mm,z_mm` CSV 和精确 double bounds/资产 hash；通用 editable 范例入口打开独立工程。桌面已消费 SDK `67201b5` / dylib SHA-256 `e7b9cd46c2aec507183f13878801a09bbb020b0b62180b309e64b0dbeb8f504c` 的 `pointEngravingSetups`。尺寸与留距通过 `setPointEngravingSetup` 修改同一工程，保留稳定 setup ID，支持撤销/重做和保存重开；首次写入升级到 space3d schema3 / `.cavo v4`，删除后不降级。范例经真实 SDK apply/save/reopen 迁移，未改变节点、定义或点资产。旧 SDK 不支持持久材料设置时禁用参数修改并说明原因；旧 inline 计划兼容分支保留。

正式点预览仅提交 `{schemaVersion:1,sourceRevision,setupId}`，adapter 同步从该 revision 的 SDK snapshot 冻结 node/asset/material/留距，并拒绝过期界面上下文。schema2 plan 必须与冻结的 setupId/marginMm 一致，poll 与 plan 同时校验 setupId；CBOR header 仍为 schema1。材料体渲染和剖切范围直接使用实际 world AABB，尺寸编辑保留原 XY 中心与底面 Z，不把平移后的材料重置到原点。真实 SDK 回归覆盖 v1/v2→v3、跨升级历史、材料与节点混合事务、保存重开和过期请求；实际 Main 离屏检查覆盖尺寸/留距输入、撤销/重做、保存重开与 schema2 计划，QML 无警告。实际 GPU 材料显示仍未验证。

原型既有的“旋转视角 / 移动模型”工具已接同一视口，采用同版本官方 Lucide 图标。模型拖动按相机朝向与缩放换算世界 XY 位移，世界 Z 高度保持不变；右侧数值位置用于精确编辑。拖动只改变派生渲染矩阵，松开通过既有 set3dNodeTransform 提交一次 SDK 事务；父级旋转、缩放、镜像的逆换算使用作者 double 矩阵，不回写渲染 float 矩阵。Escape、输入取消、失焦、隐藏、切换工具/工程、工程修订变化或进入只读状态均清除暂态。一次撤销/重做覆盖整次移动，成功提交后保留移动工具。网格与点集复用同一路径，桌子部件不开放此自由移动工具；三轴 gizmo 仍待完成。真实 SDK 与实际 Main 离屏检查覆盖层级位移、取消、跨工程同 ID 拒绝、保存重开和点预览只读边界；实际 GPU 显示仍未验证。

玻璃原型的“放到玻璃中心”已接右侧编辑面板，当前针对选中点集使用其真实材料设置。按 SDK 定义 bounds 与全部父级作者 double 矩阵计算世界 AABB 中心，再换算为局部平移；不把模型原点直接移到零点，不改变线性矩阵、资产或材料。居中提交一次可撤销事务，已经居中时不增加修订；忙碌、旧 revision 和点预览只读状态拒绝修改。真实 SDK 检查覆盖平移材料、嵌套镜像/旋转、重复点击、撤销重做与保存重开；实际 Main 离屏检查覆盖按钮、实际边界居中及居中后的同源点预览，无 QML 警告。GLB 网格尚无点集加工设置，不为它伪造可加工材料。

原型“宽 X 按比例缩放”已接同一编辑面板：尺寸从 SDK 定义的局部边界与完整作者层级的轴向实际长度计算，深 Y/高 Z 只读随动，不把旋转后的世界 AABB 当作模型固有尺寸。围绕几何中心等比缩放，保留世界中心、朝向、镜像与既有剪切关系；仅通过 set3dNodeTransform 修改实例，不重建点/mesh 资产，不改定义或材料。点集和 GLB 网格共用入口，家具生成器部件不开放自由尺寸编辑。沿既有 expectedRevision/工程 root/选择与预览只读保护，支持一次撤销重做和保存重开；当前 SDK 的材料范围与虚拟运行限制继续生效，缩放本身不是加工许可。

尺寸输入的实际 Main 离屏检查同时复现并修正了工程切换时序：输入框失焦可能先提交当前修改，保存/放弃确认按钮须等待现有工程操作完成才可点，否则确认框会关闭而切换被 busy 拒绝。该保护复用现有确认框，没有新增交互。尺寸三轴随动、旧 revision/旧工程输入拒绝及 ready 禁用通过；真实 SDK 检查覆盖点集/GLB、嵌套变换、中心保持、资产不变、撤销重做和保存重开。

原型 X/Y/Z 旋转数值已接同一编辑面板，明确采用相对父级的 `Rz * Ry * Rx`，旋转部分取确定的右手正交基，剩余缩放/剪切/镜像保留在原仿射矩阵中。几何中心保持，底层仍只有作者矩阵，不另存第二份姿态事实；显示角度为该矩阵的确定 Euler 表达，±90° 时采用 Z=0 的等价表达。输入范围沿原型 ±180°，不引入三轴 gizmo。真实 SDK 检查覆盖镜像与剪切的内积不变、父级变换、奇异角度、空修改、旧 revision、撤销重做、点集/GLB 与保存重开；实际 Main 离屏检查覆盖三个字段、源姿态回显、同源点预览与 ready 只读，无 QML 警告。

模型 X/Y/Z 位置字段现与原型“中心位置”一致：玻璃点集以实际材料底面中心为显示原点，GLB mesh 以工程世界原点为参考，使用真实几何中心而非导入节点原点；数值编辑仍逆算完整父级矩阵后提交作者局部平移，不修改定义。居中按钮与字段共用这一路径，默认 80 mm 高玻璃居中后回显 `0,0,40`，支持平移材料和非零几何原点。家具部件与无几何的装配节点保留已有局部位置字段，不把装配位置误改成材料坐标。

原型“导出预览计划”已接系统保存入口，原样序列化当前 SDK 计划 JSON，不另造格式或从渲染 float 点缓存反推坐标。保留 schema、sourceRevision、planHash、材料、作者矩阵、pointStream 资产引用及 `physicalMachine:false / virtual-runtime-only`；文件依赖源工程点资产，不是自包含点流或设备作业。对话框冻结 root/revision/planHash，接受时再次核对当前 ready 计划；取消、返回编辑、重生成或换工程后的旧返回不得写文件。QSaveFile 原子写入，失败保留目标文件；导出不改工程或解锁编辑。真实 SDK 和实际 Main 离屏检查覆盖 JSON 与 SDK 计划一致、源身份、旧对话框拒绝及已有文件不被截断，未打开原生文件对话框。

## 跨仓缺口与实施顺序

SDK 已交付的领域接缝与桌面待办：

1. 家具生成 C ABI 已由 SDK `66704ea` 交付并接入桌面，名义五板件与稳定 ID、真实范例、参数重生成、同工程二维排版和桌板表面编辑已贯通。完整几何撤销与 GPU 视觉仍待完成，应用不承担板件生成算法。
2. 单板排版边界/间距诊断与同源切割计划/预览；当前激光 2D CAM 不能宣称为 18 mm 板材铣削计划。
3. SDK 已提供 CSV 点资产 reader 与 `maker_project_start_engrave_points`，返回冻结 revision/planHash 的 world-mm CBOR Sequence 预览；桌面已接不可变点缓存、Filament 点拓扑、玻璃材料体/余量及同源点序播放。实际 GPU 效果仍未验证。原范例是旧 `x,y,z` CSV（不是 CAVOPTS），现已迁移并通过真实 open/save/check。
4. 删除/替换三维节点/定义与导入撤销所需反向事务。当前节点变换/重挂可以先接，缺失删除不能用隐藏冒充。
5. SDK 已提供 `setSurfaceBinding` definition/instance scope 与反向删除；桌面已接表面二维编辑、SDK frame 映射、源内容纹理，以及 `c3caf35` 的 binding 专用 CAM 请求与同源软件预览。表面设备加工和 18 mm 板材加工均未开放。

完整三维逆操作的最小需求如下，交总架构协调 SDK；这是待确认契约，不是已交付能力。优先复用现有 apply 的原子事务和 expectedRevision，不要求另起几何系统或在桌面生成 mesh。

| 受阻桌面调用 | 当前缺口与最小契约 |
| --- | --- |
| `MakerSdkAdapter::importGltf` / `maker_project_start_import_gltf` | 当前成功后清空 undo/redo。需要能按快照中稳定 ID 原子移除本次新增节点/定义，并按原 ID、父级、作者矩阵、metadata 与原顺序恢复；重做复用原资产 hash，不能重新导入而生成另一批 ID。 |
| 原型删除选中三维模型 | 当前没有节点/定义删除 edit。需要 SDK 明确子树移除与共享定义的引用规则，在同一事务中处理目标节点、其 surfaceBindings/pointEngravingSetups 等引用；其他实例引用的定义不可误删。还需恢复这些节点、引用与原顺序的逆操作，不能用隐藏替代。 |
| `MakerSdkAdapter::generateFurniture` / `maker_project_generate_furniture` | 当前成功后清空 undo/redo；生成器替换同 ID definition 的几何与派生排版。需要原子恢复/替换 definition、node、派生二维对象及关联 binding/setup 的能力，保留 generator 参数、扩展字段、叠放顺序和旧资产 hash，使一次撤销恢复生成前完整工程、一次重做恢复生成结果。 |

以上可由一套 SDK 校验的场景增删/替换事务，或 SDK 自有完整事务历史交付，具体 edit 名称由 SDK 确认。共同要求：expectedRevision 冲突全失败；任一悬空引用/非法层级全事务回滚；资产采用现有内容寻址 reader，并在历史仍引用时保持可恢复；保存重开可读取恢复后的完整工程。桌面负责既有撤销入口与选择恢复，不复制 SDK 几何、资产导入或引用完整性算法。只恢复节点矩阵的现有 `reparent3dNode` 不能覆盖定义增删/替换；因此当前三个调用的受限行为继续如实保留，不阻塞模型居中、等比尺寸等已有 transform 契约的功能。

桌面基础快照/reader/GLB/事务历史已提交 `84949ac`，2D 原型纠偏已提交 `bb67d63`。继续在已有真实 mesh 接缝上完成场景产品路径，按 SDK 实际交付逐步接点集与板件，不等待全部领域能力齐备，也不把基础视口完成当作场景 2/3 完成。

当前验证严格禁止可见窗口、激活应用、抢焦点、原生输入、截图、录屏或浏览器证据；只用源码、构建、headless/offscreen 验证，不停止或重启用户应用。实际 GPU 产品检查保持未验证，只有人类明确授权后才能进行。离屏 SDK/UI 测试不能替代 GPU 渲染验收。只本地提交，保留既有 past/v1、layout 与 session 用户改动。
