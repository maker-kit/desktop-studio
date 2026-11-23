import { button, el, field, notice, showDialog } from './dom.mjs';
const number = (value, min, max, step = .1) => el('input', { type: 'number', value, min, max, step });
export function laserProperties(container, object, run) {
  const intent = structuredClone(object.laser || { mode: 'engraveLine', powerPercent: 18, feedMmMin: 1200, repeat: 1, airAssist: false });
  const output = el('input', { type: 'checkbox', checked: object.output !== false }), air = el('input', { type: 'checkbox', checked: intent.airAssist });
  const modes = object.kind === 'image' ? ['raster'] : ['cut', 'engraveLine', 'engraveFill'];
  const mode = el('select', {}, modes.map(value => el('option', { value }, ({ cut: '切割', engraveLine: '线雕', engraveFill: '填充雕刻', raster: '图片扫描' })[value]))); mode.value = intent.mode;
  const details = el('details', {}, el('summary', {}, '加工意图'), field('参与加工', output), field('方式', mode));
  for (const [key, label, min, max, step] of [['powerPercent', '功率 · %', 0, 100], ['feedMmMin', '速度 · mm/min', .1], ['repeat', '重复次数', 1, 100, 1], ['lineIntervalMm', '扫描行距 · mm', .01, 10, .01]]) {
    const input = number(intent[key] ?? .2, min, max, step); input.addEventListener('input', () => { intent[key] = Number(input.value); }); details.append(field(label, input));
  }
  details.append(field('气辅', air), button('保存加工意图', () => run('artwork.properties', { id: object.id, output: output.checked, laser: { ...intent, mode: mode.value, airAssist: air.checked } })));
  container.append(details);
}

export function imageProperties(container, object, run, request, onError) {
  const settings = structuredClone(object.adjustments), details = el('details', {}, el('summary', {}, '图片调整'));
  for (const [key, label, min, max] of [['brightness', '亮度', -1, 1], ['contrast', '对比度', -1, 1], ['gamma', 'Gamma', .01, 10]]) {
    const input = number(settings[key], min, max, .05); input.addEventListener('input', () => { settings[key] = Number(input.value); }); details.append(field(label, input));
  }
  for (const [key, label] of [['grayscale', '灰度'], ['invert', '反色']]) {
    const input = el('input', { type: 'checkbox', checked: settings[key] }); input.addEventListener('change', () => { settings[key] = input.checked; }); details.append(field(label, input));
  }
  const crop = settings.cropNormalized || [0, 0, 1, 1], cropInputs = crop.map(n => number(n, 0, 1, .01));
  details.append(el('div', { className: 'field-grid' }, cropInputs.map((input, i) => field(`裁剪 ${['X', 'Y', '宽', '高'][i]} · 0–1`, input))),
    button('保存图片设置', () => run('artwork.properties', { id: object.id, adjustments: { ...settings, cropNormalized: cropInputs.map(input => Number(input.value)) } })));
  container.append(details, button('提取轮廓…', () => {
    const threshold = number(128, 0, 255, 1), speckle = number(4, 0, 128, 1), status = notice('SDK 提取后先预览，加入前不修改工程。');
    let busy = false, preview;
    const content = el('div', { className: 'stack' }, field('阈值', threshold), field('小斑点过滤', speckle), status);
    const modal = showDialog('描摹图片', content, [
      { label: '取消', cancel: true, run: close => { if (busy) { request('cam.cancel').catch(onError); return; } close(); } },
      { label: '提取轮廓', primary: true, run: async () => {
        if (busy) return; busy = true; status.textContent = '正在提取…';
        try {
          preview = await request('artwork.trace', { id: object.id, settings: { threshold: Number(threshold.value), filterSpeckle: Number(speckle.value) } });
          const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg'), path = document.createElementNS(svg.namespaceURI, 'path');
          svg.setAttribute('viewBox', `0 0 ${object.widthMm} ${object.heightMm}`); svg.setAttribute('style', 'width:100%;height:180px;background:white'); path.setAttribute('d', preview.path.d); path.setAttribute('fill', '#405776'); svg.append(path); content.querySelector('svg')?.remove(); content.append(svg);
          status.textContent = '只读轮廓预览；加入后源图保留，并关闭源图加工。';
        } catch (error) { status.textContent = error.message; preview = null; } finally { busy = false; }
      } },
      { label: '加入工程', run: async close => {
        if (busy || !preview) return; busy = true;
        try { await request('artwork.traceApply', { id: preview.id }); busy = false; close(); }
        catch (error) { status.textContent = error.message; onError(error); } finally { busy = false; }
      } }
    ]);
    modal.dialog.addEventListener('cavo-close-request', event => { if (busy) { event.preventDefault(); request('cam.cancel').catch(onError); } });
    modal.dialog.addEventListener('cancel', event => { if (busy) { event.preventDefault(); request('cam.cancel').catch(onError); } });
  }));
}
