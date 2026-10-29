import type { Geometry2D } from '../../core/types';
import type { NodeLocator } from '../../core/nodeOps';

export type Tool = 'select' | 'rect' | 'circle' | 'text';

export type LaserScope = 'object' | 'layer';

export type MaterialChoice = Record<LaserScope, string>;

export type ToastKind = 'ok' | 'error';

export interface ToastMessage {
  text: string;
  kind: ToastKind;
}

export interface TextDialogValue {
  content: string;
  size: number;
  lineHeight: number;
  fontPath?: string;
}

export interface TextDialogInitial {
  content: string;
  size: number;
  lineHeight?: number;
  fontPath?: string;
}

export interface NodeEditState {
  objectId: string;
  geometry: Geometry2D;
  locator: NodeLocator | null;
  /** 多节点对齐用：shift 点选累积的节点集合。 */
  marked: NodeLocator[];
  drag: { locator: NodeLocator; original: Geometry2D } | null;
}

export interface ImportInput {
  name: string;
  data: Uint8Array;
  path?: string;
}
