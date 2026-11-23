import { button, el, field, notice, showDialog } from './dom.mjs';
import { stamp } from './inspector.mjs';

export function paintInk(context, strokes) {
  context.save();
  for (const stroke of strokes) {
    const path = new Path2D();
    for (let i = 0; i < stroke.points.length; i++) {
      const [x, y, pressure] = stroke.points[i], radius = stroke.widthMm * Math.max(.05, pressure) / 2;
      path.moveTo(x + radius, y); path.arc(x, y, radius, 0, Math.PI * 2);
      if (!i) continue;
      const [px, py, pp] = stroke.points[i-1], length = Math.hypot(x-px, y-py);
      if (!length) continue;
      const nx = -(y-py) / length, ny = (x-px) / length, pr = stroke.widthMm * Math.max(.05, pp) / 2;
      path.moveTo(px+nx*pr, py+ny*pr); path.lineTo(px-nx*pr, py-ny*pr); path.lineTo(x-nx*radius, y-ny*radius); path.lineTo(x+nx*radius, y+ny*radius); path.closePath();
    }
    const [r,g,b,a] = stroke.rgba16;
    context.fillStyle = `rgba(${r/257},${g/257},${b/257},${a/65535})`;
    context.globalCompositeOperation = stroke.eraser ? 'destination-out' : 'source-over'; context.fill(path);
  }
  context.restore();
}

export async function renderInkSource(source) {
  const [x,y,w,h] = source.boundsMm, factor = source.dpi / 25.4;
  const width = Math.ceil(w*factor), height = Math.ceil(h*factor);
  if (width < 1 || height < 1 || width > 32768 || height > 32768 || width*height > 64_000_000) throw new Error('手绘输出尺寸无效');
  const canvas = new OffscreenCanvas(width, height), context = canvas.getContext('2d');
  context.setTransform(factor, 0, 0, factor, -x*factor, -y*factor); paintInk(context, source.strokes);
  const blob = await canvas.convertToBlob({ type: 'image/png' });
  return blob.arrayBuffer();
}

export async function inkEditor({ workspace, objectId, request, onError, drafts }) {
  if (workspace.readOnly) return;
  const frozen = stamp(workspace), key = `${workspace.id}:${objectId || 'new'}`;
  let source = drafts.get(key), expectedSourceAssetHash;
  if (!source && objectId) {
    const stored = await request('artwork.inkSource', { ...frozen, id: objectId }); source = stored.source; expectedSourceAssetHash = stored.expectedSourceAssetHash;
  }
  if (!source) source = { schemaVersion: 1, codec: 'maker-desktop-ink', rendererVersion: 1, unit: 'mm', boundsMm: [0,0,120,80], dpi: 254, strokes: [] };
  source = structuredClone(source);
  if (objectId && !expectedSourceAssetHash) { const stored = await request('artwork.inkSource', { ...frozen, id: objectId }); expectedSourceAssetHash = stored.expectedSourceAssetHash; }
  let pending, changed = drafts.has(key), undo = [], redo = [], busy = false;
  const canvas = el('canvas', { width: 600, height: 400, style: 'width:100%;touch-action:none;background:repeating-conic-gradient(#e9edf2 0 25%,#fff 0 50%) 0/16px 16px;border-radius:10px' });
  const color = el('input', { type: 'color', value: '#253a52' }), width = el('input', { type: 'number', value: 1, min: .1, max: 20, step: .1 });
  const eraser = el('input', { type: 'checkbox' }), dpi = el('input', { type: 'number', min: 72, max: 1200, value: source.dpi });
  const status = notice('笔迹会保留为可编辑源；放入作品后才修改工程。');
  const paint = () => {
    const c = canvas.getContext('2d'); c.setTransform(1,0,0,1,0,0); c.clearRect(0,0,canvas.width,canvas.height);
    const [x,y,w,h] = source.boundsMm; c.setTransform(canvas.width/w,0,0,canvas.height/h,-x*canvas.width/w,-y*canvas.height/h);
    paintInk(c, pending ? [...source.strokes,pending.stroke] : source.strokes);
  };
  const point = event => { const r = canvas.getBoundingClientRect(), [x,y,w,h] = source.boundsMm;
    return [x+(event.clientX-r.left)/r.width*w,y+(event.clientY-r.top)/r.height*h,event.pointerType === 'pen' ? event.pressure : 1]; };
  canvas.addEventListener('pointerdown', event => {
    if (busy || event.button !== 0 || pending) return; canvas.setPointerCapture(event.pointerId);
    const rgb = color.value.match(/[a-f0-9]{2}/gi).map(v => parseInt(v,16)*257);
    pending = { id: event.pointerId, stroke: { widthMm: Number(width.value), rgba16: [...rgb,65535], eraser: eraser.checked, points: [point(event)] } }; paint();
  });
  canvas.addEventListener('pointermove', event => { if (pending?.id !== event.pointerId) return; for (const sample of event.getCoalescedEvents?.() || [event]) pending.stroke.points.push(point(sample)); paint(); });
  canvas.addEventListener('pointerup', event => { if (pending?.id !== event.pointerId) return; undo.push(structuredClone(source.strokes)); redo = []; source.strokes.push(pending.stroke); pending = null; changed = true; paint(); });
  canvas.addEventListener('pointercancel', () => { pending = null; paint(); });
  const history = backward => { if (pending || busy) return; const from = backward ? undo : redo, to = backward ? redo : undo; if (from.length) { to.push(source.strokes); source.strokes = from.pop(); changed = true; paint(); } };
  const content = el('div', { className: 'stack' }, canvas, el('div', { className: 'row' }, field('颜色', color), field('画笔 · mm', width), field('橡皮擦', eraser), field('输出 DPI', dpi)),
    el('div', { className: 'row' }, button('撤销笔画', () => history(true)), button('重做笔画', () => history(false)), button('清空', () => showDialog('清空笔迹', notice('清空当前草稿的全部笔画，可撤销。'), [
      { label: '取消', cancel: true, run: close => close() }, { label: '清空', run: close => { close(); if (busy || pending) return; undo.push(source.strokes); source.strokes = []; redo=[]; changed=true; paint(); } }
    ]))), status);
  const { dialog, close } = showDialog(objectId ? '继续编辑手绘' : '新建手绘', content, [
    { label: '保留草稿并返回', cancel: true, run: close => { if (busy) return; source.dpi=Number(dpi.value); drafts.set(key, source); close(); } },
    { label: objectId ? '更新作品图片' : '放入作品', primary: true, run: async close => {
      if (busy || pending) return; busy=true; source.dpi=Number(dpi.value);
      try { await request('artwork.ink', { ...frozen, ...source, id: objectId, expectedSourceAssetHash }); drafts.delete(key); changed=false; close(); }
      catch (error) { status.textContent=error.message; onError(error); } finally { busy=false; }
    } }
  ]);
  const preserve = event => { if (!changed && !busy) return; event.preventDefault(); if (!busy) { source.dpi=Number(dpi.value); drafts.set(key, source); close(); } };
  dialog.addEventListener('cancel', preserve);
  dialog.addEventListener('cavo-close-request', event => { if (busy && changed) { event.preventDefault(); return; } if (changed) { source.dpi=Number(dpi.value); drafts.set(key,source); } });
  paint(); return dialog;
}
