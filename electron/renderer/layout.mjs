import { button, el, field, notice } from './dom.mjs';

export function layoutTools(container, workspace, device, run) {
  if (workspace.scene.space3d?.nodes?.length) return;
  const layout = workspace.layout || {}, camera = device?.camera || {}, photo = layout.photo;
  const width = el('input', { type: 'number', min: 1, max: 3000, value: 82 }), height = el('input', { type: 'number', min: 1, max: 3000, value: 46 });
  const section = el('details', { className: 'stack photo-controls' }, el('summary', {}, '材料与设备照片'),
    el('div', { className: 'field-grid' }, field('材料宽 · mm', width), field('材料高 · mm', height)),
    button('添加铭牌材料', () => run('layout.addMaterial', { widthMm: Number(width.value), heightMm: Number(height.value) })),
    notice(`${layout.materialCount || 0} 块材料 · ${layout.locked ? '布局已固定' : '可调整位置'}`),
    button(layout.locked ? '解除材料锁定' : '确认布局已固定', () => run(layout.locked ? 'layout.unlock' : 'layout.lock')));
  if (photo) section.append(notice(`${photo.simulated ? '模拟定位样本 · ' : ''}${photo.camera_id} · ${photo.valid ? '标定与摆放已核验' : '照片已失效，请同步或重新拍照'}`),
    notice(`${photo.captured_at} · ${photo.clock_quality === 'unsynchronized' ? '设备时钟未同步' : '设备时钟已同步'}`),
    button('移除定位照片', () => run('layout.clearPhoto')));
  if (device?.deviceId) {
    const cameras = el('select', { 'aria-label': '设备相机' }, el('option', { value: '' }, '选择云端绑定相机'),
      (camera.cameras || []).map(c => el('option', { value: c.camera_id }, c.camera_id)));
    cameras.value = camera.cameraId || '';
    section.append(button('读取已绑定相机', () => run('camera.list')), cameras,
      button('连接相机', () => run('camera.connect', { id: cameras.value })),
      button('同步相机状态', () => run('camera.sync'), '', { 'data-camera-sync': 'true' }),
      button('获取设备照片', () => run('camera.capture'), 'primary', { disabled: !camera.available }),
      notice(camera.capture?.message || camera.capture?.phase || '照片通过设备上传、云端登记及校验后成为非加工背景。'));
    if (camera.capture && !['applied', 'cancelled', 'error'].includes(camera.capture.phase)) section.append(button('请求取消拍摄', () => run('camera.cancel'), '', { 'data-cancel-camera': 'true' }));
  } else section.append(notice('在“加工 → 账户与设备”连接独立 Electron 客户端后，可获取设备绑定的相机照片。'));
  container.append(section);
}
