'use strict'

// The standalone review copy embeds the same index as the repository.
const embeddedStudy=document.getElementById('packed')
const application=embeddedStudy?URL.createObjectURL(new Blob([JSON.parse(embeddedStudy.textContent)],{type:'text/html;charset=utf-8'})):'index.html'
const one=s=>document.querySelector(s)
const all=s=>[...document.querySelectorAll(s)]
const search=one('#search'),library=one('#programs'),strip=one('#subtabs')
const screenSize=one('#viewport'),groupSelect=one('#section'),mount=one('#frame'),stage=one('#stage')
const query=new URLSearchParams(location.search)
const calm=matchMedia('(prefers-reduced-motion: reduce)')
let motion=query.get('motion')==='off'?'off':'on'
function showMotion(){
  const pause=one('#motion')
  pause.disabled=calm.matches
  pause.title=calm.matches?'Reduced motion is enabled on this device':motion==='on'?'Pause motion':'Resume motion'
  pause.setAttribute('aria-label',pause.title)
  pause.innerHTML=motion==='on'&&!calm.matches?'<svg viewBox="0 0 24 24"><path d="M8 5v14M16 5v14" stroke-width="3"/></svg>':'<svg viewBox="0 0 24 24"><path d="M7 4l12 8-12 8Z"/></svg>'
}
one('#motion').onclick=()=>{
  motion=motion==='on'?'off':'on'
  updateLinks()
  iframe.contentWindow.postMessage({type:'study-motion',value:motion},'*')
}
calm.addEventListener('change',showMotion)
const launchers={name:'Launchers',id:'launchers',group:'Bunker',views:[
  {id:'overview',label:'C · Overview',args:{layout:'c'},note:'Open the player, balances, chapter, calendar, daily missions, Arena lineup or collections directly from this screen. Choose C · Devices to try both phone orientations.'},
  {id:'launcher',label:'A · Launcher',args:{layout:'a'},note:'The simplest home screen keeps Deploy, Pod Programs and Archive together. Try the arrows and Enter.'},
  {id:'workbench',label:'B · Workbench',args:{layout:'b'},note:'Jump straight to a Pod Program. The Archive tab takes its place while Deploy and the device status stay visible.'},
  {id:'programs',label:'Program index',args:{page:'pods'},note:'Find all 17 programs in three groups. Type a search term to filter the directory.'},
  {id:'first-launch',label:'First launch',args:{state:'setup'},note:'Try the game file choices and see which tools are locked before installation.'},
  {id:'in-game',label:'In game',args:{layout:'c',state:'playing'},note:'Review the live-game warnings and the return shortcut. This preview never launches the game.'},
  {id:'options',label:'Options',args:{page:'options'},note:'Inspect game files, server settings and application preferences.'},
  {id:'archive',label:'Archive',args:{page:'archive'},note:'Explore the separate Archive directory and its story shortcuts.'}
]}
const sections=[launchers,{name:'Archive',id:'archive',group:'Bunker',views:archiveSamples},...podStudy.programs]
const count=podStudy.programs.reduce((n,p)=>n+p.views.length,0)
const withPath=(p,v)=>({p,v,hash:'#'+p.id+'/'+v.id})
const samples=sections.flatMap(p=>p.views.map(v=>withPath(p,v)))
const getHash=(p,v)=>withPath(p,v).hash
const groupName=v=>v.mode||v.section||'Overview'
const normalize=t=>t.toLowerCase().replace(/[^a-z0-9★]+/g,' ').trim()
const digits=n=>String(n).padStart(2,'0')
const esc=t=>String(t).replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;').replaceAll('"','&quot;')
let current,iframe,remember={},filter='',theme=query.get('theme')==='light'?'light':'dark'
if([...screenSize.options].some(x=>x.value===query.get('size')))screenSize.value=query.get('size')
one('.totals').textContent=podStudy.programs.length+' programs  /  '+count+' Pod views  /  '+archiveSamples.length+' Archive'
function renderLibrary(){
  const rows=[]
  if(filter){
    const score=({p,v})=>normalize(p.name).startsWith(filter)?0:normalize(v.label)===filter?1:2
    for(const {p,v,hash} of [...samples].sort((a,b)=>score(a)-score(b))){
      const haystack=normalize([p.group,p.name,v.section,v.mode,v.label].join(' '))
      if(!filter.split(' ').every(t=>haystack.includes(t)))continue
      rows.push(`<a class="search-result" href="${hash}"${current.hash===hash?' aria-current="page"':''}><span>${esc(p.name)}${v.section?' · '+esc(v.section):''}</span>${esc(v.label)}</a>`)
    }
    library.innerHTML=`<h2>${rows.length} match${rows.length===1?'':'es'}</h2>`+(rows.join('')||'<p class="nothing">No matches. Try “Karma” or “Arena”.</p>')
  }else{
    let label=''
    for(const p of sections){
      if(p.group!==label && p.id!=='launchers')rows.push(`<h2>${esc(p.group)}</h2>`)
      label=p.group
      const active=current.p.id===p.id
      const hash=active&&p.id==='archive'?getHash(p,p.views[0]):remember[p.id]||getHash(p,p.views[0])
      rows.push(`<a class="program" data-program="${p.id}" href="${hash}"${active?' aria-current="page"':''}>
        <span class="seq">${p.id==='launchers'?'◆':p.id==='archive'?'◇':digits(podStudy.programs.indexOf(p)+1)}</span><span>${esc(p.name)}</span><small>${p.views.length}</small></a>`)
      if(active&&p.id==='archive'){
        const sections=[...new Set(p.views.map(v=>v.section))].filter(n=>n!=='Overview')
        rows.push('<nav class="sub-directory" aria-label="Archive sections"><a href="#archive/groups"'+(current.v.id==='groups'?' aria-current="location"':'')+'><span>All groups</span><small>↗</small></a>'+sections.map(label=>{
          const views=p.views.filter(v=>v.section===label)
          return `<a href="${getHash(p,views[0])}"${current.v.section===label?' aria-current="location"':''}><span>${esc(label)}</span><small>${views.length}</small></a>`
        }).join('')+'</nav>')
      }
    }
    library.innerHTML=rows.join('')
    const activeLink=library.querySelector('.sub-directory [aria-current]')||library.querySelector('[aria-current]')
    activeLink?.scrollIntoView({block:'nearest'})
  }
}
function resize(){
  if(!iframe)return
  const availableWidth=stage.clientWidth,availableHeight=stage.clientHeight
  if(!availableWidth||!availableHeight)return
  let width,height
  if(screenSize.value==='fit'){
    const ratio=Math.max(1.56,Math.min(2.12,availableWidth/availableHeight))
    width=Math.max(640,Math.round(Math.min(availableWidth,availableHeight*ratio)))
    height=Math.max(360,Math.round(width/ratio))
  }else [width,height]=screenSize.value.split('x').map(Number)
  const factor=Math.min(availableWidth/width,availableHeight/height,1)
  mount.style.width=width*factor+'px'
  mount.style.height=height*factor+'px'
  iframe.width=width
  iframe.height=height
  iframe.style.transform='scale('+factor+')'
  one('#dimensions').textContent=width+' × '+height+(factor<.995?' · '+Math.round(factor*100)+'%':'')
}
let archiveRef=''
const checkedRef=value=>typeof value==='string'&&value.length<=245&&/^(?:[gr][1-9]\d{0,4}|m[1-9]\d{0,4}(?:-[1-9]\d{0,4}){0,39})$/.test(value)?value:''
function previewParams(){
  const {p,v}=current
  const args={...(v.args||{page:p.id,view:v.id}),theme,motion}
  if(p.id==='archive'&&archiveRef)args.ref=archiveRef
  return new URLSearchParams(args)
}
function updateLinks(){
  const {p,v}=current
  showMotion()
  const url=application+(embeddedStudy?'#preview=':'?')+previewParams()
  one('#open').href=url
  one('#open').setAttribute('aria-label','Open '+p.name+' · '+v.label+' in a new tab')
  for(const id of ['light','dark'])one('#'+id).setAttribute('aria-pressed',String(theme===id))
  return url
}
let nextPreview=0
function useLoadedFrame(frame,params){
  if(!frame?.dataset.loaded||!frame.contentWindow)return false
  const serial=++nextPreview
  frame.dataset.pending=String(serial)
  frame.setAttribute('aria-busy','true')
  frame.contentWindow.postMessage({type:'study-example',serial,params:String(params)},'*')
  return true
}
window.addEventListener('message',event=>{
  if(event.data?.type!=='study-loaded')return
  const target=all('iframe').find(frame=>frame.contentWindow===event.source)
  if(!target||Number(target.dataset.pending||0)!==event.data.serial)return
  target.dataset.loaded='true'
  delete target.dataset.pending
  target.removeAttribute('aria-busy')
  if(target===iframe&&current)iframe.title=current.p.name+' · '+current.v.label
})
function preview(){
  const {p,v}=current, url=updateLinks()
  const params=previewParams()
  if(useLoadedFrame(iframe,params)){
    resize()
    return
  }
  iframe=document.createElement('iframe')
  iframe.title=p.name+' · '+v.label
  if(embeddedStudy)iframe.setAttribute('sandbox','allow-scripts')
  resize()
  iframe.src=url
  mount.replaceChildren(iframe)
}
function render(live=false){
  if(location.hash==='#compare'||location.hash.startsWith('#compare/')||(!location.hash&&document.body.dataset.start==='compare'))return showDevices()
  if(comparing)closeDevices()
  const [hashPath,selection]=location.hash.split('?')
  if(!live)archiveRef=hashPath.startsWith('#archive/')?checkedRef(new URLSearchParams(selection).get('ref')):''
  current=samples.find(s=>s.hash===hashPath)||samples.find(s=>'#'+s.p.id===location.hash)||samples.find(s=>s.hash===(document.body.dataset.start==='archive'?'#archive/home':'#patcher/content'))||samples[0]
  const {p,v,hash}=current
  const jump=one('.across'), cHome=v.args?.layout==='c'
  jump.href=cHome?'#compare/overview':'#compare/home'
  jump.textContent=cHome?'C · Devices':'A · Devices'
  jump.dataset.layout=cHome?'C':'A'
  jump.title='Compare '+jump.dataset.layout+' on phone and desktop'
  remember[p.id]=hash
  document.title=p.name+' · '+v.label+' | Bunker R3'
  for(const a of all('.spotlight a')){
    if(a.hash==='#'+p.id+'/'+v.id)a.setAttribute('aria-current','page')
    else a.removeAttribute('aria-current')
  }
  one('#current').textContent=p.name
  one('#note').textContent=v.note
  one('#position').textContent=digits(1+p.views.indexOf(v))+' / '+digits(p.views.length)
  const groups=[...new Set(p.views.map(groupName))]
  groupSelect.hidden=groups.length<2
  groupSelect.replaceChildren(...groups.map(key=>new Option(key,key,false,key===groupName(v))))
  strip.innerHTML=p.views.filter(item=>groupName(item)===groupName(v)).map(item=>
    `<a href="${getHash(p,item)}"${item===v?' aria-current="page"':''}>${esc(item.label)}</a>`).join('')
  strip.querySelector('[aria-current]')?.scrollIntoView({block:'nearest',inline:'nearest'})
  renderLibrary()
  if(!live)preview()
  else if(iframe)iframe.title=p.name+' · '+v.label
}
function go(hash){
  if(location.hash===hash)render()
  else location.hash=hash
}
function step(delta){go(samples[(samples.indexOf(current)+delta+samples.length)%samples.length].hash)}
function drawer(open){
  document.body.classList.toggle('drawer',open)
  one('#menu').setAttribute('aria-expanded',String(open))
}
function focusView(on){
  drawer(false)
  document.body.classList.toggle('focus',on)
  one('#focus').setAttribute('aria-pressed',String(on))
  one('#focus').title=on?'Show the library':'Hide the library'
}
one('#menu').onclick=()=>{
  const open=!document.body.classList.contains('drawer')
  focusView(false)
  drawer(open)
}
one('#focus').onclick=()=>focusView(!document.body.classList.contains('focus'))
one('#prev').onclick=()=>step(-1)
one('#next').onclick=()=>step(1)
one('#reset').onclick=preview
groupSelect.onchange=()=>go(getHash(current.p,current.p.views.find(v=>groupName(v)===groupSelect.value)))
screenSize.onchange=resize
for(const id of ['light','dark'])one('#'+id).onclick=()=>{if(theme!==id){theme=id;updateLinks();iframe.contentWindow.postMessage({type:'study-palette',value:theme},'*')}}
search.oninput=()=>{filter=normalize(search.value);renderLibrary();library.scrollTop=0}
library.addEventListener('click',e=>{
  const link=e.target.closest('a')
  if(!link||e.ctrlKey||e.metaKey||e.shiftKey)return
  e.preventDefault()
  filter=search.value=''
  drawer(false)
  go(link.hash)
})
strip.addEventListener('wheel',e=>{
  if(strip.scrollWidth<=strip.clientWidth || Math.abs(e.deltaX)>Math.abs(e.deltaY))return
  e.preventDefault()
  strip.scrollLeft+=e.deltaY
},{passive:false})
document.addEventListener('keydown',e=>{
  if(e.altKey||e.metaKey||e.ctrlKey)return
  if(comparing){if(e.key==='Escape'){if(expanded)chooseDevice('all');else go(one('.to-study').hash)}return}
  if(e.key==='Escape'){
    focusView(false)
    filter=search.value=''
    renderLibrary()
    search.blur()
    return
  }
  if(e.target===search&&e.key==='Enter'){
    e.preventDefault()
    library.querySelector('a')?.click()
    search.blur()
    return
  }
  if(e.target.matches('input,select'))return
  if(e.key==='/'){
    e.preventDefault()
    focusView(false)
    if(getComputedStyle(one('#menu')).display!=='none')drawer(true)
    search.focus()
    search.select()
  }
  if(['ArrowLeft','ArrowRight'].includes(e.key)){e.preventDefault();step(e.key==='ArrowLeft'?-1:1)}
})
window.addEventListener('hashchange',()=>render())
window.addEventListener('message',event=>{
  const data=event.data
  if(event.source!==iframe?.contentWindow||iframe?.dataset.pending||data?.type!=='bunker-study')return
  const match=samples.find(s=>s.p.id===data.route&&s.v.id===data.id)
  if(!match)return
  if(['on','off'].includes(data.motion))motion=data.motion
  if(['light','dark'].includes(data.theme))theme=data.theme
  archiveRef=match.p.id==='archive'?checkedRef(data.ref):''
  const dest=match.hash+(archiveRef?'?ref='+archiveRef:'')
  if(location.hash!==dest)history.replaceState(null,'',dest)
  if(current.hash!==match.hash)render(true)
  updateLinks()
})
// Compare keeps both phone sessions alive. Rotating only resizes the chosen phone.
const galleryViews=[
  ['home','A · Launcher',{}],['overview','C · Overview',{}],['system','C · System panel',{system:'opened'}],['shortcuts','C · Direct controls',{system:'quick'}],['bar','C · Previous bar',{system:'bar'}],['first','First launch',{state:'setup'}],['import','Importing',{state:'importing'}],['empty','No save',{state:'empty'}],
  ['playing','In game',{state:'playing'}],['update','Update available',{state:'update'}],['pods','Pod Programs',{page:'pods'}],
  ['content','Content · Modes',{page:'patcher',view:'content'}],['custom','Custom banners',{page:'patcher',view:'custom-content'}],
  ['calendar','Calendar preview',{page:'patcher',view:'follow-calendar'}],['week-map','Calendar · Week map',{page:'patcher',view:'week-map'}],
  ['decks','Deck Builder',{page:'decks',view:'build-attack'}],['rankings','Arena rankings',{page:'decks',view:'rankings-arena'}],
  ['compare-decks','Compare decks',{page:'decks',view:'compare-decks'}],['boss','Subjugation',{page:'decks',view:'build-subjugation'}],
  ['compact','Costumes · Compact',{page:'costumes',view:'ownership-compact'}],['collections','Costume collections',{page:'costumes',view:'actions-collection'}],['bonuses','Collection bonuses',{page:'costumes',view:'collections-bonuses'}],
  ['memoir-sets','Memoir sets',{page:'memoirs',view:'collection-sets'}],
  ['archive','Archive · Home',{page:'archive'}],...archiveSamples.filter(v=>v.id!=='home').map(v=>['archive-'+v.id,'Archive · '+v.label,v.args]),['options','Options',{page:'options'}],
  ...podStudy.programs.filter(p=>!['decks','patcher'].includes(p.id)).map(p=>[p.id,p.name,{page:p.id}])
]
const showcase=one('#compare'),devices=one('#devices'),scene=one('#scene'),phoneOS=one('#phone-os'),pcOS=one('#pc-os')
let homeStyle='a'
let currentDevice='portrait',mobileFrame='portrait',expanded=false,comparing=false
const deviceRows=[['portrait','Portrait',390,844],['landscape','Landscape',844,390],['desktop','Desktop',1280,720]]
const expandIcon='<svg viewBox="0 0 24 24"><path d="M8 5H4v4m12-4h4v4M4 15v4h4m8 0h4v-4"/></svg>'
const collapseIcon='<svg viewBox="0 0 24 24"><path d="M4 9h4V5m12 4h-4V5M4 15h4v4m12-4h-4v4"/></svg>'
const rotateIcon='<svg viewBox="0 0 24 24"><path d="M9 3h6v12H9Zm6 6h6v12H9v-6M3 9a6 6 0 0 1 3-5m-3 8v4l-2-2m2 2 2-2"/></svg>'
const cssName=slot=>`.device[data-screen="${slot}"]`
const reviewGroups=new Map()
for(const [id,label,args] of galleryViews){
  const program=podStudy.programs.find(p=>p.id===args.page)
  const archive=args.page==='archive'?archiveSamples.find(v=>v.id===(args.part||'home')):null
  const group=archive?'Archive · '+groupName(archive):!program?'Bunker':['decks','patcher','costumes'].includes(args.page)?program.name:program.group
  if(!reviewGroups.has(group)){
    const el=document.createElement('optgroup')
    el.label=group
    reviewGroups.set(group,el)
    scene.append(el)
  }
  const title=archive&&!archive.state.hub&&archive.section!=='Overview'?archive.section+' · '+archive.label:label
  reviewGroups.get(group).append(new Option(title,id))
}
if(query.get('phone')==='ios')phoneOS.value='ios'
if(query.get('desktop')==='linux')pcOS.value='linux'
function crossButtons(){
  for(const [k,v] of [['paper','light'],['graphite','dark']])one('#'+k).setAttribute('aria-pressed',String(theme===v))
  const button=one('#move')
  button.innerHTML=one('#motion').innerHTML
  button.disabled=one('#motion').disabled
  button.title=one('#motion').title
  button.setAttribute('aria-label',button.title)
}
function resizeDevices(){
  if(!comparing)return
  for(const [slot,,w,h] of deviceRows){
    const el=one(cssName(slot))
    if(!el||el.hidden)continue
    const body=el.querySelector('.surface'),glass=el.querySelector('.glass')
    const frame=glass.querySelector('iframe')
    if(!frame)continue
    const rotated=(slot!==currentDevice)&&expanded&&slot===mobileFrame&&currentDevice!=='desktop'
    const [width,height]=rotated?[h,w]:[w,h]
    const z=Math.min(body.clientWidth/width,body.clientHeight/height,1.35)
    const caption=el.querySelector('.device-title')
    caption.querySelector('small').textContent=width+' × '+height
    caption.querySelector('b').textContent=width===390?'Portrait':width===844?'Landscape':'Desktop'
    caption.style.width=Math.min(body.clientWidth, Math.max(195,width*z))+'px'
    glass.style.width=width*z+'px'
    glass.style.height=height*z+'px'
    if(frame.width!==String(width))frame.width=width
    if(frame.height!==String(height))frame.height=height
    frame.style.transform='scale('+z+')'
    frame.title=(slot==='desktop'?pcOS.selectedOptions[0].text:phoneOS.selectedOptions[0].text)+' · '+caption.querySelector('b').textContent
  }
}
const compareSizer=new ResizeObserver(resizeDevices)
function chooseDevice(slot,rotate=false){
  expanded=slot!=='all'
  devices.dataset.stage=expanded?'single':'all'
  if(expanded){
    currentDevice=slot
    if(!rotate&&slot!=='desktop')mobileFrame=slot
  }else{
    currentDevice=mobileFrame='portrait'
  }
  for(const e of all('.device')){
    const key=e.dataset.screen
    e.hidden=expanded&&key!==(slot==='desktop'?slot:mobileFrame)
    const target=e.querySelector('.expand')
    target.title=expanded?'Compare all sizes':'Expand '+key
    target.setAttribute('aria-label',target.title)
    target.innerHTML=expanded?collapseIcon:expandIcon
  }
  const active=!expanded?'all':currentDevice==='desktop'?'desktop':'phone'
  for(const b of all('[data-stage]'))if(b.tagName==='BUTTON')b.setAttribute('aria-pressed',String(active===b.dataset.stage))
  resizeDevices()
}
function loadDevices(part='all'){
  const args=galleryViews.find(([id])=>scene.value===id)?.[2]||{}
  for(const [slot,label,w,h] of deviceRows){
    const desktop=slot==='desktop'
    if(part!=='all'&&part!==(desktop?'pc':'phone'))continue
    const os=desktop?pcOS.value:phoneOS.value
    let d=one(cssName(slot))
    if(!d){
      d=document.createElement('article')
      d.className='device'
      d.dataset.screen=slot
      d.innerHTML=`<div class="device-title"><b>${label}</b><small>${w} × ${h}</small><div class="device-tools"><button class="rotate" aria-label="Rotate phone" title="Rotate phone">${rotateIcon} Rotate</button><button class="expand" aria-label="Expand ${label}">${expandIcon}</button></div></div><div class="surface"><div class="glass"></div></div>`
      d.querySelector('.expand').onclick=()=>chooseDevice(expanded?'all':slot)
      d.querySelector('.rotate').onclick=()=>chooseDevice(currentDevice==='portrait'?'landscape':'portrait',true)
      devices.append(d)
      compareSizer.observe(d.querySelector('.surface'))
    }
    const params=new URLSearchParams({layout:homeStyle,...args,os,theme,motion})
    if(useLoadedFrame(d.querySelector('iframe'),params))continue
    const f=document.createElement('iframe')
    f.title=label
    f.width=w; f.height=h
    if(embeddedStudy)f.setAttribute('sandbox','allow-scripts')
    f.src=application+(embeddedStudy?'#preview=':'?')+params
    d.querySelector('.glass').replaceChildren(f)
  }
  resizeDevices()
}
function syncDevicePreference(type,value){
  for(const frame of all('#devices iframe'))frame.contentWindow.postMessage({type,value},'*')
  showMotion()
  crossButtons()
}
function showDevices(){
  const first=!comparing
  const [path,prefs]=location.hash.split('?')
  const key=path.split('/')[1]||(document.body.dataset.layout==='c'?'overview':'home')
  const options=['overview','system','shortcuts','bar']
  homeStyle=options.includes(key)||(key!=='home'&&new URLSearchParams(prefs).get('layout')==='c')?'c':'a'
  if(first){
    comparing=true
    if(!location.search.includes('theme=')&&!current)theme=homeStyle==='c'?'dark':'light'
    mount.replaceChildren()
    iframe=null
    drawer(false)
    focusView(false)
    document.body.classList.add('comparing')
    showcase.hidden=false
    showMotion()
    crossButtons()
  }
  scene.value=galleryViews.some(([id])=>id===key)?key:'home'
  const isC=homeStyle==='c'
  one('.cross-tip').classList.toggle('system-views',options.includes(key))
  for(const item of all('[data-system-view]'))item.setAttribute('aria-pressed',String(item.dataset.systemView===key))
  one('.to-study').href=isC?'#launchers/overview':'#launchers/launcher'
  one('.cross-top h1').innerHTML=isC?'<span>C</span> Overview':'<span>A</span> Launcher'
  showcase.setAttribute('aria-label',one('.cross-top h1').textContent+' across devices')
  for(const b of all('[data-home-style]'))b.setAttribute('aria-pressed',String(b.dataset.homeStyle===homeStyle))
  document.title=homeStyle.toUpperCase()+' · '+scene.selectedOptions[0].text.replace(/^[AC] · /,'')+' across devices | Bunker R3'
  loadDevices()
  if(first)chooseDevice(innerWidth<=650?'portrait':'all')
}
function closeDevices(){
  compareSizer.disconnect()
  devices.replaceChildren()
  comparing=false
  showcase.hidden=true
  document.body.classList.remove('comparing')
}
scene.onchange=()=>go('#compare/'+scene.value+(!['home','overview','system','shortcuts','bar'].includes(scene.value)&&homeStyle==='c'?'?layout=c':''))
for(const choice of all('[data-system-view]'))choice.onclick=()=>go('#compare/'+choice.dataset.systemView)
for(const b of all('[data-home-style]'))b.onclick=()=>go('#compare/'+(b.dataset.homeStyle==='c'?'overview':'home'))
phoneOS.onchange=()=>loadDevices('phone')
pcOS.onchange=()=>loadDevices('pc')
one('#reload-layout').onclick=()=>loadDevices()
one('#paper').onclick=()=>{theme='light';syncDevicePreference('study-palette',theme)}
one('#graphite').onclick=()=>{theme='dark';syncDevicePreference('study-palette',theme)}
one('#move').onclick=()=>{motion=motion==='off'?'on':'off';syncDevicePreference('study-motion',motion)}
calm.addEventListener('change',crossButtons)
for(const b of all('.cross-views button'))b.onclick=()=>{
  if(b.dataset.stage==='phone'&&expanded&&currentDevice!=='desktop')return
  chooseDevice(b.dataset.stage==='phone'?'portrait':b.dataset.stage)
}
new ResizeObserver(resize).observe(stage)
render()
