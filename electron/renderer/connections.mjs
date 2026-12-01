import { button, el, field, notice, showDialog, icon } from './dom.mjs';

export function accountDialog({ request, onError, state, changed = () => {}, initial = 'account' }) {
  let account = state?.account || {}, busy = false;
  const config = account.config || {}, endpoints = ['userMcp', 'communityMcp', 'iotOrigin', 'assetOrigin'].map(key => [key, el('input', { type: 'url', value: config[key] || '', placeholder: 'https://…', autocomplete: 'off' })]);
  const sessionOnly = el('input', { type: 'checkbox', checked: config.sessionOnly }), status = notice('登录可选；创作和 AI 可直接使用。');
  status.setAttribute('role', 'status');
  const name = el('input', { autocomplete: 'username', value: account.name || '' }), password = el('input', { type: 'password', autocomplete: 'current-password' });
  const devices = el('div', { className: 'stack' }), identity = notice(''), recovery = el('div', { className: 'stack' });
  let deviceState = state?.device;
  const run = async (method, args = {}) => {
    if (busy) return; busy = true; render(); status.textContent = method === 'account.login' ? '正在登录…' : '正在处理…';
    try {
      const result = await request(method, args); changed(result);
      if (method.startsWith('account.')) account = result;
      if (method === 'account.login' && account.authenticated) password.value = '';
      const fresh = await request('connections.status'); account = fresh.account; deviceState = fresh.device;
      status.textContent = method === 'account.login' ? (account.authenticated ? '已登录' : '登录未完成，请重试') : '操作已确认';
      return result;
    } catch (error) { status.textContent = error.message; }
    finally { busy = false; render(); }
  };
  const render = () => {
    loginForm.hidden = Boolean(account.authenticated); logout.hidden = !account.authenticated;
    login.disabled = busy; logout.disabled = busy; name.disabled = busy; password.disabled = busy;
    refresh.disabled = busy || !account.authenticated || !account.config?.iotOrigin;
    recovery.replaceChildren();
    if (deviceState?.recoveryError) recovery.append(notice(deviceState.recoveryError, 'error-message'));
    if (deviceState?.recoveryRequired) recovery.append(el('h3', {}, '上次未结束的作业'),
      notice(`${deviceState.deviceId} · ${deviceState.preparation.projectTitle || '原工程'} · ${deviceState.preparation.message}`),
      notice('先恢复已保存登录并刷新账户设备，再恢复原作业观察。恢复不会重放下载、装载、回零或启动。'),
      button('恢复原作业观察', () => run('device.recover')), button('读取恢复状态', () => run('connections.status')),
      button('请求停止原作业', () => run('device.stop'), 'danger', { disabled: !deviceState.preparation.canStop }));
    identity.textContent = account.authenticated ? `${account.name} · ${account.sessionOnly ? '仅本次会话' : '系统加密凭据'}` : '尚未登录';
    devices.replaceChildren(...(account.devices || []).map(device => el('div', { className: 'device-row' }, el('strong', {}, device.device_name),
      notice(`${device.device_id} · ${device.presence} · ${device.claim_state}`), button('连接', () => run('device.connect', { deviceId: device.device_id }), '',
        { disabled: device.lifecycle !== 'active' || device.claim_state !== 'ready' || device.provisioning_state !== 'ready' }))));
  };
  const login = button('登录', () => {}, 'primary', { type: 'submit' });
  const loginForm = el('form', { className: 'stack', onsubmit: event => { event.preventDefault(); void run('account.login', { name: name.value, password: password.value }); } }, field('账号', name), field('密码', password), login);
  const logout = button('退出登录', () => run('account.logout'));
  const refresh = button('刷新账户设备', () => run('account.devices'));
  const deviceId = el('input', { placeholder: '设备 ID', autocomplete: 'off' }), pin = el('input', { inputmode: 'numeric', pattern: '[0-9]{8}', maxlength: 8, type: 'password', autocomplete: 'off' });
  const content = el('div', { className: 'stack' }, el('details', { open: !config.userMcp }, el('summary', {}, '服务配置'), endpoints.map(([key, input]) => field(({ userMcp: '账户 MCP', communityMcp: '社区 MCP', iotOrigin: 'IoT 服务', assetOrigin: '对象存储服务' })[key], input)),
    field('仅本次会话；关闭后丢弃登录和设备身份', sessionOnly), button('保存服务配置', () => run('account.configure', { ...Object.fromEntries(endpoints.map(([key, input]) => [key, input.value])), sessionOnly: sessionOnly.checked })),
    button('恢复已保存登录', () => run('account.restore'))),
    recovery, identity, loginForm, logout,
    el('h3', {}, '我的设备'), refresh, devices,
    el('details', {}, el('summary', {}, '认领设备'), field('设备 ID', deviceId), field('八位 PIN', pin), button('认领', async () => { await run('account.claim', { deviceId: deviceId.value.trim(), pin: pin.value }); pin.value = ''; })), status);
  const sections = [...content.children];
  const accountSection = el('section', { className: 'account-section' }, sections[2], sections[3], sections[4],
    el('details', {}, el('summary', {}, '高级'), button('服务配置', () => select('services'))));
  const deviceSection = el('section', { className: 'account-section' }, sections[1], sections[5], sections[6], sections[7], sections[8]);
  const serviceSection = el('section', { className: 'account-section' }, sections[0]); sections[0].open = true;
  const navigation = el('nav', { className: 'account-nav', 'aria-label': '账户与设备分组' });
  const groups = [['account','我的账户',accountSection],['devices','我的设备',deviceSection],['services','服务配置',serviceSection]];
  const select = key => { for (const [id,, section] of groups) section.hidden = id !== key; for (const tab of navigation.children) tab.classList.toggle('active', tab.dataset.page === key); };
  navigation.append(...groups.filter(([id]) => id !== 'services').map(([id,label]) => button(label, () => select(id), '', { 'data-page': id })));
  content.className = 'account-layout'; content.replaceChildren(navigation, el('main', { className: 'account-main' }, accountSection, deviceSection, serviceSection, status));
  select(initial); render(); const modal = showDialog('账户与设备', content); modal.dialog.classList.add('account-dialog');
  modal.dialog.addEventListener('cavo-close-request', event => { if (busy) { event.preventDefault(); request('connections.cancel').catch(onError); } });
  modal.dialog.addEventListener('cancel', event => { if (busy) { event.preventDefault(); request('connections.cancel').catch(onError); } });
  return { ...modal, update: value => { account = value.account; deviceState = value.device; render(); } };
}

export function devicePanel(container, { state, cam, request, onError, account }) {
  const device = state || { connection: 'disconnected' }, preparation = device.preparation;
  const run = (method, args) => request(method, args).catch(onError);
  container.append(el('h3', {}, '设备'), notice(device.deviceId ? `${device.deviceId} · ${device.connection}` : '尚未连接设备'), button('账户与设备…', account));
  if (device.recoveryError) container.append(notice(device.recoveryError, 'error-message'));
  if (!device.deviceId) return;
  container.append(button('同步权威状态', () => run('device.sync')));
  if (device.runtimeId) container.append(el('p', { className: 'notice device-identity', 'data-device-runtime': device.runtimeId }, `运行实例：${device.runtimeId}`));
  if (device.job?.job_id) container.append(el('p', { className: 'notice device-identity', 'data-device-job': device.job.job_id }, `作业：${device.job.job_id}`));
  if (device.job) container.append(notice(`设备作业：${device.job.phase}${device.job.simulated ? ' · 虚拟设备' : ''}`));
  if (device.job?.reason) container.append(notice(device.job.reason));
  if (device.job?.progress) container.append(el('progress', { max: 100, value: device.job.progress.percent, 'aria-label': '权威设备作业进度' }), notice(`${device.job.progress.percent}%`));
  if (Number.isSafeInteger(device.job?.bytesReceived)) container.append(notice(`实际下载：${device.job.bytesReceived}${device.job.bytesTotal ? ` / ${device.job.bytesTotal}` : ''} B`));
  if (cam?.state === 'ready' && cam.jobAvailable && !preparation?.locked) container.append(button('准备加工', () => run('device.prepare'), 'primary'));
  if (!preparation) return;
  if (preparation.scope?.target === 'surface') container.append(notice(`板面雕刻 · ${preparation.scope.surfaceBindingId} · 局部毫米 · 仅虚拟设备`));
  const labels = { uploading: '上传真实作业', synchronizing: '核验最新快照', awaiting_acceptance: '等待下载接受', awaiting_downloaded: '等待下载完成', awaiting_loaded: '等待装载', awaiting_homed: '等待回零', ready: '待启动确认', awaiting_running: '等待权威运行状态', running: '运行中', awaiting_cancelled: '等待停止终态', finished: '已完成', cancelled: '已停止', failed: '设备报告失败', preparation_failed: '准备失败', unknown: '状态未知 · 已锁定归属', abandoned: '已放弃本地旧准备 · 原作业终态未知' };
  container.append(notice(labels[preparation.stage] || preparation.stage), notice(preparation.message || ''));
  if (preparation.canAbandon) container.append(button('放弃旧准备…', () => {
    const frozen = { preparationId: preparation.id, runtimeId: device.runtimeId, jobSequence: device.job.device_seq, positionSequence: device.position.device_seq };
    showDialog('放弃本地旧准备', notice('模拟设备运行实例已变化，且旧准备尚未发送启动。确认仅放弃本地准备，不会把原作业标记为已停止或接管当前设备作业。之后需要重新准备；启动仍需单独确认。'), [
      { label: '取消', cancel: true, run: close => close() }, { label: '确认放弃', run: close => { close(); run('device.abandon', { ...frozen, confirmed: true }); } }
    ]);
  }));
  if (preparation.canStart) container.append(button('确认启动…', () => {
    const frozen = { preparationId: preparation.id, jobId: preparation.jobId };
    showDialog('启动加工', notice(`${preparation.scope?.target === 'surface' ? '板面雕刻 · 局部毫米坐标 · 仅虚拟设备。' : ''}已核对工程 revision ${preparation.revision}、计划、作业 ${preparation.jobId} 和设备回零。确认后发送一次启动命令。`), [
      { label: '取消', cancel: true, run: close => close() }, { label: '确认启动', primary: true, run: async close => { close(); await run('device.start', { ...frozen, confirmed: true }); } }
    ]);
  }, 'primary', { 'data-device-start': 'true' }));
  if (preparation.locked) container.append(button('请求停止', () => run('device.stop'), 'danger', { disabled: preparation.cancelSent || (preparation.stage === 'unknown' && !preparation.canStop) }));
}

export function communityDialog({ request, onError, onWorkspace, workspace, account, communityMcp, coversAvailable = false, host, onBack }) {
  let offset = 0, busy = false, listing = false, sourceVersion = 0;
  const setBusy = value => {
    busy = value;
    more.disabled = value || listing;
    cancel.disabled = !value;
    if (host) host.dataset.busy = String(value);
    return value;
  };
  const items = el('div', { className: 'community-grid' }), status = notice('');
  status.setAttribute('role', 'status');
  const current = version => modal.dialog.isConnected && version === sourceVersion;
  const covers = new Map();
  const queue = [];
  let activeCovers = 0;
  const loadCovers = () => {
    while (activeCovers < 3 && queue.length) {
      const { node, item, version } = queue.shift();
      if (!current(version)) continue;
      const { sha256, size_bytes, mime_type } = item.thumbnail;
      activeCovers++;
      void (async () => {
        try {
          const { src } = await request('community.cover', { id: item.work_id, sha256, size_bytes, mime_type });
          if (!current(version)) return;
          const image = el('img', { alt: '', src });
          await image.decode();
          if (current(version)) node.replaceChildren(image);
        } catch {
          if (current(version)) node.querySelector('small').textContent = '封面暂不可用';
        } finally {
          activeCovers--;
          loadCovers();
        }
      })();
    }
  };
  const observer = coversAvailable ? new IntersectionObserver(entries => {
    for (const { target, isIntersecting } of entries) {
      const entry = covers.get(target);
      if (!isIntersecting || !entry) continue;
      observer.unobserve(target);
      covers.delete(target);
      queue.push(entry);
    }
    loadCovers();
  }, { root: host ?? null, rootMargin: '200px 0px' }) : null;
  const coverFor = (item, version) => {
    const pending = observer && item.thumbnail;
    const node = el('div', { className: 'community-cover' }, icon('community'), el('small', {}, pending ? '正在读取封面…' : '暂无封面'));
    if (pending) {
      covers.set(node, { node, item, version });
      observer.observe(node);
    }
    return node;
  };
  const load = async () => {
    if (busy || listing || !communityMcp) return;
    const version = sourceVersion;
    listing = true;
    more.disabled = true;
    status.textContent = '正在读取社区作品…';
    try {
      const page = await request('community.list', { offset, limit: 24 });
      if (!current(version)) return;
      offset = page.nextOffset;
      for (const item of page.items) items.append(el('article', { className: 'community-card' }, coverFor(item, version), el('strong', {}, item.title || item.work_id), notice(item.description || ''), button('查看作品', async () => {
        try {
          const detail = await request('community.detail', { id: item.work_id });
          if (!current(version)) return;
          const model = detail.support === 'asset', artifact = detail.artifacts.find(a => a.kind === 'model');
          const mode = el('select', { 'aria-label': '社区模型导入方式' }, el('option', { value: 'strict' }, '严格导入'), el('option', { value: 'geometryOnly' }, '仅导入几何'));
          const description = el('div', { className: 'stack' }, notice(detail.description || ''), ...(model ? [field('模型导入方式', mode), notice('仅导入几何会省略材质、纹理等外观；实际兼容性由 SDK 校验。')] : []));
          let opening = false;
          const detailModal = showDialog(detail.title || '社区作品', description, [
            { label: '关闭', cancel: true, run: close => close() }, { label: model ? '导入为独立工程' : '打开独立工程', primary: true, run: async close => {
              if (opening) return; opening = setBusy(true);
              try { const result = await request('community.open', { id: item.work_id, ...(model ? { mode: mode.value, artifactHash: artifact?.sha256 } : {}) }); opening = setBusy(false); close(); modal.close(); onWorkspace(result); }
              catch (error) { onError(error); } finally { opening = setBusy(false); }
            } }
          ]);
          detailModal.dialog.addEventListener('cavo-close-request', event => { if (opening) { event.preventDefault(); request('connections.cancel').catch(onError); } });
          detailModal.dialog.addEventListener('cancel', event => { if (opening) { event.preventDefault(); request('connections.cancel').catch(onError); } });
        } catch (error) { if (current(version)) onError(error); }
      })));
      more.hidden = !page.hasMore;
      more.textContent = '加载更多';
      status.textContent = offset ? `已读取 ${offset} 件作品` : '社区暂无作品';
    } catch (error) {
      if (!current(version)) return;
      status.textContent = error.message;
      more.textContent = '重试';
    } finally {
      if (current(version)) {
        listing = false;
        more.disabled = busy;
      }
    }
  };
  const more = button('加载作品', load), title = el('input', { value: workspace?.title || '' }), description = el('textarea', { rows: 3 });
  const cancel = button('取消当前操作', () => request('connections.cancel').catch(onError), '', { disabled: true });
  const content = el('div', { className: 'stack' }, button('账户与服务配置…', account), items, status, more, cancel);
  if (workspace) content.append(el('details', {}, el('summary', {}, '发布当前作品'), notice('发布完整 SDK 工程归档和所选 PNG 封面。请先保存工程；发布内容会提交到已配置社区。'),
    button('选择已保存作品的 PNG 封面', () => request('studio.cover').catch(onError)), field('名称', title), field('介绍', description), button('发布到社区', async () => {
      if (busy) return; setBusy(true); status.textContent = '正在导出并上传…';
      try { const result = await request('community.publish', { title: title.value, description: description.value }); status.textContent = `已发布：${result.workId}`; }
      catch (error) { status.textContent = error.message; } finally { setBusy(false); }
    }, 'primary')));
  let modal;
  if (host) {
    host.className = 'community-view';
    host.replaceChildren(el('main', { className: 'community-content' }, button([icon('back'), '返回首页'], onBack, 'text-button'),
      el('header', { className: 'row spread' }, el('h1', {}, '社区灵感')), content));
    modal = { dialog: host, close: () => {} };
  } else modal = showDialog('社区', content);
  modal.dialog.addEventListener('cavo-close-request', event => { if (busy) { event.preventDefault(); request('connections.cancel').catch(onError); } });
  const dispose = () => {
    sourceVersion++;
    observer?.disconnect();
    covers.clear();
    queue.length = 0;
  };
  modal.dialog.addEventListener('close', dispose);
  const resetList = () => {
    dispose();
    offset = 0;
    listing = false;
    items.replaceChildren();
    more.hidden = !communityMcp;
    more.textContent = '加载作品';
    if (communityMcp) void load();
    else status.textContent = '请配置社区服务。';
  };
  resetList();
  return { ...modal, dispose, updateCommunity: endpoint => {
    if (endpoint === communityMcp) return;
    communityMcp = endpoint;
    resetList();
  } };
}
