import { button, el, icon, notice, showDialog } from './dom.mjs';

export function jobDispatch(container, { name, status, attributes, complete, progress, actions, details }) {
  container.append(el('div', { className: 'fdm-heading' }, el('h3', {}, name),
    button('?', () => showDialog('作业详情', el('div', { className: 'fdm-detail job-details' }, details())), 'fdm-help',
      { 'aria-label': '作业详情', 'aria-haspopup': 'dialog', title: '作业详情' })),
  el('p', { ...attributes, role: 'status', className: complete ? 'fdm-status fdm-complete' : 'fdm-status' },
    complete ? icon('check') : null, status));
  if (progress) {
    container.append(el('progress', { max: 100, value: progress.percent, ...progress.attributes }),
      notice(progress.label ?? `${progress.percent}%`));
  }
  container.append(...actions);
}
