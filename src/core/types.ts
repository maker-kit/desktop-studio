import type { ImageAdjustOps } from './imageOps';

export type Id = string;

export interface Point {
  x: number;
  y: number;
}

export interface Rect {
  x: number;
  y: number;
  width: number;
  height: number;
}

export interface Transform {
  x: number;
  y: number;
  scaleX: number;
  scaleY: number;
  rotation: number;
}

export interface ContourNode {
  contour: Point[];
  holes: ContourNode[];
}

export interface Geometry2D {
  closed: ContourNode[];
  open: Point[][];
  unit: 'mm';
  origin: Point;
}

export type LaserMode = 'cut' | 'engrave' | 'engrave-line' | 'depth' | 'raster';

export type ScanMode = 'uni' | 'bi';

/** 真 2.5D 变功率扫描段：世界坐标一段水平线，功率 0–100。 */
export interface RasterSegment {
  x0: number;
  x1: number;
  power: number;
}

/** 真 2.5D 一条扫描行：世界 y + 若干变功率段。纯数据，可序列化进 .cavo。 */
export interface RasterRow {
  y: number;
  segments: RasterSegment[];
}

export interface LaserAttr {
  mode: LaserMode;
  power: number;
  /** Feed rate in mm/min. Emitted directly as the G-code F word (no ×60 conversion). */
  speed: number;
  repeat: number;
  depth?: number;
  grayscale?: number;
  /** Kerf compensation in mm (cut). */
  kerf?: number;
  /** Focus offset in mm, positive = lower the head. */
  zOffset?: number;
  airAssist?: boolean;
  scanMode?: ScanMode;
  /** Overcut in mm past the start point (cut). */
  overcut?: number;
  resumeFromBreak?: boolean;
  /** 雕刻密度：扫描行间距 mm。填充雕刻与图像雕刻共用（D3）；缺省值见 laserLimits.lineInterval。 */
  rasterLineInterval?: number;
  /** 真 2.5D：灰度→功率曲线弯曲度，1=线性。可配（材料响应不同）。 */
  rasterGamma?: number;
  /** 真 2.5D：≥此灰度视为白、跳过（0–255）。默认 250。 */
  rasterWhite?: number;
  /** 图像模式（R9f）：灰度变功率（缺省）或 Jarvis 抖动（0/满功率两级）。 */
  ditherMode?: DitherMode;
}

export type DitherMode = 'grayscale' | 'jarvis';

export interface Layer {
  id: Id;
  name: string;
  visible: boolean;
  locked: boolean;
  laser?: LaserAttr;
}

export interface TextMeta {
  content: string;
  fontPath: string;
  size: number;
  lineHeight?: number;
}

export interface SceneObject {
  id: Id;
  layerId: Id;
  name: string;
  transform: Transform;
  geometry: Geometry2D;
  laser?: LaserAttr;
  text?: TextMeta;
  /** 源位图资产 id（位图导入时回填）；真 2.5D 栅格雕刻据此回取原始灰度。向后兼容。 */
  sourceAssetId?: Id;
  /** 是否参与加工（R4 “执行”开关）。缺省视为 true；false = 留在画布作参考、不出路径。 */
  output?: boolean;
  /**
   * 本对象就是位图本身（D2）：几何 = 图片外框，像素经 sourceAssetId 回取。
   * 旧工程里描摹出的矢量也带 sourceAssetId，但没有此标记——它们不是位图，不能按位图画。
   */
  bitmap?: true;
  /** 所属组合（Ctrl/⌘G）。同 groupId 的对象一起选中、一起移动；缺省 = 未组合。 */
  groupId?: Id;
  /** 位图对象的图像调节参数（R9b）。只作用于显示与 CAM 取灰度，源资产不改。 */
  imageAdjust?: ImageAdjustOps;
}

/** 工程级材料上下文（R5）。缺省 = 未知材料。厚度只存储与显示，不参与换算。 */
export interface CanvasMaterial {
  id: string;
  thickness?: number;
}

export interface CanvasState {
  width: number;
  height: number;
  unit: 'mm';
  mode: '2D' | '2.5D';
  background: string;
  material?: CanvasMaterial;
  /** 导出 G-code 方言：缺省标准；'xtool' 输出 xTool .gc（样例推导、未经真机验证）。 */
  gcodeDialect?: 'standard' | 'xtool';
}

export interface SceneState {
  canvas: CanvasState;
  layers: Layer[];
  objects: Map<Id, SceneObject>;
}

export interface AssetRef {
  id: Id;
  hash: string;
  name: string;
  mime: string;
  path?: string;
}

export interface AssetRecord extends AssetRef {
  bytes: Uint8Array;
}

export interface ProjectState {
  scene: SceneState;
  assets: Map<Id, AssetRecord>;
}

export interface LaserPass {
  mode: LaserMode;
  paths: Point[][];
  power: number;
  speed: number;
  repeat: number;
  depth?: number;
  kerf?: number;
  zOffset?: number;
  airAssist?: boolean;
  scanMode?: ScanMode;
  overcut?: number;
  resumeFromBreak?: boolean;
  /** 真 2.5D 栅格雕刻的变功率扫描行；raster 模式用此、其余模式用 paths。 */
  rasterRows?: RasterRow[];
  sourceObjectIds: Id[];
  order: number;
}

export interface LaserJob {
  passes: LaserPass[];
  createdAt: string;
}

export interface Command {
  label?: string;
  apply(project: ProjectState): void;
  invert(): Command;
}

export type ImportFormat = 'svg' | 'dxf' | 'bitmap' | 'cavo' | 'unknown';

export interface SceneFragment {
  objects: SceneObject[];
}

export const DEFAULT_CANVAS: CanvasState = {
  width: 400,
  height: 400,
  unit: 'mm',
  mode: '2D',
  background: '#11151b',
};

export const DEFAULT_LASER: LaserAttr = {
  mode: 'cut',
  power: 65,
  speed: 1200,
  repeat: 1,
  depth: 0,
  grayscale: 100,
  kerf: 0,
  zOffset: 0,
  airAssist: true,
  scanMode: 'bi',
  overcut: 0,
  resumeFromBreak: false,
};

export const DEFAULT_TRANSFORM: Transform = {
  x: 0,
  y: 0,
  scaleX: 1,
  scaleY: 1,
  rotation: 0,
};

/** 位图对象判定的唯一口径（D2）。 */
export function isBitmapObject(object: SceneObject | undefined | null): object is SceneObject & { sourceAssetId: Id } {
  return Boolean(object?.bitmap && object.sourceAssetId);
}
