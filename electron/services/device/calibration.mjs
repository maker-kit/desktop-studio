import { failure } from '../workspace/tasks.mjs';

export const validId = value => typeof value === 'string' && /^[A-Za-z0-9._:-]{1,128}$/.test(value);
export function cameraBinding(value, deviceId) {
  const p = value?.profile, c = value?.capabilities;
  if (!value || value.device_id !== deviceId || !validId(value.camera_id) || value.camera_id === deviceId || value.status !== 'active'
    || !validId(value.binding_revision) || !p || !validId(p.workspace_id) || !validId(p.device_config_revision)
    || ![p.width_mm, p.height_mm].every(n => Number.isFinite(n) && n > 0) || !p.axes || !p.origin
    || !c?.capture_still || !c.content_types?.includes('image/jpeg') || ![c.max_width_px, c.max_height_px].every(n => Number.isSafeInteger(n) && n > 0 && n <= 65535))
    throw failure('unavailable', '云端相机绑定、能力或毫米工作区无效');
  return structuredClone(value);
}
export function photoCalibration(photo, binding, canvas) {
  const c = photo?.calibration, p = binding?.profile, m = c?.pixel_to_workspace_mm, v = c?.valid_for;
  if (!p || photo.device_id !== binding.device_id || photo.camera_id !== binding.camera_id || !validId(photo.placement_revision)
    || c?.status !== 'valid' || !validId(c.calibration_id) || c.workspace_id !== p.workspace_id
    || v?.device_id !== binding.device_id || v.camera_id !== binding.camera_id || v.device_config_revision !== p.device_config_revision
    || c.workspace?.width_mm !== p.width_mm || c.workspace.height_mm !== p.height_mm || c.workspace.origin !== p.origin || c.workspace.axes !== p.axes
    || !Number.isFinite(c.measured_error_mm) || c.measured_error_mm < 0 || canvas.unit !== 'mm')
    throw failure('conflict', '照片与相机、设备配置或毫米工作区不一致');
  if (c.mode !== 'device_rectified' || !Array.isArray(m) || m.length !== 9 || !m.every(Number.isFinite)
    || m[6] !== 0 || m[7] !== 0 || m[8] !== 1 || Math.abs(m[0] * m[4] - m[1] * m[3]) < 1e-12)
    throw failure('unavailable', '当前仅接通设备已校正的仿射标定；原图校正或透视标定尚未接通');
  // Physical axes require an explicit profile. The existing virtual fixture has
  // the formally versioned device_profile axes and is always labeled simulated.
  if (!photo.simulated && p.axes !== 'x_right_y_down') throw failure('unavailable', '真机坐标轴尚未声明为 x_right_y_down，不能猜测照片方向');
  return [m[0], m[3], m[1], m[4], m[2], m[5]];
}
