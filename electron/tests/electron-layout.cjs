'use strict';
const { BrowserWindow } = require('electron');
const { readFile } = require('node:fs/promises');
const { resolve } = require('node:path');

// Read-only DOM comparison at identical viewport/theme. No screenshots or visible windows.
module.exports = async function layoutCheck(window) {
  const html = await readFile(resolve(__dirname, '../../docs/design/ui/prototype-v2.html'), 'utf8');
  const source = /<template id="cavo-product-source">([\s\S]*?)<\/template>/.exec(html)[1].replace(/<script\b[^>]*>[\s\S]*?<\/script>/gi, '');
  const reference = new BrowserWindow({ width: 1440, height: 900, show: false, webPreferences: { sandbox: true, contextIsolation: true, nodeIntegration: false, offscreen: true } });
  try {
    await reference.loadURL('data:text/html;charset=utf-8,' + encodeURIComponent('<!doctype html><meta charset="utf-8"><style>html,body{margin:0;height:100%;color-scheme:light}</style>' + source));
    await reference.webContents.executeJavaScript(`(() => {
      const $ = s => document.querySelector(s), pane = document.createElement('div'); pane.className = 'cv-main-pane';
      $('.cv-app').insertBefore(pane, $('#cv-home'));
      ['#cv-home','#cv-community-page','#cv-recents-page','#cv-workspace'].forEach(s => pane.append($(s)));
      $('#cv-assistant-content').append($('#cv-ai'));
      $('#cv-home').hidden = false; $('#cv-workspace').hidden = true;
      const root = $('#cavo-design'); root.style.setProperty('--cv-blue','#4e57bd'); root.style.setProperty('--cv-brand','#6c8cff'); root.style.setProperty('--cv-blue-soft','#eff0ff');
      root.style.setProperty('--cv-action-fill','linear-gradient(90deg,#6c8cff,#b18cff)'); root.style.setProperty('--cv-button-ink','#141827');
    })()`);
    const metrics = await reference.webContents.executeJavaScript(`(${referenceMetrics})()`);
    const results = [];
    for (const dark of [false, true]) for (const [width, height] of [[1440,900], [1536,864], [1144,700]]) {
      window.setContentSize(width, height); reference.setContentSize(width, height);
      await reference.webContents.executeJavaScript(`document.documentElement.style.colorScheme=document.body.style.colorScheme='${dark ? 'dark' : 'light'}'`);
      const expected = await reference.webContents.executeJavaScript(`(${referenceMetrics})()`);
      results.push(await window.webContents.executeJavaScript(`(${productionLayout})(${JSON.stringify(expected)},${width},${height},${dark})`));
    }
    await window.webContents.executeJavaScript(`(async()=>{document.querySelector('.rail [aria-label="设置"]').click(); [...document.querySelectorAll('.settings-mode button')].find(b=>b.textContent==='Light').click(); while(document.documentElement.dataset.mode!=='light')await new Promise(r=>setTimeout(r,20));document.querySelector('[aria-label="关闭设置"]').click();})()`);
    window.setContentSize(1440,900);
    return { prototypeReference: metrics, layouts: results };
  } finally { reference.destroy(); }
};
function referenceMetrics() {
  const measure = selector => { const n = document.querySelector(selector), c = getComputedStyle(n), r = n.getBoundingClientRect(); return { x:r.x,y:r.y,width:r.width,height:r.height,font:c.fontFamily,size:c.fontSize,weight:c.fontWeight,radius:c.borderRadius,padding:c.padding,color:c.color,background:c.backgroundColor }; };
  const home = { head:measure('.cv-head'), homeRail:measure('.cv-home-rail'), greeting:measure('.cv-greeting'), question:measure('.cv-home-question'), prompt:measure('.cv-home-chat'), template:measure('.cv-template'), root:measure('#cavo-design') };
  const $=s=>document.querySelector(s), shell=$('.cv-app'); shell.style.transition='none';
  $('#cv-home').hidden=true; $('#cv-workspace').hidden=false; $('#cv-flyout').hidden=false; $('#cv-assistant').hidden=false;
  shell.classList.add('cv-assistant-open'); shell.style.setProperty('--cv-assistant-width',`${Math.max(280,Math.min(320,innerWidth-864))}px`);
  $('#cv-workspace').classList.remove('cv-secondary-closed');
  home.workbench={rail:measure('.cv-rail'),left:measure('#cv-flyout'),canvas:measure('.cv-canvas'),inspector:measure('.cv-inspector'),inspectorHeader:measure('.cv-inspector .cv-inspector-tabs'),chat:measure('.cv-assistant'),chatHeader:measure('.cv-assistant-head')};
  $('#cv-home').hidden=false; $('#cv-workspace').hidden=true; $('#cv-assistant').hidden=true; shell.classList.remove('cv-assistant-open');
  return home;
}
async function productionLayout(expected, width, height, dark) {
  let phase = 'home';
  const wait = async predicate => { const until=Date.now()+10000; while(Date.now()<until){ if(await predicate()) return; await new Promise(r=>setTimeout(r,20)); } throw new Error('layout '+phase+' timeout: '+document.body.textContent.slice(-1500)); };
  const check = (condition,message) => { if(!condition) throw new Error(`UI ${width}×${height}: ${message}`); };
  const rect = n => n.getBoundingClientRect();
  const css = n => getComputedStyle(n);
  const aria = label => document.querySelector(`[aria-label="${label}"]`);
  const { nativeRequest:call } = await import('cavo://desktop/bridge.mjs');
  const goHome=async()=>{ const old=document.querySelector('.home'); aria('首页').click(); await wait(()=>document.querySelector('.home') && document.querySelector('.home')!==old); };
  await goHome();
  document.querySelector('.rail [aria-label="设置"]').click(); [...document.querySelectorAll('.settings-mode button')].find(b=>b.textContent===(dark?'Dark':'Light')).click(); await wait(()=>document.documentElement.dataset.mode===(dark?'dark':'light')); aria('关闭设置').click();
  const home=document.querySelector('.home'), prompt=document.querySelector('.home-prompt'), greeting=document.querySelector('.greeting');
  check(rect(document.querySelector('.topbar')).height===expected.head.height,'topbar height differs from v2');
  check(rect(document.querySelector('.rail')).width===expected.homeRail.width,'rail width differs from v2');
  check(css(document.querySelector('.topbar')).backgroundColor===expected.head.background && css(document.querySelector('.topbar')).color===expected.head.color,'theme neutral colors differ from v2 '+JSON.stringify({dark, actual:[css(document.querySelector('.topbar')).backgroundColor,css(document.querySelector('.topbar')).color],expected:[expected.head.background,expected.head.color]}));
  check(css(greeting).fontSize===expected.greeting.size && css(greeting).fontWeight===expected.greeting.weight,'greeting type differs from v2');
  check(css(greeting).fontFamily===expected.greeting.font,'greeting font differs from v2');
  check(css(document.querySelector('.home-question')).fontSize===expected.question.size,'question type differs from v2');
  check(Math.abs(rect(prompt).width-expected.prompt.width)<2 && Math.abs(rect(prompt).height-expected.prompt.height)<2,'input card differs from v2: '+JSON.stringify({actual:rect(prompt).toJSON(),expected:expected.prompt}));
  check(Math.abs(rect(prompt).x+rect(prompt).width/2-(rect(document.querySelector('.home-content')).x+document.querySelector('.home-content').clientWidth/2))<1,'home input not centered within scrollable content');
  check(Math.abs(rect(prompt).y-expected.prompt.y)<1,'home vertical composition differs from v2');
  check(css(prompt).borderRadius===expected.prompt.radius,'input radius differs from v2');
  const template=document.querySelector('.template-card');
  check(Math.abs(rect(template).width/rect(template).height-5/7)<.01,'template ratio');
  check(document.querySelector('.template-art img')?.complete,'shared example cover absent');
  check(css(document.querySelector('.brand')).color!==css(document.querySelector('.brand>span')).color,'entire brand accented');
  check(css(document.querySelector('.greeting-3')).color==='rgb(108, 140, 255)','laser brand token');
  check(home.scrollWidth<=home.clientWidth+1,'home horizontal overflow');
  aria('AI 助手').click(); check(!document.querySelector('.chat-host').hidden,'global home Chat missing');
  aria('AI 对话输入').value='全局草稿'; aria('收起 AI 助手').click(); aria('AI 助手').click(); check(aria('AI 对话输入').value==='全局草稿','global draft lost');
  aria('收起 AI 助手').click();
  aria('设置').click(); const settings=document.querySelector('.settings-popover'); check(rect(settings).width===218,'settings not lightweight panel');
  check(aria('浅色主题').options.length===13 && aria('深色主题').options.length===13,'13 themes lost'); aria('关闭设置').click();
  phase='new workspace'; document.querySelector('.home-top-actions button').click(); await wait(()=>document.querySelector('.workspace'));
  aria('AI 助手').click(); aria('图形').click();
  const panel=document.querySelector('.creation-panel'), chat=document.querySelector('.chat-host'), inspector=document.querySelector('.inspector'), viewport=document.querySelector('.viewport-wrap');
  check(!panel.hidden && !chat.hidden,'left and right panels do not coexist');
  for (const [name,node] of [['left',panel],['canvas',viewport],['inspector',inspector],['chat',chat]]) {
    const r=rect(node), reference=expected.workbench[name];
    check(Math.abs(r.x-reference.x)<1 && Math.abs(r.width-reference.width)<1 && Math.abs(r.y-reference.y)<1 && Math.abs(r.height-reference.height)<1,'workbench '+name+' differs from v2: '+JSON.stringify({actual:r.toJSON(),reference}));
  }
  check(rect(panel).width===244 && rect(inspector).width===236,'workbench column widths');
  check(rect(panel).x===64 && rect(viewport).x===308,'secondary panel overlays canvas');
  check(rect(viewport).width>=320,'canvas minimum');
  check(Math.abs(rect(viewport).right-rect(inspector).left)<1 && Math.abs(rect(inspector).right-rect(chat).left)<1,'columns overlap');
  check(rect(chat).right<=innerWidth+1 && document.querySelector('.body').scrollWidth<=innerWidth+1,'workspace overflow');
  check(rect(inspector).y===44 && rect(chat).y===44 && rect(chat).bottom===innerHeight,'panels not top/bottom aligned');
  check(rect(inspector.querySelector('.panel-header')).height===44 && rect(chat.querySelector('.panel-header')).height===44,'headers not aligned');
  const divider=aria('调整助手宽度'), before=rect(chat).width;
  divider.dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowLeft',bubbles:true}));
  check(Number(divider.getAttribute('aria-valuenow'))===rect(chat).width,'divider aria not actual width');
  check(rect(viewport).width>=320,'divider overflow');
  check(localStorage.getItem('cavo-assistant-width')!==null,'width not saved');
  divider.dispatchEvent(new MouseEvent('dblclick',{bubbles:true}));
  check(rect(chat).width===Math.min(320,Number(divider.getAttribute('aria-valuemax'))),'divider reset');
  aria('关闭图形面板').click(); check(panel.hidden && !chat.hidden,'left close closes Chat');
  aria('图形').click(); aria('收起 AI 助手').click(); check(!panel.hidden && chat.hidden,'Chat close closes left'); aria('AI 助手').click();
  aria('添加文字 · T').dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowRight',bubbles:true}));
  check(document.activeElement.getAttribute('role')==='menuitem','keyboard tool menu');
  document.activeElement.dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',bubbles:true})); check(!document.querySelector('.tool-popup'),'tool menu escape');
  document.querySelector('.inspector-tab:nth-child(2)').click(); check(document.querySelector('.photo-controls') && !document.querySelector('.photo-controls').open,'camera not collapsed in Process');
  document.querySelector('.inspector-tab').click(); check(!document.querySelector('.inspector .photo-controls'),'camera in Edit');
  // Switching projects preserves independent panel open state and draft.
  const first=(await call('app.bootstrap')).workspace;
  aria('AI 对话输入').value='工程 A 草稿';
  await call('studio.new'); await wait(()=>document.querySelector('.chat-host').hidden);
  const second=(await call('app.bootstrap')).workspace;
  document.querySelector(`[data-project-id="${first.id}"]>button`).click();
  await wait(()=>!document.querySelector('.chat-host').hidden && aria('AI 对话输入').value==='工程 A 草稿');
  document.querySelector(`[data-project-id="${second.id}"]>button`).click(); await wait(()=>document.querySelector('.chat-host').hidden);
  document.querySelector(`[data-project-id="${first.id}"]>button`).click(); await wait(()=>!document.querySelector('.chat-host').hidden);
  const { markdown }=await import('cavo://desktop/dom.mjs');
  const md=document.createElement('div'); md.append(markdown('# 标题\n\n- 一\n- 二\n\n> 引用\n\n| A | B |\n| --- | --- |\n| <script> | C |\n\n```js\n<img onerror="x">\n```'));
  check(md.querySelector('h1') && md.querySelectorAll('li').length===2 && md.querySelector('blockquote') && md.querySelector('table'),'semantic markdown');
  check(!md.querySelector('script,img'),'markdown HTML injection');
  // Real SDK text, then the production double-click handler opens the in-canvas editor.
  let current=(await call('app.bootstrap')).workspace;
  const text=await call('artwork.text',{workspaceId:current.id,epoch:current.epoch,expectedRevision:current.revision,text:'UI 文字'});
  phase='text inspector'; await wait(()=>document.querySelector('.panel-content textarea'));
  const beforeBorder=(await call('app.bootstrap')).workspace;
  document.querySelectorAll('.art-section')[1].querySelector('.art-grid button').click();
  phase='SDK border'; await wait(async()=>{const s=(await call('app.bootstrap')).workspace;return s.revision>beforeBorder.revision && s.scene.objects.some(o=>o.border);});
  // Exercise the same rail entry; double click shares this overlay implementation.
  aria('添加文字 · T').click(); document.querySelector('.tool-popup button').click();
  check(document.querySelector('.inline-text-editor') && !document.querySelector('dialog'),'text uses modal');
  aria('取消文字编辑').click(); aria('关闭图形面板').click();
  await goHome();
  const box=[...document.querySelectorAll('.work-card')].find(n=>n.textContent.includes('活动盖收纳盒')); check(box,'box example'); phase='box 3D'; box.click();
  await wait(()=>aria('三维画布') && !aria('三维画布').hidden); await wait(()=>aria('三维画布').dataset.renderState === 'ready'); check(['webgpu','webgl2'].includes(aria('三维画布').dataset.renderBackend),'three production backend');
  await goHome();
  return { viewport:[width,height], dark, homeReference:true, panelsCoexist:true, independentClose:true, resizeKeyboardPersist:true, projectChatState:true, settings:true, markdownSafe:true, inlineText:true, sdkBorder:true, real3d:true };
}
