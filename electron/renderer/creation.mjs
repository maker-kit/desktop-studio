import { el, button, icon, field } from './dom.mjs';
import { stamp } from './inspector.mjs';

// Creation navigation owns presentation only; every mutation still goes through SDK routes.
export class CreationPanel {
  constructor({ rail, host, workspace, catalog, request, onError, text, image, ink, model, draw, changed }) {
    Object.assign(this, { rail, host, workspace, catalog, request, onError, text, image, ink, model, draw, changed });
    this.open = false;
    this.header = el('header', { className: 'creation-header' }, el('strong', {}, '图形'),
      button(icon('close'), () => this.toggle(false), 'icon-button', { 'aria-label': '关闭图形面板' }));
    this.content = el('div', { className: 'creation-content' }); host.replaceChildren(this.header, this.content); host.hidden = true;
    document.addEventListener('pointerdown', event => { if (this.popup && !this.popup.contains(event.target) && !this.trigger?.contains(event.target)) this.closeMenu(); });
    document.addEventListener('keydown', event => { if (event.key === 'Escape' && this.popup) { this.closeMenu(); this.trigger?.focus(); } });
  }
  toggle(value = !this.open) { this.open = value; this.host.hidden = !value; this.closeMenu(); this.update(); this.changed(); }
  update() {
    const workspace = this.workspace();
    this.shapeButton?.setAttribute('aria-expanded', String(this.open)); this.shapeButton?.classList.toggle('active', this.open);
    if (!this.open || !workspace) return;
    const frozen = stamp(workspace), run = (method, args) => this.request(method, { ...frozen, ...args }).catch(this.onError);
    const object = workspace.scene.objects.find(o => o.id === workspace.selection?.objectId);
    const padding = el('input', { type: 'number', min: 0, max: 100, step: .1, value: object?.border?.paddingMm ?? 3 }), output = el('input', { type: 'checkbox', checked: object?.border?.output ?? false });
    const laser = object?.border?.laser || { mode: 'engraveLine', powerPercent: 18, feedMmMin: 1200, repeat: 1, airAssist: false };
    const preview = item => {
      const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg'), path = document.createElementNS(svg.namespaceURI, 'path');
      svg.setAttribute('viewBox', '0 0 100 100'); path.setAttribute('d', item.d); path.setAttribute('fill', 'none'); path.setAttribute('stroke', 'currentColor'); path.setAttribute('stroke-width', '3');
      if (item.dashArray) path.setAttribute('stroke-dasharray', item.dashArray); svg.append(path); return svg;
    };
    this.content.replaceChildren(el('div', { className: 'row creation-drawing' }, button('绘制矩形', () => this.draw('rectangle'), '', { disabled: workspace.readOnly }), button('绘制椭圆', () => this.draw('ellipse'), '', { disabled: workspace.readOnly })), ...[['patterns', '图案'], ['borderPreviews', '边框']].map(([key, title]) => el('section', { className: 'art-section' },
      el('h3', {}, title), el('div', { className: 'art-grid' }, (this.catalog()[key] || []).map(item => button([preview(item), el('span', {}, item.label)],
        () => key === 'patterns' ? run('artwork.pattern', { key: item.key }) : run('artwork.border', { id: object.id,
          border: { style: item.style, paddingMm: Number(padding.value), output: output.checked, laser } }),
        object?.border?.style?.kind === item.styleKind ? 'selected' : '', { disabled: workspace.readOnly || (key === 'borderPreviews' && !object), title: item.label }))),
      ...(key === 'borderPreviews' ? [field('边框留距 · mm', padding), field('输出边框', output), button('更新边框', () => run('artwork.border', { id: object.id, border: { ...object.border, paddingMm: Number(padding.value), output: output.checked, laser } }), '', { disabled: workspace.readOnly || !object?.border }), button('移除边框', () => run('artwork.border', { id: object.id, border: null }), '', { disabled: workspace.readOnly || !object?.border })] : []))));
    padding.disabled = output.disabled = workspace.readOnly || !object;
  }
  buttons(toolButton) {
    this.shapeButton = toolButton('shape', '图形', () => this.toggle());
    this.shapeButton.setAttribute('aria-controls', this.host.id); this.shapeButton.setAttribute('aria-expanded', String(this.open));
    const menuButton = (name, label, items) => {
      const trigger = toolButton(name, label, () => this.menu(trigger, items));
      trigger.setAttribute('aria-haspopup', 'menu'); trigger.setAttribute('aria-expanded', 'false');
      trigger.addEventListener('pointerenter', () => this.menu(trigger, items));
      trigger.addEventListener('keydown', event => { if (event.key === 'ArrowRight' || event.key === 'ArrowDown') { event.preventDefault(); this.menu(trigger, items); this.popup?.querySelector('button')?.focus(); } });
      return trigger;
    };
    return [this.shapeButton, menuButton('image', '图片与手绘', [['导入图片', this.image], ['新建手绘', () => this.ink(false)], ['继续编辑手绘', () => this.ink(true)]]),
      menuButton('text', '添加文字 · T', [['添加文字', this.text]])];
  }
  menu(trigger, items) {
    if (this.popup && this.trigger === trigger) return;
    this.closeMenu(); this.trigger = trigger; trigger.setAttribute('aria-expanded', 'true');
    this.popup = el('div', { className: 'tool-popup', role: 'menu', 'aria-label': trigger.getAttribute('aria-label') }, items.map(([label, action]) =>
      button(label, () => { this.closeMenu(); action(); }, '', { role: 'menuitem' })));
    this.popup.style.top = `${trigger.offsetTop}px`; this.rail.append(this.popup);
    this.popup.addEventListener('keydown', event => {
      const items = [...this.popup.querySelectorAll('button')], at = items.indexOf(document.activeElement);
      if (['ArrowDown', 'ArrowUp', 'Home', 'End'].includes(event.key)) {
        event.preventDefault(); items[event.key === 'Home' ? 0 : event.key === 'End' ? items.length - 1 : (at + (event.key === 'ArrowDown' ? 1 : -1) + items.length) % items.length].focus();
      }
    });
  }
  closeMenu() { this.popup?.remove(); this.popup = null; this.trigger?.setAttribute('aria-expanded', 'false'); }
}
