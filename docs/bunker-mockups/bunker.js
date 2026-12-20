'use strict'

// Offline design study. Only the view and example data in this tab change.
const $ = selector => document.querySelector(selector)
const $$ = selector => Array.from(document.querySelectorAll(selector))
const app = $('#app')
const overlay = $('#overlay')
const query = new URLSearchParams(location.protocol==='blob:' && location.hash.startsWith('#preview=') ? location.hash.slice(9) : location.search)
const calmMode=matchMedia('(prefers-reduced-motion: reduce)')
let motion=query.get('motion')==='off'?'off':'on'
function syncMotion(){
  document.documentElement.dataset.motion=calmMode.matches?'off':motion
}
syncMotion()
calmMode.addEventListener('change',syncMotion)
// Only light, dust and the line grid move behind the interface.
const atmosphere=document.createElement('div')
atmosphere.className='atmosphere'
atmosphere.setAttribute('aria-hidden','true')
atmosphere.innerHTML=`<svg viewBox="0 0 1440 900" preserveAspectRatio="xMidYMid slice">
  ${[0,1,2].map(group=>`<g class="dust dust-${group}">${Array.from({length:18},(_,i)=>{
    const n=i*3+group+1
    const x=(n*1381+Math.sin(n*8)*158+2000)%1500-30
    const y=(n*203+Math.cos(n*6)*96+1200)%1000-50
    return `<path d="M-1 0 0 -1 1 0 0 1Z" transform="translate(${x.toFixed(2)} ${y.toFixed(2)}) scale(${n%4===0?2.05:1.17})" opacity="${.28+n%6*.09}"/>`
  }).join('')}</g>`).join('')}
</svg>`
document.body.prepend(atmosphere)
const states = {
  ready:'Ready', setup:'First launch', importing:'Importing', empty:'No save',
  playing:'In game', update:'Update available'
}
let layout = ['b','c'].includes(query.get('layout')) ? query.get('layout') : 'a'
let theme = ['system','light','dark'].includes(query.get('theme')) ? query.get('theme') : (layout === 'a' ? 'light' : 'dark')
let mode = Object.hasOwn(states, query.get('state')) ? query.get('state') : 'ready'
const touchLayout=['android','ios'].includes(query.get('os'))
if(touchLayout){if(layout!=='c')layout='a';document.documentElement.classList.add('touch')}
let linux = query.get('os') === 'linux'
let page = 'home', historyStack = [], tab = 'pods'
let auto = touchLayout, updates = true, install = false, remote = '', port = linux ? 8080 : 38080
let settings = {}, savedSettings = {}, timeout
const playing = () => mode === 'playing'
const busy = () => mode === 'importing'
const ready = () => (mode !== 'setup' || !!remote) && !busy()
const hasSave = () => ready() && mode !== 'empty' && mode !== 'setup'
const os = () => touchLayout?(query.get('os')==='ios'?'iOS':'Android'):linux ? 'Linux' : 'Windows'
const disabled = yes => yes ? ' disabled' : ''
const escapeHtml = text => String(text).replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;').replaceAll('"','&quot;')
const twoDigits = number => String(number).padStart(2, '0')
const emblem = '<svg class="emblem" aria-hidden="true"><use href="#emblem"/></svg>'
const paths = {
  play:'M6 4v16l14-8Z', arrow:'m9 5 7 7-7 7', back:'M20 12H4m7-7-7 7 7 7',
  close:'m5 5 14 14m0-14L5 19', search:'M17 10a7 7 0 1 1-14 0 7 7 0 0 1 14 0Zm-2 5 6 6',
  sun:'M17 12a5 5 0 1 1-10 0 5 5 0 0 1 10 0ZM12 1v3m0 16v3M1 12h3m16 0h3M4 4l2 2m12 12 2 2M4 20l2-2M18 6l2-2',
  moon:'M21 14A9.2 9.2 0 0 1 10 3 9.2 9.2 0 1 0 21 14Z',
  gamepad:'M6 6h12q2 0 3 5l1 6q0 4-4 1l-3-3H9l-3 3q-4 3-4-1l1-6q1-5 3-5ZM5 11h5m-2.5-2.5v5M15 11h1m1-2h1',
  language:'M2 5h12M8 1v4M5 8q1 4 7 8M12 5q-1 8-10 13M12 22l5-13 5 13m-8-4h6',
  display:'M2 4h20v13H2ZM12 17v4m-5 0h10',
  options:'M2 7h4m5 0h11M2 17h11m5 0h4M6 5h5v4H6Zm7 10h5v4h-5Z',
  pods:'M3 3h7v7H3Zm11 0h7v7h-7ZM3 14h7v7H3Zm11 0h7v7h-7Z',
  archive:'M2 4h20v4H2Zm2 4v12h16V8M9 12h6',
  files:'M2 5h7l2 2h11v13H2Zm0 5h20',
  server:'M2 4h20v6H2Zm0 10h20v6H2ZM5 7h2m-2 10h2',
  save:'M4 3h13l4 4v14H4Zm4 0v6h8V3M8 21v-8h9v8',
  book:'M12 6C8 3 5 4 2 4v15c3 0 6-1 10 2 4-3 7-2 10-2V4c-3 0-6-1-10 2v15',
  deck:'m12 2 10 5-10 5L2 7Zm-10 10 10 5 10-5M2 17l10 5 10-5',
  clock:'M21 12a9 9 0 1 1-18 0 9 9 0 0 1 18 0ZM12 6v6l4 2',
  check:'m4 12 5 5L20 6', cross:'M3 12h18M12 3v18',
  person:'M16 7a4 4 0 1 1-8 0 4 4 0 1 1 8 0ZM4 21a8 8 0 0 1 16 0Z',
  music:'M9 17V5l11-2v12M9 17a3 3 0 1 1-6 0 3 3 0 1 1 6 0Zm11-2a3 3 0 1 1-6 0 3 3 0 1 1 6 0Z',
  photo:'M3 4h18v16H3Zm0 13 6-6 5 5 3-3 4 4M16 8h1',
  film:'M2 4h20v16H2Zm4 0v16M18 4v16M2 9h4m12 0h4M2 15h4m12 0h4',
  calendar:'M3 5h18v16H3Zm4-3v6m10-6v6M3 10h18M7 14h2m2 0h2m2 0h2M7 17h2m2 0h2',
  preview:'M2 4h20v16H2ZM2 9h20M10 9v11'
}
function icon(name) {
  return `<svg class="icon" aria-hidden="true" viewBox="0 0 24 24"><path d="${paths[name]}"/></svg>`
}
function button(action, label, cls = '', off = false) {
  return `<button type="button" class="${cls}" data-do="${action}"${disabled(off)}>${label}</button>`
}
function info(action,label) {
  return `<button type="button" class="info" aria-label="About ${label}" data-do="${action}">i</button>`
}
const next = icon('arrow')
const heading = text => `<h2 class="label">${text}</h2>`
const link = (id,label,off) => button(id,label,'link',off)
  // C reuses the real launch actions. The comparison can also show the
  // previous four-readout strip and a version with direct profile shortcuts.
  const overviewReady=()=>page==='home'&&layout==='c'&&hasSave()&&(!touchLayout||!remote||playing())
  const presentation=()=>query.get('system')||'header'
  function systemTrigger(){
    if(!overviewReady()||presentation()==='bar')return ''
    return `<button type="button" class="system-trigger" data-do="system-panel" aria-label="System" aria-haspopup="dialog" aria-controls="overlay">
      <i class="dot ok"></i><span>System</span>${icon('arrow')}</button>`
  }
  function systemControls(){
    const live=!!remote
    return [
      ['files','Game files',live?'On server':playing()?'In use':'Ready',playing()||live?'Details':'Change',playing()||live?'fileInfo':'files','fileInfo'],
      ['server','Lunar Tear',playing()?'Running':'Standing by','Modify','server',''],
      ['save','Save',live?'On server':'game.db · 4.7 MB','Backups','tool-backups','saveInfo'],
      ['archive','Archive','Ready','Open','archive','']
    ].filter(([key])=>!touchLayout||!live||key==='server'||key==='save')
  }
  function systemPanel(){
    const rows=systemControls().map(([key,name,status,verb,id,help])=>{
      const extra=help&&id!==help?info(help,name):''
      return `<div class="sys-line"><div class="sys-name">${icon(key)}<div><b>${name}</b>
        <small>${key!=='save'?`<i class="dot ${key!=='server'||playing()?'ok':''}"></i>`:''}${status}</small></div></div>
        ${extra}${button(id,verb+next,'sys-act')}</div>`
    }).join('')
    const host=remote||'This device'
    dialog('System',`<div class="sys-card"><div class="sys-place">${icon('server')}<span>${escapeHtml(host)}</span><small>${os()}</small></div>${rows}</div>`)
    const trigger=$('.system-trigger')
    if(trigger){
      const r=trigger.getBoundingClientRect()
      const inset=Math.max(14,Math.min(innerWidth-overlay.offsetWidth-14,Math.round(r.right-overlay.offsetWidth*.77)))
      overlay.style.setProperty('--sys-from-left',inset+'px')
      overlay.style.setProperty('--sys-below',Math.ceil($('header').getBoundingClientRect().bottom+9)+'px')
    }
    if(!insideViewer||studyReady)overlay.querySelector('.sys-act')?.focus({preventScroll:true})
  }
  function profileShortcuts(){
    if(presentation()!=='quick')return ''
    // Archive already has a dedicated button alongside Pod Programs.
    const links=systemControls().filter(([key])=>key!=='archive').map(([key,label,status,verb,id])=>{
      const short={files:'Files',server:'Server',save:'Save'}[key]
      const title=label+' · '+status+' · '+verb
      return `<button type="button" data-do="${id}" aria-label="${title}" title="${title}">${icon(key)}<span>${short}</span></button>`
    })
    return `<div class="ov-direct" role="group" aria-label="System shortcuts">${links.join('')}</div>`
  }
function navHeader() {
  if(touchLayout)return touchHeader()
  const home = page === 'home'
  const title = pageTitle(page)
  const brand = layout === 'a'
    ? '<b class="wordmark">re<span>[in]</span>comp</b>'
    : `<span class="mini-logo">${emblem}</span><b class="name">Bunker</b>`
  return `<header>
    ${home ? `<div class="brand">${brand}<small>${layout === 'a' ? 'v0.7.3' : 're[in]comp'}</small></div>`
      : button('back',`${icon('back')}<span>${pageTitle(historyStack.at(-1))}</span>`,'back')
        + `<span class="slash"></span><h1>${title}</h1>`}
    <div class="actions">
    ${systemTrigger()}
    ${tool(page)?'<button class="utility related" data-do="related" aria-label="Archive">'+icon('book')+'<span>Archive</span></button>':''}
    ${tool(page) ? '<button class="utility programs" data-do="switcher" aria-label="All programs">'+icon('pods')+'<span>Programs</span></button>' : page !== 'display' ? '<button class="utility" data-do="display" aria-label="Display"'+disabled(!ready())+'>'+icon('display')+'<span>Display</span></button>' : ''}
    ${page !== 'options' ? '<button class="utility" data-do="options" aria-label="Options">'+icon('options')+'<span>Options</span></button>' : ''}
    <button class="theme" data-do="theme" aria-label="Switch theme" title="Switch theme">${icon(dark() ? 'sun' : 'moon')}</button>
    </div>
  </header>`
}
function footer() {
  if(touchLayout)return ''
  return `<footer>
    ${button('preview',`${icon('preview')}<span>Preview</span> <kbd>F2</kbd>`,'preview')}
    <div class="switch" role="group" aria-label="Preview layout">
      ${['a','b','c'].map(l=>`<button data-do="layout-${l}" aria-pressed="${l === layout}" title="${{a:'Launcher',b:'Workbench',c:'Overview'}[l]}">${l.toUpperCase()}</button>`).join('')}
    </div>
    ${tool(page) ? '<div class="stepper"><button data-do="prevPod" aria-label="Previous program">'+icon('back')+'</button><span>'+twoDigits(allTools.indexOf(tool(page))+1)+' / 17</span><button data-do="nextPod" aria-label="Next program">'+next+'</button></div>' : '<span class="version">Bunker 1.17.3 &nbsp; / &nbsp; '+os()+'</span>'}
    ${tool(page) ? button('views','Sub-tabs'+icon('arrow'),'view-picker') : ''}
    <span class="motto">${page !== 'home' ? '<kbd>Esc</kbd> &nbsp; Back' : 'Glory to mankind <i></i>'}</span>
  </footer>`
}
function deploy() {
  const label = playing() ? 'Back to the game' : busy() ? 'Importing · 36%' : !ready() ? 'Choose game files' : 'Deploy'
  return button(!ready() ? 'files' : 'deploy',
    `${icon(ready() ? 'play' : 'files')}<span>${label}</span><kbd>${playing() ? 'Ctrl+B' : 'Enter'}</kbd>`,
    'deploy strong'+ (mode === 'ready' || mode === 'empty' || mode === 'update' ? '' : ' long'), busy())
}
function status() {
  const entries = [
    ['files','Game files',busy() ? 'Importing' : remote ? 'On server' : ready() ? 'Ready' : 'No files',!playing() && !busy() && !remote ? link('files',ready() ? 'Change' : 'Choose') : '',ready(),'fileInfo'],
    ['server','Lunar Tear',playing() ? 'Running' : ready() ? 'Standing by' : 'Waiting for files',link('server','Modify'),playing()],
    ['save','Save',remote ? 'On server' : hasSave() ? 'game.db · 4.7 MB' : 'None yet','','','saveInfo'],
    ['archive','Archive',hasSave() ? 'Ready' : 'Not built','',hasSave()]
  ]
  return `<section class="status" aria-label="System">${entries.map(([id,label,value,action,good,help])=>
    `<div class="stat">${icon(id)}<div class="metric"><div class="key">${label}${help ? info(help,label) : ''}</div>
    <div class="value">${id === 'save' ? '' : `<i class="dot ${good ? 'ok' : ''}"></i>`}${value}</div></div>${action}</div>`).join('')}</section>`
}
function seal() {
  return `<div class="seal" aria-hidden="true">
    <div class="axis"></div><div class="axis vertical"></div>
    <div class="orbit"><div class="ticks"></div><div class="dial"></div><div class="dots"></div>
      <div class="cardinals"><i></i><i></i><i></i><i></i></div>
      <div class="satellite"></div><div class="satellite second"></div>
    </div>
    <div class="plate">${emblem}</div>
  </div>`
}
function notice() {
  if(touchLayout&&mode==='update')return '<aside class="banner"><span>Bunker update</span>'+link('notes','What’s new')+button('install','Update','strong')+link('later','Later')+link('skip','Skip')+'</aside>'
  if (mode === 'update') return `<aside class="banner"><span>re[in]comp update available</span>${link('notes','What’s new')}${button('install','Update and restart','strong')}${link('later','Later')}${link('skip','Skip')}</aside>`
  if (busy()) return '<aside class="banner">Keep Bunker open until the import finishes.<progress max="100" value="36"></progress>36%</aside>'
  return ''
}
function launcher() {
  if(touchLayout)return touchLauncher()
  return `<main class="launcher">
    <div class="menu">
      <div class="eyebrow">Lunar Tear <i></i> ${remote ? escapeHtml(remote) : '127.0.0.1'}</div>
      <h1>Bunker</h1>
      <div class="picks">${deploy()}
      <div class="pod-pick">${button('pods',`${icon('pods')}Pod Programs${next}`,'pick',!ready())}${info('podInfo','Pod Programs')}</div>
      ${button('archive',`${icon('archive')}Archive${next}`,'pick',!ready())}</div>
    </div>
    <div class="graphic">${seal()}</div>
  </main>${status()}`
}

// The 17 destinations and the save requirement come from Bunker's index.html.
const groups = [
  ['System', [
    ['display','Display','Frame rate & resolution'],
    ['controller','Controller','Buttons guide & settings'],
    ['language','Language','Play in another language'],
    ['mods','Mods','Comfort changes & free camera'],
    ['backups','Save data','Back up & restore']
  ]],
  ['Progress', [
    ['patcher','Content patcher','Banners & calendar'],
    ['gacha','Summon rates','★4 & featured odds'],
    ['users','Players','Profile & inventory',true],
    ['gift','Gift','Send yourself anything',true],
    ['story','Story Jump','Skip ahead to a chapter',true],
    ['missions','Missions','Complete or reset',true]
  ]],
  ['Inventory', [
    ['decks','Deck Builder','Arena & Subjugation',true],
    ['items','Items','Gems, gold & materials',true],
    ['costumes','Costumes','Costumes & karma',true],
    ['weapons','Weapons','Weapons & evolutions',true],
    ['upgrades','Upgrades','Characters & equipment',true],
    ['memoirs','Memoirs','Sets & stats',true]
  ]]
]
const allTools = groups.flatMap(g=>g[1])
const tool = id => allTools.find(entry=>entry[0] === id)
const pageTitle = id => tool(id)?.[1] || ({pods:'Pod Programs',archive:'Archive',options:'Options'})[id] || 'Bunker'
const available = id => ready() && tool(id) && (!tool(id)[3] || hasSave())
function switchTool(id,profile) {
  editors.setProfile(profile)
  if (!available(id)) return
  overlay.close()
  if(!tool(page)) return navigate(id)
  page = id
  settings = {...savedSettings}
  render()
}
const sections = [
  ['Story','book','Chapters, scenes & library'],['Characters','person','Costumes, voices & 3D viewer'],
  ['Records','deck','Reports, memoirs & debris'],['Movies','film','Story & event movies'],
  ['Gallery','photo','Photos & artwork'],['Music','music','Soundtrack & track locations'],
  ['Schedule','calendar','Events, summons & shops']
]
function search(archive = false) {
  const what = archive ? 'Search story lines and records' : 'Find a program'
  return `<label class="search">${icon('search')}<input type="search" id="filter" autocomplete="off" placeholder="${what}" aria-label="${what}"><kbd>/</kbd></label>`
}
function routeMark(route){
  const glyph={display:'display',controller:'gamepad',mods:'options',language:'language',backups:'save',patcher:'calendar'}
  const token={gacha:'Premium Summon Ticket x10',users:'Guardian Traveler',gift:'Free gems',story:'Will',missions:'Arena Coin',decks:'Festive Witch',items:'Gold',costumes:'Abstract Hunter',weapons:'Phoenix Dagger',upgrades:'Karma Stone',memoirs:'Solemnity'}
  return `<span class="route-mark">${glyph[route]?icon(glyph[route]):visual.image(token[route])}</span>`
}
function frameBudget(){
  const fps=parseInt(settings.fps||(touchLayout?'30':'144'),10)
  if(!fps)return '<div class="budget">Frame time follows the display refresh rate.</div>'
  const ms=1000/fps
  return `<div class="budget">Target frame time<b>${ms.toFixed(2)} ms</b></div>${visual.segments(ms,1000/30,40,2)}`
}
function backupWeek(count){
  const days=Array.from({length:7},(_,i)=>{
    const n=6+i,day=twoDigits(n)
    const total=backups.slice(0,count).filter(date=>date.startsWith(day+' Dec')||n===12&&date.startsWith('Today')).length
    return `<div class="${total?'filed':''}">${n===12?'Today':day+' Dec'}<b>${total?visual.dot(0)+' '+total:'–'}</b></div>`
  })
  return `<div class="backup-week" aria-label="Backups per day">${days.join('')}</div>`
}
function displayMeter(key,value){
  const cap=key==='fps'?165:2160
  const n=key==='resolution'&&value==='1600 × 900'?900:parseInt(value||'0',10)
  if(!n)return ''
  return visual.segments(n,cap,15,key==='fps'?2:0)
}
function programs() {
  return `<div class="catalog">
    ${groups.map(([title,items])=>`<section>${heading(title)}
      ${items.map(([route,name,sub,save])=>{
        const locked = save && !hasSave()
        return `<button class="entry" data-do="tool-${route}" ${disabled(locked || !ready())} title="${sub}">
          ${routeMark(route)}<span><b>${name}</b><small>${locked && ready() ? 'Needs a save' : sub}</small></span>${next}</button>`
      }).join('')}</section>`).join('')}
    <p id="noMatch" hidden>No matching programs</p>
  </div>`
}
function gameWarning() {
  if(!ready()) return '<p class="note">Programs open when the game files are ready.</p>'
  if(!hasSave()) return '<p class="note">No save yet. Import a backup or Deploy and play once to unlock the editors.</p>'
  return playing() ? '<p class="note">Game running. Editing your save returns you to the title screen.</p>' : ''
}
function programPage() {
  return `<main class="directory"><div class="line">${gameWarning() || '<div class="caption">Save editors back up your data before each change.</div>'}${search()}</div>
    ${programs()}</main>`
}
function desk() {
  const pods = tab === 'pods'
  return `<main class="desk">
    <aside class="machine">
      <div class="eyebrow">Lunar Tear <i></i> ${remote ? escapeHtml(remote) : '127.0.0.1'}</div>
      ${deploy()}${status()}
    </aside>
    <section class="library">
      <div class="line"><div class="tabs">
        ${button('tab-pods','Pod Programs',pods ? 'active' : '')}
        ${button('tab-archive','Archive',pods ? '' : 'active')}
      </div>${search(!pods)}</div>
      ${pods ? gameWarning()+programs() : `<div class="shortcuts">${sections.map(([label,id,detail])=>button('section-'+label,`${icon(id)}<span><b>${label}</b><small>${detail}</small></span>${next}`,'entry',!ready())).join('')}</div><div id="hits" hidden></div>`}
    </section>
  </main>`
}

let pad = 'xbox', topic = 'Basics', selected = 0
const bindings = {
  Basics:[
    ['launcher','Open Bunker','View','Options','Ctrl+B'],
    ['stick','Move','Left stick','Left stick','WASD / Arrows'],
    ['aim','Aim cursor','Right stick','Right stick','Mouse'],
    ['a','Tap or confirm','A','Cross','Click / Enter'],
    ['b','Back','B','Circle','Esc'],
    ['y','Skip','Y','Triangle','Space']
  ],
  Field:[
    ['menu','Game menu','Menu','Create','M'],
    ['x','Toggle auto-run','X','Square','R'],
    ['stick','Toggle walk','Left stick press','L3','Tab'],
    ['a','Examine or talk','A','Cross','Enter']
  ],
  Menus:[
    ['lb','Previous tab','LB','L1','Q'],
    ['rb','Next tab','RB','R1','E'],
    ['stick','Scroll','Left stick','Left stick','Page Up / Down'],
    ['menu','Game menu','Menu','Create','M']
  ],
  Battle:[
    ['lb rb','Select ally','LB / RB','L1 / R1','Q / E'],
    ['x y','Weapon skills','X / Y','Square / Triangle','1 / 2'],
    ['rt','Character skill','RT','R2','3'],
    ['lt','Companion skills','LT','L2','4'],
    ['aim','Next target','Right stick press','R3','T'],
    ['menu','Battle menu','Menu','Create','M']
  ]
}
function controllerBindings(){
  if(topic!=='All buttons')return bindings[topic]||[]
  const ctx=settings.padContext||'Field'
  const contextual=bindings[ctx]
  const basics=bindings.Basics.filter(r=>ctx!=='Battle'||r[0]!=='y')
  const rows=[...basics,...contextual]
  if(ctx==='Battle')rows.push(['dpad','Auto battle','D-pad up','D-pad up','F'],['dpad','Battle speed','D-pad right','D-pad right','G'])
  else rows.push(['dpad',ctx==='Menus'?'Scroll list':'Move','D-pad','D-pad','Arrow keys'])
  return rows
}
function controllerPage() {
  const guide = topic !== 'Settings'
  const rows = controllerBindings()
  const all = topic === 'All buttons'
  const context = all ? select('padContext','Show controls for',['Field','Menus','Battle'],'Field') : ''
  const config = select('speed','Cursor speed',['Slow','Normal','Fast'],'Normal')
    +select('zone','Stick dead zone',['Small','Normal','Large'],'Normal')
    +['Battle and menu buttons','Walk with the left stick press','Fade the cursor ring',...(!linux&&(!touchLayout||os()==='iOS')?['DualSense touchpad']:[])]
      .map((label,i)=>select('pad'+i,label,['On','Off'])).join('')
  return `<main class="controller${all?' all-keys':''}">
    <section class="pad">
      <div class="choices">${['Xbox','PlayStation'].map(name=>button('pad-'+name.toLowerCase(),name,pad === name.toLowerCase()?'active':'')).join('')}</div>
      ${$('#'+pad).innerHTML}
      ${context}
      <p id="padTitle">${guide ? rows[selected][1] : 'Settings apply when you return to the game.'}</p>
    </section>
    <section>
      <div class="tabs">${[...Object.keys(bindings),'All buttons','Settings'].map(t=>button('topic-'+t,t,t === topic ? 'active':'')).join('')}</div>
      ${guide ? `<div class="mapping key"><span>Action</span><span>Controller</span><span>Keyboard / mouse</span></div>
        <div class="binding-rows">${rows.map(([key,label,xbox,ps,mapping],index)=>button('bind-'+index,
          `<b>${label}</b><span>${pad === 'xbox' ? xbox : ps}</span><kbd>${linux && ['Tab','Space','R'].includes(mapping) ? '—' : mapping}</kbd>`,'mapping')).join('')}</div>`
        : config + button('apply','Save','strong')}
    </section>
  </main>`
}
function lightKeys(index) {
  selected = index
  const [keys,title] = controllerBindings()[selected]
  $('#padTitle').textContent = title
  $$('.pad [data-key],.pad [data-invert]').forEach(el=>{
    el.classList.toggle('lit',keys.split(' ').includes(el.dataset.key || el.dataset.invert))
  })
  $$('button.mapping').forEach((el,i)=>el.setAttribute('aria-pressed',i === selected))
}

function select(id, label, values, fallback) {
  const selected = settings[id] ?? fallback
  const text=['fps','resolution'].includes(id)?`<span class="field-meter">${label}<span id="meter-${id}">${displayMeter(id,selected||values[0])}</span></span>`:label
  return `<label class="field">${text}<select name="${id}">${values.map(value=>
    `<option${value === selected ? ' selected' : ''}>${value}</option>`).join('')}</select></label>`
}
function hdrPanel(){
  const levels=[['hdr_peak','Peak brightness',400,400,4000,50],['hdr_paper','Paper white',160,80,400,1],['hdr_ui','UI brightness',140,80,400,1]]
  const fields=levels.map(([id,title,value,min,max,step])=>{
    const n=Number(settings[id]??value)
    return `<label class="hdr-range"><span>${title}</span><input type="range" name="${id}" aria-valuetext="${n} nits" min="${min}" max="${max}" step="${step}" value="${n}"><output>${n} nits</output></label>`
  }).join('')
  return `<div class="hdr-panel">${heading('HDR · Windows')}
    <div class="hdr-spectrum" aria-hidden="true">${Array.from({length:16},()=>'<i></i>').join('')}</div>${fields}
    <p>Enable HDR in Windows before starting. Unsupported displays or GPUs stay in SDR.</p></div>`
}
function displayPage() {
  if(touchLayout)return touchDisplay()
  const software = settings.renderer === 'Software'
  const upscale = settings.upscale && settings.upscale !== 'Off'
  const effects = ['Shadows','Reflections','Bloom']
  const hdr=!linux&&!software&&settings.hdr==='SDR to HDR'
  return `<main class="display">
    <div class="cols">
      <section>${heading('Resolution')}
        ${select('window','Window mode',['Windowed','Borderless fullscreen','Exclusive fullscreen'])}
        ${select('resolution','Resolution',['1600 × 900','540p','640p','720p','900p','1080p','1440p','2160p','Native'])}
        ${select('renderer','Renderer',['GPU','Software'])}
        ${software ? '<p>Software runs on the CPU. Expect lower frame rates. The renderer changes on the next launch.</p>' : linux ? '' :
          select('upscale','Upscaling',['Off','AMD FSR 3.1','AMD FSR 4','NVIDIA DLSS']) +
          (upscale ? select('quality','Quality',['Native AA','Quality','Balanced','Performance','Ultra Performance'],'Quality')
          + `<label class="field">Sharpening<span class="range"><input type="range" name="sharp" value="${settings.sharp ?? 20}" min="0" max="100"><output>${settings.sharp ?? 20}%</output></span></label>` : '')}
        ${!linux&&!software?select('hdr','HDR · Experimental',['Off','SDR to HDR']):''}
      </section>
      <section>${heading('Frame rate')}
        ${select('fps','Frame rate',['30 FPS','60 FPS','90 FPS','120 FPS','144 FPS','165 FPS','Screen maximum'],'144 FPS')}
        ${!linux ? select('idle','When idle',['Keep the frame rate','30 FPS']) : ''}
        ${heading('Effects')}
        ${select('textures','Textures',['Full size','Half size','Quarter size'])}
        ${linux ? '<p>Idle frame rate, shadows, reflections and bloom controls are unavailable on Linux.</p>' :
          `<div class="effects">${effects.map(name=>`<label><input type="checkbox" name="${name}"${settings[name] === false ? '' : ' checked'}>${name}</label>`).join('')}</div>`}
        <div class="frame-goal" id="budget">${frameBudget()}</div>
      </section>
      ${hdr?hdrPanel():''}
    </div>
    <div class="apply"><p>${linux ? 'Save to apply changes. A renderer change takes effect on the next launch.' : 'Window mode and resolution apply on save. Other changes take effect on the next launch.'}</p>${button('apply','Save','strong')}</div>
  </main>`
}
function option(id,label,value='',off=false) {
  return button(id,`${label}${value !== '' ? `<span>${value}</span>` : next}`,'option',off)
}
function optionsPage() {
  if(touchLayout)return touchOptions()
  const locked = playing() || busy()
  const toggle = value => value ? 'On' : 'Off'
  return `<main class="preferences">
    <div class="settings-grid">
      <section>${heading('Lunar Tear')}
        ${option('server','Modify server')}
        ${playing() ? option('check','Check Lunar Tear','',true)+option('stop','Stop Lunar Tear') : ''}
        ${option('auto','Auto deploy',toggle(auto),locked)}
        ${heading('Data')}
        ${option('master','Import master data','',locked)}
        ${option('export','Export save backup','',locked || !hasSave())}
        ${option('import','Import save backup','',locked)}
        ${locked ? '<p>Stop Lunar Tear and finish any import first.</p>' : ''}
      </section>
      <section>${heading('Appearance')}
        ${option('appearance','Theme',theme[0].toUpperCase()+theme.slice(1))}
        ${option('display','App settings','Display',!ready())}
        ${heading('Updates')}
        ${option('updates','Check for updates',toggle(updates))}
        ${option('installAuto','Install automatically',toggle(install),!updates)}
        ${option('findUpdate','Check for updates now')}
      </section>
      <section>${heading('Support')}
        ${option('log','Lunar Tear log')}${option('logs','Export logs','.zip')}
        ${option('help','Help')}${option('about','About')}
      </section>
    </div>
  </main>`
}
const originalBackups=['12 Dec 2026 · 10:04','11 Dec 2026 · 20:28','09 Dec 2026 · 17:42']
let backups=originalBackups.slice()
function savePage() {
  const count=hasSave()?backups.length:0
  const summary=`<div class="backup-summary">${visual.arc(count,count||1,{size:3,ticks:true,center:icon('save')})}
    <div><h2>${count} backup${count===1?'':'s'}</h2><span>${(count*4.7).toFixed(1)} MB · game.db</span></div></div>`
  const rows=backups.map((name,i)=>button('restore',`<span class="backup-time">${visual.dot(i===0?0:5)}${twoDigits(i+1)}</span>
    <b>${name}</b><span>${i===0?'Latest · ':''}4.7 MB</span>${next}`,'chapter',playing())).join('')
  return `<main class="backups"><div class="line">${summary}${button('backup','Create backup','strong',!hasSave())}</div>
    ${count?backupWeek(count):''}
    <p>${playing()?'Stop Lunar Tear before restoring a backup.':count?'Choose a backup to restore.':'No backups yet.'}</p>
    <div class="backup-list">${count?rows:''}</div></main>`
}
const scheme = matchMedia('(prefers-color-scheme: dark)')
const dark = () => theme === 'system' ? scheme.matches : theme === 'dark'
// Keep the reading position when returning from a lower dashboard shortcut.
let overviewScroll=0
function render() {
  const prior=app.querySelector('.overview')
  if(touchLayout&&prior)overviewScroll=prior.scrollTop
  archiveDesk.teardown()
  document.documentElement.dataset.theme = dark() ? 'dark' : 'light'
  app.className = `layout-${layout} view-${page}`
  const content = {controller:controllerPage,home:layout === 'a' ? launcher : layout === 'b' ? desk : editors.snapshot, pods:programPage, archive:archiveDesk.output,
    display:displayPage, options:optionsPage, backups:savePage}
  app.innerHTML = navHeader() + (page === 'home' ? notice() : '') + (content[page] ? content[page]() : editors.view(page)) + footer()
  if(page==='archive')archiveDesk.mount()
  syncNavigation()
  if(touchLayout){
    const dashboard=app.querySelector('.overview')
    if(dashboard)dashboard.scrollTop=overviewScroll
    watchOverview(dashboard)
    document.querySelectorAll('.sheet nav,.tabs').forEach(nav=>{
      const active=nav.querySelector('.active')
      if(active&&nav.scrollWidth>nav.clientWidth)nav.scrollLeft=active.offsetLeft-nav.offsetLeft-(nav.clientWidth-active.offsetWidth)/2
    })
  }
  if(page === 'controller' && topic !== 'Settings') lightKeys(selected)
}
function navigate(to) {
  if (to !== page) {
    historyStack.push(page)
    settings = {...savedSettings}
  }
  page = to
  render()
  window.scrollTo(0,0)
}
function back() {
  if(overlay.open) return overlay.close()
  const leavingArchive=page==='archive'
  if(leavingArchive&&archiveDesk.backStep())return
  if(touchLayout)window.scrollTo(0,0)
  page = historyStack.pop() || 'home'
  settings = {...savedSettings}
  render()
  if(leavingArchive)archiveDesk.restore()
}
function home() {
  page = 'home'
  historyStack = []
  render()
}
function message(text) {
  clearTimeout(timeout)
  $('#toast').textContent = text
  timeout = setTimeout(()=>$('#toast').textContent = '',3200)
}
function dialog(title,body) {
  overlay.innerHTML = `<div class="dialoghead"><h2 id="dialogTitle">${title}</h2><button data-do="close" aria-label="Close">${icon('close')}</button></div>${body}`
  if(!overlay.open){
    // A comparison can preload three dialogs. Keep the viewer's keyboard
    // focus until a user actually opens a control in a device.
    const preload=insideViewer&&!studyReady
    if(preload)overlay.inert=true
    try { overlay.showModal() }
    finally { if(preload)overlay.inert=false }
  }
}
function preview() {
  const choices = (name,modes,value) => `<div class="choices">${Object.entries(modes).map(([key,label])=>
    button(`${name}-${key}`,label,value === key ? 'active' : '')).join('')}</div>`
  dialog('Preview',`<p>Sample data only. Changes stay in this tab.</p>
    ${heading('Layout')}${choices('layout',{a:'A · Launcher',b:'B · Workbench',c:'C · Overview'},layout)}
    ${heading('Platform')}${choices('os',{windows:'Windows',linux:'Linux'},linux?'linux':'windows')}
    ${heading('Motion')}${calmMode.matches?'<p>Reduced motion is enabled on this device.</p>':choices('motion',{on:'Ambient',off:'Still'},motion)}
    ${heading('Launcher state')}${choices('state',states,mode)}
    <p>Use F2 to open this panel, or Esc to go back.</p>`)
}
function serverDialog() {
  dialog('Modify server',`<form id="ports">
    <div class="choices"><button type="button" data-do="local">This computer</button><button type="button" data-do="remote">Another computer</button></div>
    <label class="field" id="hostrow">Server host<input name="host" placeholder="Name or IP address" maxlength="253" value="${escapeHtml(remote)}"></label>
    <label class="field">Asset port<input name="port" type="number" required min="8080" max="65535" step="1" value="${port}"></label>
    <div class="field">Game port<output id="game"></output></div><div class="field">Accounts<output id="accounts"></output></div>
    <div class="field">Save<output id="place"></output></div>
    <p id="hint"></p><div class="buttons"><button class="strong">Save</button>${button('defaults','Defaults')}${button('test','Check')}${button('close','Cancel')}</div></form>`)
  setRemote(!!remote)
}
function setRemote(value) {
  $('#hostrow').hidden = !value
  $('[name=host]').required = value
  $('#ports [data-do=local]').classList.toggle('active',!value)
  $('#ports [data-do=remote]').classList.toggle('active',value)
  $('[data-do=test]').hidden = !value
  $('[data-do=defaults]').hidden = value
  $('#place').textContent = value ? 'On the server' : 'On this computer'
  $('#hint').textContent = value
    ? 'This computer uses the other computer’s save and Pod Programs. No local files are needed. Use your own network or VPN. The connection has no password or encryption.'
    : 'Use an asset port from 8080 to 65535. Changes apply the next time Lunar Tear starts.'
  updatePorts()
}
function updatePorts() {
  const input = $('[name=port]')
  $('#game').textContent = input.validity.valid ? input.valueAsNumber-77 : '—'
  $('#accounts').textContent = input.validity.valid ? input.valueAsNumber-5080 : '—'
}
function filter(value) {
  const q = value.trim().toLowerCase()
  // Keep the search field in place as matches drop out of the centered layout.
  const area = $('.catalog') || $('.reader') || $('.library')
  if(!q) area.style.minHeight = ''
  else if(!area.style.minHeight) area.style.minHeight = area.offsetHeight + 'px'
  if($('.catalog')) {
    let matches = 0
    for(const el of $$('.entry')){
      el.hidden = !el.textContent.toLowerCase().includes(q)
      if(!el.hidden) matches++
    }
    $('#noMatch').hidden = !!matches
    return
  }
  const target = $('#browse') || $('.shortcuts')
  target.hidden = !!q
  $('#hits').hidden = !q
  $('#hits').innerHTML = heading('Archive results') + archiveDesk.workbench(q)
}

const explanations = {
  fileInfo:['Game files','Choose an Android resource archive or an extracted folder. Using a folder in place saves space.'],
  saveInfo:['Save','Use Options to export a backup before removing Bunker. You can import a backup from another device.'],
  podInfo:['Pod Programs','Edit your save, settings, events and shops. Editing a save during play returns the game to the title screen.'],
  help:['Help','During play, Ctrl+B, Xbox View or PlayStation Options opens Bunker. Press it again to return to the game.'],
  about:['About','re[in]comp 0.7.3 · Bunker 1.17.3<br>Created by veritr1x. Unofficial desktop project.<br>Lunar Tear · Lunar Scripts · Lunar Base · Masterdata Patcher · Three.js'],
  log:['Lunar Tear log','Lunar Tear has not written a log yet.'],
  notes:['What’s new','Example release notification. Release notes would open in your browser.'],
  import:['Import save backup','Importing a backup replaces the current save. This preview does not read or write files.'],
  stop:['Stop Lunar Tear','Close the game and stop Lunar Tear? You can import a save or deploy again from the launcher.']
}
function act(id,origin) {
  if(id==='system-panel')return systemPanel()
  if(origin?.closest('.sys-card'))overlay.close()
  if(touchLayout&&touchAction(id))return
  if (id === 'close') return overlay.close()
  if (id === 'back') return back()
  if(id.startsWith('motion-')){
    motion=id==='motion-off'?'off':'on'
    syncMotion()
    publishView()
    return preview()
  }
  if(id==='preview'&&touchLayout)return
  if (id === 'preview') return preview()
  if (id === 'theme') {
    theme = dark() ? 'light' : 'dark'
    return render()
  }
  if (id.startsWith('layout-') || id.startsWith('state-') || id.startsWith('os-')) {
    overlay.close()
    if (id.startsWith('layout-')) {
      layout = id.slice(-1)
      theme = layout === 'a' ? 'light' : 'dark'
      tab = 'pods'
    } else if(id.startsWith('os-')) {
      linux = id === 'os-linux'
      port = linux ? 8080 : 38080
      settings = {}; savedSettings = {}
    } else {
      mode = id.slice(6)
      remote = ''
      tab = 'pods'
    }
    return home()
  }
  if (id === 'deploy') {
    if(playing()) return message('Back to the game · Preview only')
    mode = 'playing'
    home()
    return message('In-game preview · No game launched')
  }
  if (id.startsWith('tab-')) { tab = id.slice(4); return render() }
  if(id==='views') return sampleDialog()
  if(id.startsWith('sample-'))return showSample(page,podStudy.get(page,id.slice(7)))
  if(id === 'switcher') {
    return dialog('Pod Programs','<nav class="pod-picker">'+allTools.map(([route,name])=>
      button('tool-'+route,name,page===route?'active':'',!available(route))).join('')+'</nav>')
  }
  if(id === 'prevPod' || id === 'nextPod') {
    const options = allTools.filter(([id])=>available(id))
    const i = options.indexOf(tool(page))
    return switchTool(options[(i + options.length + (id==='nextPod'?1:-1))%options.length][0])
  }
  if(id.startsWith('pad-')) {pad = id.slice(4); return render()}
  if(id.startsWith('topic-')) {topic = id.slice(6); selected = 0; return render()}
  if(id.startsWith('bind-')) return lightKeys(Number(id.slice(5)))
  if(id.startsWith('quick-'))return editors.openSnapshot(id.slice(6))
  if(id.startsWith('tool-')) return switchTool(id.slice(5))
  if(id.startsWith('section-') || id === 'archive'){
    archiveDesk.begin(id==='archive'?'home':id.slice(8).toLowerCase())
    return navigate('archive')
  }
  if(id==='related')return archiveDesk.openRelated()
  if(['display','options','pods'].includes(id)) return navigate(id)
  if(id === 'files') return dialog('Choose game files',
    option('source','Archive (.7z or .zip)')+option('source','Copy extracted folder')+option('source','Use extracted folder in place')+option('url','Download from a link'))
  if(id === 'url') return dialog('Download from a link','<form id="download"><p>Enter a resource archive URL. This preview sends no requests.</p><input type="url" placeholder="https://" required><div class="buttons"><button class="strong">Download</button></div></form>')
  if(id === 'source'){ overlay.close(); mode = 'importing'; return home() }
  if(id === 'server') return serverDialog()
  if(id === 'remote' || id === 'local') return setRemote(id === 'remote')
  if(id === 'defaults'){ $('[name=port]').value = linux ? 8080 : 38080; return updatePorts() }
  if(id === 'test' && $('#ports').reportValidity()) $('#hint').textContent = 'Preview only. No connection was attempted.'
  if(id === 'test') return
  if(id === 'appearance') return dialog('Theme', ['system','light','dark'].map(t=>option('choose-'+t,t[0].toUpperCase()+t.slice(1),t === theme ? icon('check') : '')).join(''))
  if(id.startsWith('choose-')){theme = id.slice(7); overlay.close(); return render()}
  if(id === 'auto' || id === 'updates' || id === 'installAuto') {
    if(id === 'auto') auto = !auto
    if(id === 'updates') updates = !updates
    if(id === 'installAuto') install = !install
    return render()
  }
  if(id === 'findUpdate' && !playing() && ready()){mode = 'update'; return home()}
  if(id === 'later' || id === 'skip' || id === 'stopped'){
    overlay.close()
    mode = 'ready'
    return home()
  }
  if(id === 'backup'){backups.unshift('Today · Manual backup'); return render()}
  if(id === 'restore') return dialog('Restore backup','<form id="restore"><p><b>'+ (origin?.querySelector('b')?.textContent || backups[0])+'</b> · game.db · 4.7 MB</p><p>Restoring a backup replaces your current save. Type RESTORE to confirm.</p><input required aria-label="Type RESTORE" pattern="RESTORE" placeholder="RESTORE"><div class="buttons"><button class="strong">Restore</button>'+button('close','Cancel')+'</div></form>')
  if(id === 'apply'){
    savedSettings = {...settings}
    back()
    return message('Settings saved in this preview')
  }
  if(Object.hasOwn(explanations,id)){
    const [title,text] = explanations[id]
    const action = id === 'stop' ? button('stopped','Stop Lunar Tear','strong') : id === 'import' ? button('simulate','Import backup','strong') : ''
    return dialog(title,`<p>${text}</p><div class="buttons">${action}${button('close',action ? 'Cancel' : 'Close')}</div>`)
  }
  overlay.close()
  message('Preview only · No files or settings changed')
}
document.addEventListener('click', event=>{
  if(!event.target.closest('[data-action]')) $('#toast').textContent = ''
  const target = event.target.closest('[data-do]')
  if(target && !target.disabled) act(target.dataset.do,target)
})
overlay.addEventListener('click',event=>{
  if(event.target !== overlay) return
  const r=overlay.getBoundingClientRect()
  if(event.clientX < r.left || event.clientX > r.right || event.clientY < r.top || event.clientY > r.bottom) overlay.close()
})
document.addEventListener('submit',event=>{
  event.preventDefault()
  if(event.target.id==='device-host'){
    remote=event.target.elements.host.value.trim()
    overlay.close()
    render()
    return message('Preview only · No connection made')
  }
  if(event.target.id === 'ports'){
    port = $('[name=port]').valueAsNumber
    remote = $('#hostrow').hidden ? '' : $('[name=host]').value.trim()
    overlay.close()
    render()
    return message('Server preferences saved in this preview')
  }
  act(event.target.id === 'download' ? 'source' : 'simulate')
})
document.addEventListener('input',({target})=>{
  if(target.name === 'port') updatePorts()
  if(target.id === 'filter') filter(target.value)
  if(target.name === 'sharp')target.nextElementSibling.textContent=target.value+'%'
  if(target.name?.startsWith('hdr_')){
    target.nextElementSibling.textContent=target.value+' nits'
    target.setAttribute('aria-valuetext',target.value+' nits')
  }
})
app.addEventListener('change',({target})=>{
  if(!['display','controller'].includes(page) || !target.name) return
  settings[target.name] = target.type === 'checkbox' ? target.checked : target.value
  if(['resolution','fps'].includes(target.name))$('#meter-'+target.name).innerHTML=displayMeter(target.name,target.value)
  if(target.name==='fps'&&$('#budget'))$('#budget').innerHTML=frameBudget()
  if(target.name==='padContext')selected=0
  if(['renderer','upscale','hdr','padContext'].includes(target.name)){
    render()
    $(`[name="${target.name}"]`).focus()
  }
})
document.addEventListener('keydown',event=>{
  if(event.key === 'F2'){ event.preventDefault(); return overlay.open ? overlay.close() : preview() }
  if(overlay.open) return
  if(event.key === 'Escape'){
    if(event.target.matches('.pod-filter,.av-find input') && event.target.value) {
      event.preventDefault()
      event.target.value = ''
      event.target.dispatchEvent(new Event('input', {bubbles:true}))
      return
    }
    if(event.target.id === 'filter' && event.target.value) {
      event.preventDefault()
      event.target.value = ''
      filter('')
      return
    }
    if(page !== 'home') back()
    return
  }
  if(event.ctrlKey && event.key.toLowerCase() === 'b' && playing()) {
    event.preventDefault()
    return act('deploy')
  }
  if(event.altKey || event.ctrlKey || event.metaKey || event.target.matches('input,select,textarea')) return
  if(event.key === '/' && $('.pod-filter')) {event.preventDefault(); return $('.pod-filter').focus()}
  if(event.key === '/' && $('#filter')?.offsetWidth) {event.preventDefault(); return $('#filter').focus()}
  if(page !== 'home') return
  if(event.key === 'Enter' && !event.target.matches('button')) $('.deploy').click()
  if(layout === 'a' && ['ArrowUp','ArrowDown'].includes(event.key)) {
    event.preventDefault()
    const buttons = $$('.picks button:enabled:not(.info)')
    if(!buttons.length) return
    const at = buttons.indexOf(document.activeElement)
    buttons[(at === -1 ? 0 : (at+(event.key === 'ArrowDown' ? 1 : -1)+buttons.length)%buttons.length)].focus()
  }
})
scheme.addEventListener('change',()=>{if(theme === 'system') render()})
function sampleDialog() {
  const program=podStudy.programs.find(p=>p.id===page)
  const sections=[...new Set(program.views.map(v=>v.section))]
  dialog(program.name+' · Sub-tabs',`<p class="sim">Open a sample state. This resets the current preview for this program.</p>
    <div class="sample-index">${sections.map(section=>{
      const entries=program.views.filter(v=>v.section===section)
      return `<section>${section?heading(section):''}<div class="sample-links">${entries.map(v=>button('sample-'+v.id,v.label+next)).join('')}</div></section>`
    }).join('')}</div>`)
}
function showSample(route, example){
  overlay.close()
  linux=example.os ? example.os==='linux' : query.get('os')==='linux'
  if(route==='display')linux=example.os==='linux'
  mode=example.mode || 'ready'
  if(route==='controller'){
    topic=example.topic
    pad=example.pad||'xbox'
    selected=example.selected||0
  }
  editors.setProfile()
  editors.seed(route,example.state)
  if(page!==route)historyStack.push(page)
  page=route
  settings={...example.settings}
  render()
  if(example.open) {
    const trigger=example.open==='restore'?'[data-do="restore"]':`[data-control="${example.open}"]`
    $(trigger)?.click()
  }
  publishView(example.id)
}
function syncNavigation() {
  archiveDesk.decorate()
  publishView()
  for(const group of $$('.sheet nav,.controller .tabs,.reader .tabs,.library .tabs,.pad .choices')){
    for(const b of group.querySelectorAll('button')){
      if(b.classList.contains('active'))b.setAttribute('aria-current','page')
      else b.removeAttribute('aria-current')
    }
  }
}
document.addEventListener('keydown',event=>{
  if(overlay.open||event.defaultPrevented||event.altKey||event.ctrlKey||event.metaKey)return
  const current=event.target.closest('button')
  const group=current?.closest('.tabs, .vertical-tabs, .choices, .rail nav, .segmented')
  if(!group)return
  const vertical=!!group.closest('.rail,.vertical-tabs')
  const axis=vertical ? ['ArrowUp','ArrowDown'] : ['ArrowLeft','ArrowRight']
  if(![...axis,'Home','End'].includes(event.key))return
  event.preventDefault()
  const choices=Array.from(group.querySelectorAll('button:enabled'))
  const i=choices.indexOf(current)
  const at=event.key==='Home'?0:event.key==='End'?choices.length-1:(i+(event.key===axis[0]?-1:1)+choices.length)%choices.length
  const selector=group.matches('.choices')?'.choices':group.matches('.vertical-tabs')?'.vertical-tabs':group.matches('.tabs')?'.tabs':group.matches('.segmented')?'.segmented':'.rail nav'
  const index=$$(selector).indexOf(group)
  choices[at].click()
  const nextGroup=$$(selector)[index]
  const active=nextGroup?.querySelector('button.active')
  active?.focus({preventScroll:true})
  active?.scrollIntoView({block:'nearest',inline:'nearest'})
})
// The standalone application also works in a local preview frame. The parent
// only receives static example keys and the active palette. No values are shared.
const insideViewer=window.parent!==window
let studyReady=false
if(insideViewer){
  document.documentElement.classList.add('inside-viewer')
  window.addEventListener('message',event=>{
    if(event.source===window.parent&&event.data?.type==='study-example')return changeExample(event.data)
    if(event.source===window.parent&&event.data?.type==='study-motion'){
      motion=event.data.value==='off'?'off':'on'
      syncMotion()
      return
    }
    if(event.source!==window.parent||event.data?.type!=='study-palette'||!['dark','light'].includes(event.data.value))return
    theme=event.data.value
    document.documentElement.dataset.theme=theme
    const switcher=$('[data-do="theme"]')
    if(switcher)switcher.innerHTML=icon(dark()?'sun':'moon')
  })
}
function publishView(explicit){
  if(!insideViewer||!studyReady)return
  let route=page,id=explicit
  if(!id){
    if(page==='archive')id=archiveDesk.current()
    else if(!tool(page)){
      route='launchers'
      id=page==='home'?(playing()?'in-game':!ready()?'first-launch':{a:'launcher',b:'workbench',c:'overview'}[layout]):page==='pods'?'programs':page
    }else if(page==='display')id=linux?'linux':settings.renderer==='Software'?'software':!touchLayout&&settings.hdr==='SDR to HDR'?'hdr':settings.upscale&&settings.upscale!=='Off'?'upscaling':'gpu'
    else if(page==='controller')id=topic==='All buttons'&&pad==='playstation'?'playstation-controls-'+podStudy.slug(settings.padContext||'Field'):podStudy.slug(topic)
    else if(page==='backups')id=playing()?'in-game':'backups'
    else id=editors.sampleOf(page)
  }
  window.parent.postMessage({type:'bunker-study',route,id,motion,ref:page==='archive'?archiveDesk.reference():'',theme:dark()?'dark':'light'},'*')
}
function displayExample(){
  const target=query.get('page')
  archiveDesk.begin(target==='archive'?query.get('part')||'home':'home',query.get('ref'))
  const initial=podStudy.get(target,query.get('view'))
  if(initial)showSample(target,initial)
  else if ((['pods','archive','options'].includes(target)&&ready())||available(target))navigate(target)
  else render()
  if(target==='server')serverDialog()
  if(overviewReady()&&presentation()==='opened')systemPanel()
  studyReady=true
  if(insideViewer)window.parent.postMessage({type:'study-loaded',serial:studySerial},'*')
}
// Keep decoded art and the read-only Archive index in the same frame. Reset
// transient state only when the surrounding review picker requests a new example.
function changeExample(data){
  if(!Number.isSafeInteger(data.serial)||typeof data.params!=='string'||data.params.length>540)return
  const nextParams=new URLSearchParams(data.params)
  if(touchLayout!==['android','ios'].includes(nextParams.get('os')))return
  studyReady=false
  studySerial=data.serial
  if(overlay.open)overlay.close()
  overlay.replaceChildren()
  clearTimeout(timeout)
  $('#toast').textContent=''
  overviewScroll=0
  if($('.overview'))$('.overview').scrollTop=0
  editors.reset()
  for(const k of [...query.keys()])query.delete(k)
  for(const k of ['page','view','part','ref','layout','os','theme','motion','state','system']){
    if(nextParams.has(k))query.set(k,nextParams.get(k))
  }
  page='home'
  historyStack=[]
  tab='pods'
  motion=query.get('motion')==='off'?'off':'on'
  syncMotion()
  layout=(touchLayout?['c']:['b','c']).includes(query.get('layout'))?query.get('layout'):'a'
  mode=Object.hasOwn(states,query.get('state'))?query.get('state'):'ready'
  theme=['system','dark','light'].includes(query.get('theme'))?query.get('theme'):(layout==='a'?'light':'dark')
  linux=query.get('os')==='linux'
  pad='xbox'
  topic='Basics'
  selected=0
  auto=touchLayout
  updates=true
  install=false
  remote=''
  port=linux?8080:38080
  settings={}
  savedSettings={}
  backups=originalBackups.slice()
  window.scrollTo(0,0)
  displayExample()
}
let studySerial=0
displayExample()
