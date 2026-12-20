'use strict'

// Mobile presentation of A and C. The same session, data and Pod routes survive a resize.
function touchHeader(){
  const start=page==='home'
  const overview=overviewReady()
  const brand=overview?`<div class="host-mark ov-host">${emblem}<span>Bunker</span><i></i>${systemTrigger()||`<small>${escapeHtml(remote||(playing()?'In game':'Ready'))}</small>`}</div>`:`<div class="host-mark">${icon('server')}<span>Lunar Tear</span><i></i><small>${escapeHtml(remote||'127.0.0.1')}</small></div>`
  const back=`<button type="button" data-do="back" aria-label="Back to ${pageTitle(historyStack.at(-1))}">${icon('back')}</button>`
  const shortcut=(id,key,title)=>`<button type="button" data-do="${id}" aria-label="${title}" title="${title}">${icon(key)}</button>`
  return `<header class="touch-header">
    ${start?brand:back+'<h1>'+pageTitle(page)+'</h1>'}
    <div class="actions">
      ${tool(page)||overview?shortcut('related','book','Archive'):''}
      ${tool(page)?shortcut('switcher','pods','Pod Programs'):''}
      ${page!=='options'?shortcut('options','options','Options'):''}
      ${shortcut('theme',dark()?'sun':'moon','Switch theme')}
    </div></header>`
}
function touchReadings(dock=false){
  const live=!!remote
  const methods=[
    ['files','Game files',busy()?'Importing · 36%':ready()?'Ready':'Choose files',ready(),playing()||busy()?'fileInfo':'files'],
    ['server','Lunar Tear',playing()?'Running':ready()?'Standing by':'Waiting',playing(),'server'],
    ['save','Save',live?'On server':hasSave()?(dock?'4.7 MB':'game.db · 4.7 MB'):'None yet',hasSave(),hasSave()?'tool-backups':'saveInfo'],
    ['archive','Archive',hasSave()?'Ready':ready()?'Pending':'Not built',hasSave(),ready()?'archive':null]
  ]
  const metrics=methods.filter(([key])=>!live||key==='server'||key==='save').map(([key,label,value,ok,id])=>
    button(id||'close',`${icon(key)}<span><small>${label}</small><b><i class="dot${ok?' ok':''}"></i>${value}</b></span>${next}`,'touch-stat',!id||live&&!playing()&&key==='save'||key==='server'&&busy())
  ).join('')
  return `<section class="touch-system${dock?' system-dock':''}" aria-label="System">${dock?'':heading('System')}<div class="readings">${metrics}</div></section>`
}
function touchLauncher(){
  const availableNow=ready()&&(!remote||playing())
  return `<main class="touch-home">
    <section class="touch-title"><div class="graphic">${seal()}</div><h1>Bunker</h1></section>
    <nav class="touch-menu" aria-label="Launcher">
      ${deploy()}
      <div class="touch-secondary">
        ${button('pods',icon('pods')+'<span>Pod Programs</span>'+next,'pick',!availableNow)}
        ${button('archive',icon('archive')+'<span>Archive</span>'+next,'pick',!availableNow)}
      </div>
    </nav>
    ${touchReadings()}
  </main>`
}
function touchOptions(){
  const locked=playing()||busy(),toggle=value=>value?'On':'Off'
  return `<main class="preferences">
    <div class="settings-grid">
      <section>${heading('Lunar Tear')}
        ${option('server','Server',escapeHtml(remote||'This device'),busy())}${option('auto','Auto deploy',toggle(auto))}
        ${playing()?option('stop','Stop Lunar Tear'):''}
        ${!remote?heading('Data')+option('master','Import master data','',locked)+option('export','Export save backup','',locked||!hasSave())+option('import','Import save backup','',locked):''}
      </section>
      <section>${heading('Appearance')}
        ${option('appearance','Theme',theme[0].toUpperCase()+theme.slice(1))}
        ${option('display','Game display','',!ready())}
        ${option('still','Ambient motion',calmMode.matches?'Reduced':toggle(motion==='on'),calmMode.matches)}
        ${heading('Updates')}
        ${option('updates','Check for updates',toggle(updates))}
        ${option('findUpdate','Check now','',locked||!ready())}
      </section>
      <section>${heading('Support')}
        ${!remote?option('log','Lunar Tear log'):''}${option('logs','Export logs','.zip')}
        ${option('settings','App settings')}${option('help','Help')}${option('about','About',os())}
      </section>
    </div>
  </main>`
}
function touchDisplay(){
  const ios=os()==='iOS'
  const upscalers=ios?['Off','MetalFX']:['Off','FSR 1','SGSR']
  return `<main class="display">
    <div class="cols">
      <section>${heading('Frame rate')}
        ${select('fps','Frame rate',['30 FPS','60 FPS','90 FPS','120 FPS','Screen maximum'])}
        ${select('idle','When idle',['30 FPS','Keep the frame rate'])}
        ${select('heat','When hot',['Slow down','Keep the frame rate'])}
        <div class="frame-goal" id="budget">${frameBudget()}</div>
        ${heading('Effects')}
        <div class="effects">${['Shadows','Reflections','Bloom'].map(k=>`<label><input type="checkbox" name="${k}"${settings[k]===false?'':' checked'}>${k}</label>`).join('')}</div>
      </section>
      <section>${heading('Resolution')}
        ${select('resolution','Resolution',['540p','640p','720p','1080p','1440p','Native'],'720p')}
        ${select('upscale','Upscaling',upscalers)}
        ${ios?'':select('textures','Textures',['Full size','Half size','Quarter size'])}
        ${heading('Screen area')}
        ${select('screen','Camera',['Full screen','Avoid cutout'])}
        ${ios?select('window','Fit',['Stretch to fill','Keep aspect ratio']):''}
      </section>
    </div>
    <div class="apply"><p>Changes take effect next launch.</p>${button('apply','Save','strong')}</div>
  </main>`
}
function touchAction(id){
  if(id==='still'){
    motion=motion==='on'?'off':'on'
    syncMotion()
    render()
    return true
  }
  const helpers={
    settings:['App settings','The app would open its settings on this device.'],
    help:['Bunker','Deploy opens the game. Pod Programs contains the save editors and settings. Tap a System reading to inspect it.'],
    about:['About','Bunker · '+os()+'<br>Created by veritr1x. This is a local design preview.'],
    notes:['What’s new','Review the update notes before installing. This preview never checks for updates.']
  }
  if(Object.hasOwn(helpers,id)){
    const [title,copy]=helpers[id]
    dialog(title,`<p>${copy}</p><div class="buttons">${button('close','Close')}</div>`)
    return true
  }
  if(id==='server'){
    dialog('Server',`<form id="device-host"><p>Use this device for local play or connect to a computer running Lunar Tear.</p>
      <label class="field">Server<input name="host" placeholder="This device" maxlength="253" value="${escapeHtml(remote)}"></label>
      <div class="buttons">${button('this-device','This device')}<button class="strong">Save</button></div></form>`)
    return true
  }
  if(id==='this-device'){
    $('#device-host input').value=''
    return true
  }
  return false
}
  // The track lives in the side margin and never covers the dashboard.
  let trackWatcher
  function watchOverview(dashboard){
    trackWatcher?.disconnect()
    if(!dashboard)return
    const track=document.createElement('span'),thumb=document.createElement('i')
    track.className='ov-position'
    track.setAttribute('aria-hidden','true')
    track.appendChild(thumb)
    app.appendChild(track)
    const refresh=()=>{
      const {offsetTop,clientHeight,scrollHeight,scrollTop}=dashboard
      track.hidden=scrollHeight<=clientHeight+3
      if(track.hidden)return
      const h=Math.max(1,clientHeight-32)
      track.style.top=(offsetTop+16)+'px'
      track.style.height=h+'px'
      thumb.style.height=(h*clientHeight/scrollHeight)+'px'
      thumb.style.transform='translateY('+h*scrollTop/scrollHeight+'px)'
    }
    dashboard.addEventListener('scroll',refresh,{passive:true})
    trackWatcher=new ResizeObserver(refresh)
    trackWatcher.observe(dashboard)
    trackWatcher.observe(dashboard.querySelector('section'))
    refresh()
  }
