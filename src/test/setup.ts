import { setCorePlatform } from '../core/platform';
import { TestPlatform } from './TestPlatform';

// 注入测试版 CorePlatform：核经它取平台能力（SVG 解析 / 文件 IO），不再摸全局 DOM。
// 解耦后核不再依赖全局 DOMParser——原垫片已移除，由 TestPlatform 内部用 @xmldom 解析。
setCorePlatform(new TestPlatform());
