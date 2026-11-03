// 核的公共入口（平台无关）。将来 mobile/tablet 抽成独立包时，这是对外契约面。
// 一期不拆仓：UI 侧仍可深路径 import，index 只作为"核边界"的显式声明。
export * from './types';
export * from './platform';
export * from './store';
export * from './commands';
export * from './geometry';
export * from './geometryOps';
export * from './cam';
export * from './material';
export * from './laserLimits';
export * from './preflight';
export * from './jobCommands';
export * from './boxTransform';
export * from './materialTest';
export * from './shapes';
export * from './groups';
export * from './gcodeXtool';
export * from './gcodeDialect';
export * from './nodeOps';
export * from './imageOps';
export * from './raster';
export * from './assets';
export * from './project';
export * from './errors';
export * from './arrayUtils';
export * as loaders from './loaders';
