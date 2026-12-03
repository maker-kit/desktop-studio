'use strict';
const methods = new Set([
  'app.bootstrap', 'settings.update', 'agent.configure', 'agent.select', 'agent.models', 'agent.send', 'agent.stop', 'agent.newConversation',
  'studio.startFromPrompt', 'studio.new', 'studio.open', 'studio.openRecent', 'studio.openExample', 'studio.switch', 'studio.close',
  'studio.removeRecent', 'studio.relocate',
  'studio.select', 'studio.view', 'studio.save', 'studio.rename', 'studio.undo', 'studio.redo', 'studio.check', 'studio.checkout', 'studio.refresh', 'studio.export', 'studio.import',
  'artwork.text', 'artwork.image', 'artwork.addPath', 'artwork.transform', 'artwork.delete', 'artwork.trace', 'artwork.border', 'artwork.ink', 'artwork.inkSource',
  'artwork.properties', 'artwork.traceApply', 'artwork.pattern', 'artwork.batch', 'furniture.generate', 'furniture.edit', 'model.import', 'model.delete', 'model.sample', 'model.transform', 'glass.setup',
  'cam.generate', 'cam.cancel', 'cam.preview', 'cam.export', 'fdm.setup', 'fdm.place', 'fdm.slice', 'fdm.cancel', 'fdm.preview', 'fdm.dispatch', 'fdm.start', 'fdm.sample', 'asset.read', 'proposal.apply', 'proposal.reject', 'studio.cover',
  'connections.status', 'connections.cancel', 'account.configure', 'account.login', 'account.restore', 'account.logout', 'account.devices', 'account.claim',
  'device.connect', 'device.recover', 'device.abandon', 'device.disconnect', 'device.sync', 'device.prepare', 'device.start', 'device.stop',
  'camera.list', 'camera.connect', 'camera.capture', 'camera.cancel', 'camera.sync', 'layout.addMaterial', 'layout.lock', 'layout.unlock', 'layout.clearPhoto',
  'community.list', 'community.cover', 'community.detail', 'community.open', 'community.publish'
]);
function validate(method, args) {
  if (!methods.has(method)) throw Object.assign(new Error('未开放的应用操作'), { code: 'permission_denied' });
  if (!args || typeof args !== 'object' || Array.isArray(args) || Buffer.byteLength(JSON.stringify(args)) > 4 * 1024 * 1024)
    throw Object.assign(new Error('请求参数无效或过大'), { code: 'invalid_arguments' });
  return true;
}
module.exports = { methods, validate };
