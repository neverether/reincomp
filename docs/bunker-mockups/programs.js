'use strict'

const editors = (() => {
  // All Pod operations change sample data in memory only.
  const state = {}
  const {image:art, stars,arc,ring,rail,segments,dot,stat,emblem:compass,radar}=visual
  let s, callbacks, profile
  const playerId = () => profile || state.users?.active || 1
  const scoped = new Set(['story','missions','decks','items','costumes','weapons','upgrades','memoirs'])
  const stateKey = route => scoped.has(route) ? route+'-'+playerId() : route
  function seed(route,example) { state[stateKey(route)] = structuredClone(example) }
  function reset(){
    for(const key of Object.keys(state))delete state[key]
    profile=undefined
    s=null
    callbacks=[]
  }
  function setProfile(id) { profile = id }
  const activePlayer = () => 'Player '+twoDigits(playerId())
  const startingCurrency={'Free gems':[12480,3600,650],'Paid gems':[0,125,0],Gold:[248600,58200,1200]}
  const startingItems=[82,300,28,45,0,12,150,74,15,10,82,30,3,44,45,12]
  function quantityFor(route,entry,i,id=playerId()){
    const changed=state[route+'-'+id]?.[entry]
    if(changed!=null)return Number(changed)
    if(id>3)return 0
    if(Object.hasOwn(startingCurrency,entry))return startingCurrency[entry][id-1]||0
    if(route!=='items'||important.includes(entry))return Number(defaultOwned(i,id,route))
    return Math.floor((startingItems[i]||0)/id)
  }
  const money=(entry,id=playerId())=>quantityFor('items',entry,0,id)
  function collectionTotal(route,id){
    const groups=route==='items'?[consumables,materials,currency,important]:[route==='costumes'?sampleCostumes:sampleWeapons]
    return groups.reduce((total,list)=>total+list.filter((key,i)=>quantityFor(route,key,i,id)>0).length,0)
  }
  const format = n => Number(n).toLocaleString('en-US')
  const exampleName = () => ['Lumen','Aster','Nox'][playerId()-1] || 'New player'
  const on = fn => callbacks.push(fn)-1
  const invoke = (el,param) => callbacks[Number(el.dataset.action)](param)
  document.addEventListener('click', e=>{
    const el = e.target.closest('button[data-action]')
    if(el && !el.disabled) invoke(el)
  })
  document.addEventListener('change', e=>{
    const el=e.target
    if(el.matches('select[data-action],input[data-action]'))invoke(el,el.type==='checkbox'?el.checked:el.value)
  })
  document.addEventListener('input', e=>{
    const el=e.target
    if(el.matches('[data-draws]'))updateDraws(el)
    if(el.matches('[data-curve]'))adjustLevel(el)
    if(el.matches('#patch-text'))checkDraft(el.value)
    if(el.matches('.pod-filter') && page==='patcher' && s.step==='custom'){
      const cursor=el.selectionStart
      change({filter:el.value},true)
      $('.pod-filter').focus({preventScroll:true})
      $('.pod-filter').setSelectionRange(cursor,cursor)
      return
    }
    if(el.matches('.pod-filter') && ['items','costumes','weapons','gift'].includes(page)){
      const cursor=el.selectionStart
      change(page==='gift'?{filter:el.value,chosen:0,count:1,searchGroup:null}:{filter:el.value,index:null,listPage:0},true)
      const search=$('.pod-filter')
      search.focus({preventScroll:true})
      search.setSelectionRange(cursor,cursor)
      return
    }
    if(el.matches('.pod-filter') && $('.sheet .no-results')){
      s.filter=el.value
      filterRows(true)
    }
    if(el.matches('input[data-num]')){
      s[el.dataset.num]=el.value
      if(page==='gacha')updateRates()
      if(page==='items' && $('#result-count'))updateAmount(el)
      if(page==='decks')updateMatches()
      if(page==='patcher')updateJump()
      if(page==='memoirs')updateSlot(el)
    }
  })
  function filterRows(fromInput=false){
    const query=s.filter.trim().toLowerCase()
    let n=0
    const rowSelector=page==='mods'?'.sheet .inspector [data-row]':'.sheet [data-row]'
    for(const row of $$(rowSelector)){
      row.hidden=!(row.textContent+' '+row.dataset.row).toLowerCase().includes(query)
      if(!row.hidden)n++
    }
    $('.sheet .no-results').hidden=n>0
    // Keep the inspector on a visible result while the user types.
    const selected=$('.sheet .record.selected')
    if(['gift','items','costumes','weapons','mods','patcher'].includes(page)){
      const pane = $('.sheet .inspector .selection')
      if(pane)pane.hidden=!n
      const noSelection = $('.sheet .inspector .no-selection')
      if(noSelection)noSelection.hidden=!!n
      const send = $('.sheet-gift .command .strong')
      if(send && !s.waiting)send.disabled=!n
    }
    if(page==='missions'){
      const visible=$$('[data-mission]:not([hidden])').length
      for(const el of $$('.sheet .command button'))el.disabled=!visible
      if($('#shown'))$('#shown').textContent=visible+' shown'
    }
    if(fromInput && selected?.hidden && n && page!=='mods'){
      const input=$('.pod-filter')
      const start=input.selectionStart, end=input.selectionEnd
      invoke($('.sheet .record:not([hidden])'))
      $('.pod-filter').focus({preventScroll:true})
      $('.pod-filter').setSelectionRange(start,end)
    }
  }
  function view(route){
    s=state[stateKey(route)]??={}
    callbacks=[]
    if(s.filter && !['items','costumes','weapons','gift'].includes(page))queueMicrotask(()=>{if($('.sheet .pod-filter') && $('.sheet .no-results'))filterRows()})
    return `<main class="sheet sheet-${route}">${views[route]()}</main>`
  }
  function redraw(resetScroll=false){
    const focused=document.activeElement.closest('.sheet [data-action]')
    const scroll=$$('.sheet .scroll').map(el=>[el.scrollTop,el.scrollLeft])
    const previous=$('.sheet .inspector')?.innerText
    $('.sheet').outerHTML=view(page)
    if(!resetScroll){
      $('.sheet').classList.add('same-surface')
      const pane=$('.sheet .inspector')
      if(pane&&previous!==pane.innerText&&!focused?.matches('input'))pane.classList.add('new-reading')
    }
    syncNavigation()
    if(touchLayout&&resetScroll===true&&!focused?.matches('input'))window.scrollTo(0,0)
    if(focused) {
      const replacement=$('.sheet [data-action="'+focused.dataset.action+'"]')
      if(replacement?.tagName===focused.tagName && (focused.tagName!=='BUTTON'||replacement.innerText===focused.innerText||replacement.textContent===focused.textContent))replacement.focus({preventScroll:true})
    }
    $$('.sheet .scroll').forEach((el,i)=>{el.scrollTop=resetScroll===true?0:scroll[i]?.[0]||0;el.scrollLeft=resetScroll===true?0:scroll[i]?.[1]||0})
    if(resetScroll)revealChoice()
    $('.sheet .tabs .active:focus')?.scrollIntoView({block:'nearest',inline:'nearest'})
  }
  function revealChoice(){
    for(const el of [$('.tailor-item.selected'),$('.tailor-kin .active')]){
      if(el)el.scrollIntoView({behavior:'instant',block:'nearest',inline:'nearest'})
    }
  }
  function change(data,reset=false){Object.assign(s,data);redraw(reset)}
  function done(label='Changes previewed'){queueMicrotask(()=>message(label+' · Sample data only'))}
  function review(title,description,action,accept=()=>done()){
    dialog(title,`<p>${description}</p><p class="sim">Preview only. Your game and save stay unchanged.</p>
      <div class="buttons">${button('close','Cancel')}${btn(action,()=>{overlay.close();accept()},'strong')}</div>`)
  }
  const btn=(text,fn,cls='minor',off=false,mark='')=>
    `<button type="button" class="${cls}" data-action="${on(fn)}"${mark?' data-control="'+mark+'"':''}${disabled(off)}>${text}</button>`
  const toggle=(key,label,checked=false,fn=null)=>
    `<label class="tick"><input type="checkbox" data-action="${on(value=>{s[key]=value;if(fn)fn(value)})}"${(s[key]??checked)?' checked':''}>${label}</label>`
  const choose=(key,label,values,initial=values[0],update=false)=>
    `<label class="row-control">${label}<select aria-label="${label}" data-action="${on(value=>{s[key]=value;if(typeof update==='function')update(value);else if(update)redraw()})}">${values.map(v=>`<option${(s[key]??initial)===v?' selected':''}>${v}</option>`).join('')}</select></label>`
  const num=(key,label,initial=0,max=2147483647,step=1,min=0)=>
    `<input aria-label="${label}" data-num="${key}" type="number" value="${s[key]??initial}" min="${min}" max="${max}" step="${step}" required>`
  const field=(label,control)=>`<label class="row-control">${label}${control}</label>`
  const pair=(label,val)=>`<div class="datum"><span>${label}</span><b>${val}</b></div>`
  function tabs(names,key='tab',cls='tabs',after={}){
    if(!names.includes(s[key]))s[key]=names[0]
    return `<nav class="${cls}" aria-label="${pageTitle(page)} sections">${names.map(name=>btn(name,()=>change({[key]:name,filter:'',...after},true),s[key]===name?'active':'')).join('')}</nav>`
  }
  const top=(left,right='')=>`<div class="toolbar">${left}${right}</div>`
  const searchBox=(placeholder='Name or ID')=>
    `<label class="search">${icon('search')}<input class="pod-filter" type="search" value="${escapeHtml(s.filter||'')}" aria-label="${placeholder}" placeholder="${placeholder}"><kbd>/</kbd></label>`
  const emptySelection='<p class="no-selection" hidden>Choose a matching result to continue.</p>'
  const selection=content=>'<div class="selection">'+content+'</div>'+emptySelection
  const compact=(...parts)=>'<div class="compact">'+parts.join('')+'</div>'
  const innerBack=(name,callback)=>btn(icon('back')+name,callback,'inner-back')
  const detailRows=rows=>rows.map(([label,value])=>pair(label,value)).join('')
  const blank='<p class="no-results" hidden>No matches. Try another name or ID.</p>'
  const panel=(title,content)=>`<section class="pane">${heading(title)}${content}</section>`
  const triple=(rail,body,inspector)=>`<div class="split triple"><div class="scroll rail">${rail}</div><div class="scroll middle">${body}</div><div class="scroll inspector">${inspector}</div></div>`
  const split=(left,right,cls='')=>`<div class="split ${cls}"><div class="scroll">${left}</div><div class="scroll inspector">${right}</div></div>`
  const actionBar=(text,controls)=>`<div class="command"><span>${text}</span><div>${controls}</div></div>`
  const primary=(label,fn,off=false,mark='')=>btn(label,fn,'strong',off,mark)
  const description=(name,sub='')=>`<span class="desc"><b>${name}</b>${sub?`<small>${sub}</small>`:''}</span>`
  const record=(content,fn,active=false,tag='')=>`<button type="button" class="record${active?' selected':''}" data-row="${tag}" data-action="${on(fn)}" aria-pressed="${active}">${content}${next}</button>`
  const meta=text=>`<span class="meta">${text}</span>`
  const bar=(value,max=100)=>`<progress value="${value}" max="${max}"></progress>`
  const backup='Bunker creates a backup before editing the save.'
  const liveNote=()=>playing()?'A save edit returns the game to its title screen.':backup
  const valid=()=>$$('.sheet input[type=number]').every(el=>el.reportValidity())
  const defaultOwned=(i,id=playerId(),route='costumes')=>{
    if(id>3||id<1||i<0)return false
    if(i<(route==='weapons'?20:31))return i<[31,16,5][id-1]&&[0,2,3,5,7,10,13,15,17,18,21,23,25,30].includes(i)
    return ((i*67+11*id)%101)<[36,15,3][id-1]
  }
  const sampleCostumes=Object.keys(catalog.costumes)
  const sampleWeapons=Object.keys(catalog.weapons)
  const series=Object.keys(catalog.memoirs)
  const currency=['Free gems','Paid gems']
  const materials=['Small Character Enhancement','Medium Character Enhancement','Large Character Enhancement','XL Character Enhancement','Dex. Character Enhancement','Str. Character Enhancement','Vit. Character Enhancement','Spd. Character Enhancement','Ruby','Emerald','Topaz','Karma Stone','Insignia of Skill','Large Wish Fragment','Medium Slab Fragment','Advanced Handbook']
  const consumables=['Gold','Medal','Rare Medal','Arena Coin','Gold Automata Medal','Silver Automata Medal','Dark Coin','Copper Automata Medal','Premium Summon Ticket','Premium Summon Ticket x10','Silver Premium Summon Ticket','★★★+ Premium Summon Ticket','Small Stamina Recovery','Medium Stamina Recovery','Large Stamina Recovery','Skip Ticket']
  const important=['Will','Hope','Prayer','Anger','Grief','Speech','A Dream of Speech','A Dream of Grief']

  function language(){
    const nav=tabs(['Game language','Loaded packs','Load a pack'],'tab','tabs',{selected:null})
    const packs=[
      ['English','en','Built in'],['Italiano','it','Global pack'],['Português','pt-BR','Global pack'],
      ['简体中文','zh-Hans','Loaded pack'],['Español','es','Loaded pack'],['한국어','ko','Loaded pack']
    ]
    s.local??=[3,4]
    const active=s.current??0
    const glyph=i=>`<span class="language-mark" lang="${packs[i][1]}">${['Aa','Àa','Ãã','文','Ññ','한'][i]}</span>`
    const mast=i=>`<div class="language-mast">${compass()}${glyph(i)}<div><span> ${packs[i][1]}</span><h3>${packs[i][0]}</h3></div></div>`
    const go=(tab,selected)=>change({tab,selected},true)
    const load=()=>go('Load a pack',5)
    const toolbar=top(nav,meta('Active · '+packs[active][1]))
    if(s.tab==='Load a pack'){
      const i=s.preview??5
      const [name,locale]=packs[i]
      const already=s.local.includes(i)
      const list=[5,4,3].map(j=>record(icon('files')+description('bunker-'+packs[j][1]+'.json',packs[j][0])+meta(s.local.includes(j)?'Loaded':'New'),()=>change({preview:j}),j===i)).join('')
      return toolbar+split(panel('Sample files',list),panel('Pack preview',mast(i)+pair('Locale',locale)+pair('Fallback','English')+pair('Status',already?'Already loaded':'Ready to load')))+
        actionBar('Sample packs only. No files are read.',btn('Cancel',()=>go('Game language',active))+primary('Load pack',()=>{
          s.local.push(i)
          go('Loaded packs',i)
          done('Pack added')
        },already))
    }
    const loaded=s.tab==='Loaded packs'
    const choices=loaded?s.local:[0,1,2,...s.local]
    const i=choices.includes(s.selected)?s.selected:choices.includes(active)?active:choices[0]
    const list=choices.map(j=>{
      const [name,id,source]=packs[j]
      return record(glyph(j)+description(name)+meta(id)+meta(j===active?'In use':loaded?'Local':source),()=>change({selected:j}),i===j)
    }).join('')||'<p>No local packs. Choose Load a pack to try a sample file.</p>'
    const detail=i===undefined?'<p>Additional languages appear here once loaded.</p>':
      mast(i)+pair('Locale',packs[i][1])+pair('Source',loaded?'bunker-'+packs[i][1]+'.json':packs[i][2])+
      (i===0?'<p>English is included with the global game files.</p>':'<p>Missing translations use the English text.</p>')
    const remove=()=>review('Remove language pack',`Remove ${packs[i][0]} from the local language list?`,'Remove',()=>{
      change({local:s.local.filter(j=>j!==i),selected:null})
      done('Pack removed')
    })
    return toolbar+split(panel(loaded?'Installed locally':'Available languages',list),panel('Language pack',detail))+
      actionBar(loaded&&i===active?'Switch language before removing this pack.':'Language packs require global game files.',
        (loaded?btn('Remove',remove,'minor danger',i===undefined||i===active):btn('Load a pack',load))+
        primary(loaded?'Use this pack':'Save',()=>{change({current:i});done('Language selected')},i===undefined||loaded&&i===active))
  }

  const modGroups={
    Quests:['Free stamina','Unlimited daily plays','Free skips','Reward multiplier','EXP multiplier'],
    'Items & shops':['Stamina items become gold','Premium tickets become gems','Unlimited shop stock','Lost Items give gems'],
    Summons:['No duplicate ★4','Medals become gems'],
    World:['Friends from the story','Play the story as'],
    Challenges:['Hard enemies','Weakness only','Slow skills'],
    Startup:['Skip splash screens and startup videos','Skip Mama’s daily news'],
    Interface:['Hide mission and gift counts','Hide Mama’s roulette button'],
    Camera:['Free camera']
  }
  function mods(){
    const nav=tabs(Object.keys(modGroups))
    const factors=Array.from({length:10},(_,i)=>'×'+(i+1))
    function preset(name){
      const comfort=['Free stamina',...modGroups['Items & shops'],...modGroups.Summons]
      for(const [group,keys] of Object.entries(modGroups)){
        if(['Camera','Startup','Interface'].includes(group))continue
        keys.forEach(k=>{
          const enabled=name==='Everything'&&group!=='Challenges'
          if(k.includes('multiplier'))s[k]=enabled||k==='Reward multiplier'&&name==='Comfort'?'×10':'×1'
          else if(k==='Hard enemies')s[k]='Off'
          else if(k==='Play the story as')s[k]='Original'
          else s[k]=enabled||name==='Comfort'&&comfort.includes(k)
        })
      }
      change({preset:name})
    }
    const roles=['Main character','Other story characters','Mama, Papa and Carrier']
    if(s.casting){
      const i=s.role??0, role=roles[i]
      const portrait=k=>k&&k!=='Original'?art(k,'','avatar'):icon('person')
      const left=roles.map((r,j)=>record(portrait(s[r])+description(r,s[r]||'Original'),()=>change({role:j,filter:''}),i===j)).join('')
      const right=['Original',...sampleCostumes].map(n=>record(portrait(n)+description(n),()=>change({[role]:n,preset:'Custom'}),n===(s[role]||'Original'))).join('')
      return top(innerBack('World',()=>change({casting:false,filter:''})),searchBox('Find an outfit'))+
        split(panel('Story characters',left),panel(role,right+blank),'even')+
        actionBar('Use the same outfit or set an exception per role.',btn('Reset story characters',()=>{
          for(const w of roles)delete s[w]
          change({filter:''})
        })+primary('Done',()=>change({casting:false,filter:''})))
    }
    const custom=()=>['Startup','Interface','Camera'].includes(s.tab)?redraw():change({preset:'Custom'})
    const inputs=modGroups[s.tab].map(name=>{
      if(name.includes('multiplier'))return choose(name,name,factors,'×1',custom)
      if(name==='Hard enemies')return choose(name,name,['Off','×1.5','×2','×3','×5'],'Off',custom)
      if(name==='Play the story as')return choose(name,name,['Original',...sampleCostumes],'Original',custom)
      const marks={'Free stamina':'Small Stamina Recovery','Unlimited daily plays':'Hope','Free skips':'Skip Ticket',
        'Stamina items become gold':'Gold','Premium tickets become gems':'Premium Summon Ticket','Unlimited shop stock':'Rare Medal','Lost Items give gems':'Free gems',
        'No duplicate ★4':'Guardian Traveler','Medals become gems':'Medal','Friends from the story':'Abstract Girl','Weakness only':'Ruby','Slow skills':'Insignia of Skill'}
      return toggle(name,(marks[name]?art(marks[name],'','tiny'):icon(s.tab==='Startup'?'film':'photo'))+'<span>'+name+'</span>',false,custom)
    }).join('')
    const onFor=group=>modGroups[group].some(k=>s[k]&&!['×1','Off','Original'].includes(s[k]))
    const paused=['Quests','Items & shops','Summons'].some(onFor)
    const customChoice=Object.keys(modGroups).some(k=>!['Startup','Interface','Camera'].includes(k)&&onFor(k))
    const chosen=s.preset||(customChoice?'Custom':'Original')
    const tracked=Object.values(modGroups).flat()
    const active=tracked.filter(k=>s[k]&&!['×1','Off','Original'].includes(s[k])).length
    const activeMarks=`<div class="active-mods">${arc(active,tracked.length,{size:6,center:'<b>'+active+'</b>'})}
      <div>${meta('Enabled · '+active+' / '+tracked.length)}${segments(active,tracked.length,tracked.length,0)}</div></div>`
    const hero=s['Play the story as']
    const banner=hero&&hero!=='Original'?`<div class="casting">${art(hero,'battle01','crop')}<div>${meta(catalog.costumes[hero][1])}<b>${hero}</b></div></div>`:''
    const skip=s['Skip splash screens and startup videos']
    const sequence=['Notice','Logos','Sound','Login movies','Tap to Start'].map((name,i)=>{
      const hidden=skip&&i<4
      const glyph=['book','pods','music','film','play'][i]
      return `<div class="${hidden?'skipped':i===4?'endpoint':''}">${icon(glyph)}<span>${name}</span><small>${hidden?'Skip':'Show'}</small></div>`
    }).join('')
    const noCounts=s['Hide mission and gift counts']
    const noRoulette=s['Hide Mama’s roulette button']
    const markers=[['Missions','book',6],['Gift Box','archive',12],['Roulette','clock','12h']]
      .map(([key,symbol,v],i)=>`<div class="${i===2&&noRoulette?'suppressed':''}"><span>${icon(symbol)}${(i<2?noCounts:noRoulette)?'':`<small>${v}</small>`}</span><b>${key}</b></div>`).join('')
    const extra={
      Interface:`<div class="hud-examples">${markers}</div><p>Only the shortcuts change. You can still claim missions and gifts. Gifts can expire.</p>`,
      Startup:`<div class="start-flow">${sequence}</div><p>${s['Skip Mama’s daily news']?'Daily news skipped. ':'Daily news on. '}Login bonuses and story movies stay available.</p>`,
      World:banner+btn('Choose for each character',()=>change({casting:true,filter:''},true)),
      Camera:(touchLayout?'':pair('Keyboard','F6')+pair('Turn with character','F7 / X')+pair('Fixed direction','F8 / Y'))+pair('Controller','Press both sticks')+pair('On screen','CAM')+'<p>Use CAM in a 3D scene. TURN keeps your angle to the character. FIXED keeps the view facing the same direction.</p>',
      Challenges:pair('Challenge bonus',paused?'Paused':onFor('Challenges')?'Active':'Off')+'<p>'+(paused?'Quests, Items & shops or Summons mods pause the bonus.':'Quest bonuses stack up to ×10.')+'</p>',
      Summons:'<p>These options change duplicate and medal rewards. Set the odds separately under Summon rates.</p>'
    }
    return top(nav)+split(panel(s.tab,inputs+(extra[s.tab]||'')),panel('Preset'+(chosen==='Custom'?' · Custom':''),
      activeMarks+['Original','Comfort','Everything'].map((n,i)=>record(description(n,['Play with the original rules','Eight changes including ×10 rewards','Rewards and EXP ×10, challenges off'][i]),()=>preset(n),chosen===n)).join('')))+
      actionBar(['Startup','Interface'].includes(s.tab)?'Next launch · All players':'Applies to every player on this device.',primary('Save mods',()=>done('Mods saved')))
  }

  const amounts=[10,30,50,100,3000], chances=[60,25,10,4.7,.3]
  function updateRates(){
    const draws=s.tab==='Summons'
    const four=Number(s.four??5),three=Number(s.three??15)
    const series=draws?[four,three,100-four-three]:chances.map((v,i)=>Number(s['wheel'+i]??v))
    const total=draws?series[2]:series.reduce((a,v)=>a+v,0)
    const good=draws?total>=-1e-9:Math.abs(total-100)<1e-8
    const valid=good&&$$('.sheet input[type=number]').every(el=>el.validity.valid)
    const pct=v=>Number(v.toFixed(2))+'%'
    $('#sum').classList.toggle('signal',!valid)
    $('#rateWarning').classList.toggle('signal',!valid)
    $('#sum').textContent=(draws?'★2 rate   ':'Total   ')+pct(total)
    $('#rateSave').disabled=!valid
    if(draws)$('[data-control="draw-chart"]').disabled=!valid
    $('#rateWarning').textContent=valid?(draws?'Takes effect on the next draw.':'Takes effect on the next spin.'):
      !good?(draws?'The combined rate cannot exceed 100%.':'All five chances must add to 100%.'):'Enter a valid value in each rate field.'
    const mean=amounts.reduce((n,v,i)=>n+v*(series[i]||0)/100,0)
    const center=valid?(draws?pct(total):Number(mean.toFixed(2))):'!'
    const sub=valid?(draws?'★2 rate':'gems / spin'):'Check rates'
    const label=i=>draws?['★★★★','★★★','★★'][i]:format(amounts[i])+' gems'
    const legend=series.map((v,i)=>`<div>${dot(i)}<span>${label(i)}</span><b>${pct(v)}</b>${rail(v,100,i)}</div>`).join('')
    $('#probability').innerHTML=ring(series,center,sub)+`<div class="odds-legend">${legend}</div>`
    if(!draws)$('#defaultRates').innerHTML=amounts.map((n,i)=>`<span>${format(n)} <b>${pct(chances[i])}</b></span>`).join('')
  }  // Independent base draws only. Step multipliers and guarantees are deliberately
  // outside this probability illustration.
  function drawStats(n,rate){
    const p=Math.max(0,Math.min(1,rate/100))
    const none=(1-p)**n,one=n*p*(1-p)**(n-1),many=Math.max(0,1-none-one)
    const pct=x=>(x*100).toFixed(1)+'%'
    const bars=[none,one,many].map((v,i)=>`<div class="frequency">${dot(i)}<span>${['None','Exactly one','Two or more'][i]}</span><b>${pct(v)}</b>${rail(v,1,i)}</div>`).join('')
    return `<div class="draw-forecast">${ring([none,one,many],pct(1-none),'At least one')}<div>${bars}</div></div>`+pair('Mean per '+n+' draws',(n*p).toFixed(2)+' × ★4')
  }
  function chanceCurve(n,rate){
    const x=k=>34+350*k/100
    const y=k=>147-130*(1-(1-rate/100)**k)
    const line=Array.from({length:101},(_,i)=>(i?'L':'M')+x(i)+' '+y(i)).join('')
    const labels=[0,25,50,75,100]
    return `<svg class="chance-curve" viewBox="0 0 400 176" role="img" aria-label="Cumulative probability of one or more four-star results">
      ${labels.map(v=>`<text x="26" y="${150-1.3*v}" text-anchor="end">${v}%</text><text x="${x(v)}" y="167" text-anchor="middle">${v}</text>
        <path d="M34 ${147-1.3*v}H384" stroke="var(--hair)" stroke-dasharray="3 3"/>`).join('')}
      <path d="${line}V147H34Z" fill="var(--ocean)" opacity=".16"/><path d="${line}" stroke="var(--ocean)" stroke-width="2" fill="none"/>
      <path d="M${x(n)} 147V${y(n)}H34" stroke="var(--gold)" stroke-dasharray="3 2" fill="none"/>
      <circle r="5" cx="${x(n)}" cy="${y(n)}" fill="var(--gold)" stroke="var(--paper)" stroke-width="1.4"/></svg>`
  }
  function drawSeries(){
    const n=s.draws||20,p=Number(s.four??5)
    const slide=`<label class="level-slider"><b id="draw-text">${n} draws</b><input type="range" min="1" max="100" aria-label="Number of draws" data-draws value="${n}"><span>100</span></label>`
    const left=panel('Chance of at least one ★4',`<div id="chance-line">${chanceCurve(n,p)}</div>`+slide)
    const right=panel('Four-star results',`<div id="draw-plot">${drawStats(n,p)}</div><p>Independent draws at the base rate. Guarantees and step bonuses are excluded.</p>`)
    return top(innerBack('Summons',()=>change({drawChart:false})),meta('Base rate · '+p+'%'))+split(left,right,'even series-view')+
      actionBar('Probability preview',btn('10 draws',()=>change({draws:10}))+btn('50 draws',()=>change({draws:50}))+primary('100 draws',()=>change({draws:100})))
  }
  function updateDraws(el){
    const n=s.draws=+el.value,p=Number(s.four??5)
    $('#draw-text').textContent=n+' draws'
    $('#chance-line').innerHTML=chanceCurve(n,p)
    $('#draw-plot').innerHTML=drawStats(n,p)
  }
  function gacha(){
    if(s.drawChart)return drawSeries()
    const toolbar=top(tabs(['Summons','Special Gift Roulette']),'<b class="total" id="sum" aria-live="polite"></b>')
    const rate=(k,label,val,step=.1)=>field(label,num(k,label,val,100,step,k==='four' ? .1 : 0))
    const graph='<div id="probability" class="odds-graph"></div>'
    const draws=s.tab==='Summons'
    let body
    if(draws){
      const presets=[['Default',5,15,35],['Generous',15,30,35],['Featured first',10,15,100]]
      const presetsBar=compact(...presets.map(([name,four,three,feature])=>btn(name,()=>change({four,three,feature,share4:40,share3:33.33,step:true,guarantee:feature===100?'★4':'★3 or higher'}),'minor'+((Number(s.four??5)===four&&Number(s.three??15)===three&&Number(s.feature??35)===feature)?' active':''))))
      body=split(panel('Draw rates',rate('four','★4 rate (%)',5)+rate('three','★3 rate (%)',15)
        +rate('share4','Costumes in ★4 (%)',40,'any')+rate('share3','Costumes in ★3 (%)',33.33,'any')+rate('feature','Featured share (%)',35,1)),
        panel('Probability',graph+presetsBar+choose('guarantee','10-draw guarantee',['★3 or higher','★4'])+toggle('step','Raise ★4 on steps 1, 3 and 5',true)),'even odds')
    }else{
      body=split(panel('Chance per reward',amounts.map((n,i)=>`<div class="reward-field">${art('Free gems','','token')}${rate('wheel'+i,format(n)+' gems (%)',chances[i])}</div>`).join('')),
        panel('Expected value',graph+'<div class="instrument">Default chances by reward</div><div id="defaultRates"></div>'+btn('Restore defaults',()=>{amounts.forEach((n,i)=>delete s['wheel'+i]);redraw()})),'even odds roulette')
    }
    queueMicrotask(()=>{if($('#sum'))updateRates()})
    return toolbar+body+actionBar('<span id="rateWarning"></span>',(draws?btn('Draw chart',()=>{if(valid())change({drawChart:true})},'minor',false,'draw-chart'):'')+`<button id="rateSave" class="strong" data-action="${on(()=>{if(valid())done('Rates saved')})}">Save</button>`)
  }

  // Dates in the catalog are original UTC timestamps, offset from global launch.
  const calendarKinds=['summon','event','shop','arena']
  const calendarLabels=['Summons','Events','Shops','Arena']
  const daySeconds=86400, fullLoop=144*7*daySeconds
  const rowsOfTime=calendarBook.events.map(([kind,name,start,end,artwork],i)=>({
    kind,name:visual.label(name.replaceAll('\\n',' ')),start,end,artwork,i,c:calendarKinds.indexOf(kind)
  }))
  const timeNow=()=>s.now??(78*daySeconds)
  const weekOf=time=>Math.max(1,Math.min(144,Math.floor(time/(daySeconds*7))+1))
  const dayText=(t,year=false)=>new Date((s.dates==='Replay dates'?(s.replayBase??Date.UTC(2026,8,23,2)):Date.UTC(2021,6,28,2))+t*1000)
    .toLocaleDateString('en-GB',{timeZone:'UTC',day:'numeric',month:'short',year:year?'numeric':undefined})
  const dateSpan=e=>dayText(e.start)+' – '+(e.end>=fullLoop?'End of loop':dayText(e.end))
  const currentAt=when=>rowsOfTime.filter(e=>e.start<=when && e.end>when)
  const during=(from,to)=>rowsOfTime.filter(e=>e.start<to && e.end>from)
  const byFamily=list=>calendarKinds.map(k=>list.filter(e=>e.kind===k).length)
  const shortTitle=e=>e.name.replace(/ Summons$/,'')
  const calendarArt=e=>catalog.timelineArt[e.i]||e.artwork
  const isBanner=key=>!!key&&!/^(?:gem|consumable\d+|e-\d+)$/.test(key)
  function eventImage(e,cls=''){
    const key=calendarArt(e)
    if(isBanner(key))return art(key,cls==='mini-event'?'':'wide','banner-art '+cls)
    if(key)return art(key,'',(key.startsWith('e-')?'poster-event ':'plain-event ')+cls)
    // Dates without an image use the calendar navigation symbol.
    return `<span class="calendar-symbol ${cls}">${icon(e.kind==='shop'?'files':'calendar')}</span>`
  }
  function bannerInfo(e){
    if(!e)return '<p class="note">No events in this window.</p>'
    const t=timeNow()
    const status=e.end<=t?'Closed':e.start>t?'Opens in '+Math.ceil((e.start-t)/daySeconds)+'d':e.end>fullLoop?'Open':'Ends in '+Math.ceil((e.end-t)/daySeconds)+'d'
    const elapsed=Math.max(0,Math.min(t,e.end)-e.start)
    return `<div class="event-focus cornered${isBanner(calendarArt(e))?'':' plain'}">${isBanner(calendarArt(e))?'':compass()}${eventImage(e)}</div>
      <div class="focus-caption"><h3 data-time-row="${e.i}">${e.name}</h3><span>${dot(e.c)} ${dateSpan(e)} · ${status}</span>${rail(elapsed,e.end-e.start,e.c)}</div>`
  }
  function gantt(e,from,to){
    const x=t=>Math.max(0,Math.min(400,400*(t-from)/(to-from)))
    const left=x(e.start),right=x(e.end),mid=x(timeNow())
    return `<svg class="event-track" viewBox="0 0 400 36" preserveAspectRatio="none" aria-hidden="true">
      <path d="M0 18H400" stroke="var(--hair)"/>
      ${Array.from({length:7},(_,i)=>`<path d="M${i*400/6} 0v36" stroke="var(--hair)" stroke-width=".9" stroke-dasharray="2 2"/>`).join('')}
      <rect x="${left}" y="9" width="${Math.max(right-left,1.4)}" height="18" fill="${visual.ink[e.c]}" opacity=".77"/>
      ${e.start>=from?`<path d="M${left} 7v22" stroke="${visual.ink[e.c]}" stroke-width="2"/>`:''}
      ${timeNow()>=from&&timeNow()<to?`<path d="M${mid} 0v36" stroke="currentColor" stroke-width="1.6"/><path d="M${mid-4} 0h8l-4 5Z" fill="currentColor"/>`:''}
      </svg>`
  }
  // The calendar heatmap counts intervals that touch each week, including
  // events already in progress at the start of the week.
  const weekly=Array.from({length:144},(_,index)=>{
    const from=index*7*daySeconds,to=from+7*daySeconds
    return {from,to,list:during(from,to)}
  })
  function weekMap(){
    const options=['All',...calendarLabels],filter=s.mapKind||'All'
    const current=weekOf(timeNow()),selected=s.mapWeek||current
    const byKind=week=>week.list.filter(e=>filter==='All'||filter===calendarLabels[e.c])
    const activity=weekly.map(w=>byKind(w).length)
    const max=Math.max(...activity,1)
    const cells=activity.map((n,i)=>{
      const number=i+1,chosen=number===selected
      const detail=`Week ${number} · ${dayText(weekly[i].from,true)} · ${n} intervals`
      return `<button class="week-cell heat-${Math.ceil(n/max*5)}${chosen?' chosen':''}${number===current?' now':''}" title="${detail}" aria-pressed="${chosen}" aria-label="${detail}" data-action="${on(()=>change({mapWeek:number}))}">${number}</button>`
    }).join('')
    const legend=`<div class="heat-key"><span>Week ${current} now</span><span>Fewer</span>${[0,1,2,3,4,5].map(i=>`<i class="heat-${i}"></i>`).join('')}<span>More</span></div>`
    const frame=weekly[selected-1],list=byKind(frame)
    const counts=byFamily(list)
    const chart=`<div class="week-detail">${ring(counts,list.length,'This week')}<div>${counts.map((n,i)=>`<div class="weekly-count">${dot(i)}${calendarLabels[i]} <b>${n}</b></div>`).join('')}</div></div>`
    const feature=list.find(e=>e.artwork)||list.find(e=>e.kind==='event')||list[0]
    const detail=panel('Week '+selected+' · '+dayText(frame.from,true),chart+(feature?`<div class="event-mini">${eventMini(feature)}</div>`:'<p>No intervals in this group.</p>'))
    const left=panel('Original calendar · 144 weeks',`<div class="heat-cells">${cells}</div>`+legend)
    const back=()=>change({step:null,filter:'',at:null},true)
    const inspect=()=>change({tab:'Timeline',step:null,at:frame.from,kind:filter,zoom:'2 weeks',event:feature?.i},true)
    return top(innerBack('Calendar',back),choose('mapKind','Show',options,'All',true))+split(left,detail,'weekly-map')+
      actionBar('Busiest week · '+(activity.indexOf(max)+1)+'  /  '+max+' intervals',btn('See timeline',inspect)+
        primary('Review jump',()=>change({step:'jump',jump:selected,filter:'',at:null},true),selected<=current))
  }
  function calendarTimeline(nav){
    const now=timeNow(),zoom=s.zoom||'6 weeks'
    const length=({'2 weeks':14,'6 weeks':42,'3 months':92})[zoom]
    const from=s.at??Math.max(0,now-daySeconds*(length===14?2:7)),to=Math.min(fullLoop,from+daySeconds*length)
    const options=['All',...calendarLabels]
    const data=during(from,to).filter(e=>!s.kind||s.kind==='All'||calendarLabels[e.c]===s.kind)
      .sort((a,b)=>Math.max(a.start,from)-Math.max(b.start,from)||a.c-b.c||a.end-b.end)
    const current=data.find(e=>e.i===s.event)||data.find(e=>e.artwork&&e.start<=now&&now<e.end)||data.find(e=>e.artwork)||data[0]
    const scale=`<div class="time-axis"><span class="instrument">Week ${weekOf(s.at??now)} · ${data.length} entries</span>
      <div>${[0,.333,.667,1].map(x=>`<span>${dayText(from+(to-from)*x)}</span>`).join('')}</div></div>`
    const rows=data.map(e=>btn(`<span data-time-row="${e.i}" title="${e.name}">${dot(e.c)}<span>${shortTitle(e)}</span></span>${gantt(e,from,to)}`,()=>change({event:e.i}),'time-line'+(current===e?' focused':''))).join('')
    return nav+split(`<div class="time-tools">${choose('zoom','Range',['2 weeks','6 weeks','3 months'],zoom,true)}${choose('kind','Show',options,'All',()=>change({event:null,feature:0},true))}</div>`+scale+rows+
      (data.length?'':'<p class="note">No entries in this range.</p>'),panel(current?calendarLabels[current.c]:'Timeline',bannerInfo(current)),'timesplit')+
      actionBar(s.at==null?'Today · '+dayText(now,true):'Week '+weekOf(s.at)+' preview',btn('Week map',()=>change({step:'map',at:null},true))+btn('Jump to…',()=>change({step:'jump',filter:'',jump:Math.min(144,weekOf(now)+1)},true), 'minor',weekOf(now)===144)+primary('Next update',()=>change({step:'next'},true)))
  }
  function eventMini(e){
    return `<span class="av-event-key" data-time-row="${e.i}">${eventImage(e,'mini-event')}</span>${description(shortTitle(e),dateSpan(e))}`
  }
  function upcoming(now){
    const times=rowsOfTime.flatMap(e=>[e.start,e.end]).filter(t=>t>now)
    return Math.min(fullLoop,now+Math.max(1,Math.ceil((Math.min(...times)-now)/daySeconds))*daySeconds)
  }
  function jumpSummary(target){
    const now=timeNow()
    if(!(target>now&&target<=fullLoop))return '<p>Pick a later week within this loop.</p>'
    const paid=rowsOfTime.filter(e=>e.kind==='arena'&&e.start<=now&&e.end>now&&e.end<=target)
    const missed=rowsOfTime.filter(e=>e.start>now&&e.end<=target)
    const open=currentAt(target),counts=byFamily(open)
    return panel('Week '+weekOf(target)+' · '+dayText(target,true),`<div class="week-detail">${ring(counts,open.length,'Open')}<div>${counts.map((n,i)=>`<div class="weekly-count">${dot(i)}${calendarLabels[i]} <b>${n}</b></div>`).join('')}</div></div>`+
      pair('Days skipped',Math.floor((target-now)/daySeconds))+pair('Missed intervals',missed.length)+pair('Arena rewards',paid.map(e=>e.name.replace('Arena ','')).join(', ')||'None'))
  }
  function updateJump(){
    const preview=$('#jump-preview'),field=$('[data-num="jump"]')
    if(!preview||!field)return
    const valid=field.checkValidity()
    preview.innerHTML=jumpSummary(valid?(Number(field.value)-1)*7*daySeconds:0)
    $('.sheet .command .strong').disabled=!valid
    for(const r of $$('.week-result'))r.classList.toggle('selected',valid&&r.dataset.week===field.value)
  }
  function travel(to){
    const restart=to===fullLoop
    review(restart?'Begin a new loop':'Advance calendar',`Continue to ${restart?'the next loop':'week '+weekOf(to)+' · '+dayText(to,true)}? Availability and daily rewards may change.`,'Advance',()=>{
      change({now:restart?72000:to,at:null,step:null,filter:'',event:null,jump:null,feature:0},true)
      done('Calendar advanced')
    })
  }
  function scheduleJump(){
    const now=timeNow(),week=weekOf(now)
    const later=Array.from({length:144-week},(_,j)=>week+j+1)
    const number=Number(s.jump??later[0])
    const target=(number-1)*7*daySeconds
    const results=later.map(n=>{
      const from=(n-1)*7*daySeconds
      const open=currentAt(from)
      const main=open.findLast(e=>e.artwork)||open.findLast(e=>e.kind==='event')||open[0]
      const key=escapeHtml(open.map(e=>e.name).join(' '))
      return `<button class="record week-result${n===number?' selected':''}" data-week="${n}" data-row="${n} ${key}" data-action="${on(()=>change({jump:n}))}">
        ${meta('W'+twoDigits(n))}${main?eventImage(main,'mini-event'):''}${description(main?shortTitle(main):'No events',dayText(from,true))}${meta(open.length+' open')}</button>`
    }).join('')
    const toolbar=top(compact(innerBack('Calendar',()=>change({step:null,filter:''},true)),field('Jump to week',num('jump','Week',later[0],144,1,week+1))),searchBox('Week or event'))
    return toolbar+split(results+blank,`<div id="jump-preview">${jumpSummary(target)}</div>`,'timesplit jumping')+
      actionBar('Forward only · Current week '+week,primary('Review jump',()=>{if(valid())travel((Number(s.jump??later[0])-1)*7*daySeconds)},!(number>week&&number<=144&&Number.isInteger(number))))
  }
  function scheduleNext(){
    const now=timeNow(),target=s.step==='week'?Math.min(fullLoop,now+daySeconds*7):upcoming(now)
    const opens=rowsOfTime.filter(e=>e.start>now&&e.start<=target)
    const closes=rowsOfTime.filter(e=>e.end>now&&e.end<=target)
    const block=(name,rows)=>panel(name+' · '+rows.length,rows.map(e=>`<div class="event-mini">${eventMini(e)}</div>`).join('')||'<p>No changes in this group.</p>')
    return top(innerBack('Calendar',()=>change({step:null},true)),meta((s.step==='week'?'Next week':'Next update')+' · '+dayText(target,true)))+
      split(block('Opening',opens)+block('Closing',closes),jumpSummary(target),'timesplit jumping')+
      actionBar('Today · '+dayText(now,true),primary(target===fullLoop?'Next loop':'Advance',()=>travel(target)))
  }
  function calendarSchedule(nav){
    const now=timeNow(),week=weekOf(now)
    const open=currentAt(now).sort((a,b)=>a.end-b.end||a.c-b.c)
    const dest=e=>change({tab:'Timeline',kind:'All',event:e.i,filter:'',at:null},true)
    const intro=`<div class="calendar-now">${arc(week,144,{ticks:true,size:5,center:`<b>${week}</b>`})}<div><span class="instrument">Week ${week} of 144</span><h3>${dayText(now,true)}</h3>${segments(week,144,36)}</div></div>`
    const settings=choose('speed','Speed',['Real time','2×','3.5×','7×'],'Real time',true)+choose('dates','Dates',['Original dates','Replay dates'],'Original dates',true)
    const list=open.map(e=>record(eventMini(e)+meta(Math.ceil((e.end-now)/daySeconds)+'d'),()=>dest(e))).join('')
    const toolbar=compact(btn('Next day',()=>travel(Math.min(fullLoop,now+daySeconds))),btn('Next week',()=>change({step:'week'},true)),btn('Jump to…',()=>change({step:'jump',jump:Math.min(week+1,144),filter:''},true),'minor',week===144))
    return nav+split(panel('Open · '+open.length+'   /   Time left',list),panel('Original calendar',intro+settings+toolbar),'even calendar-live')+
      actionBar('Stamina and daily missions use normal time.',btn('Week map',()=>change({step:'map',at:null},true))+btn('Save schedule',()=>done('Schedule previewed'))+primary('Next update',()=>change({step:'next'},true)))
  }
  const patchFamilies=Object.keys(calendarBook.families)
  const familyRows=key=>calendarBook.families[key]
  const familySize=key=>familyRows(key).length
  const defaultsFor=(key,mode)=>mode===0?familyRows(key).map((row,i)=>i):mode===1?[]:[...(s.picks?.[key]??(key==='Summons'?[0,2]:[]))]
  function familySummary(mode=s.preset||0){
    const counts=patchFamilies.map(k=>defaultsFor(k,mode).length)
    const sum=counts.reduce((n,a)=>n+a,0)
    const rows=counts.map((n,i)=>`<div class="family-count"><span>${dot(i)}${patchFamilies[i]}</span>${rail(n,familySize(patchFamilies[i]),i)}<b>${n} / ${familySize(patchFamilies[i])}</b></div>`).join('')
    return `<div class="patch-stats">${ring(counts,sum,'Open')}<div>${rows}</div></div>`
  }
  function patchConfig(mode=s.preset||0){
    let config={}
    for(const key of patchFamilies){
      const picks=defaultsFor(key,mode),all=familyRows(key)
      const type=picks.length===0?'none':picks.length===all.length?'all':'choose'
      config[key.toLowerCase()]={mode:type,ids:type==='choose'?picks.map(index=>all[index][0]):[]}
    }
    config.shops={summons:mode===2?(s.shop0??true):true,record:mode===2?(s.shop1??true):true}
    return config
  }
  function draftConfig(value){
    try{
      const o=JSON.parse(value)
      if(typeof o?.shops?.record!=='boolean'||typeof o?.shops?.summons!=='boolean')return null
      const picks={}
      for(const f of patchFamilies){
        const entry=o[f.toLowerCase()],rows=familyRows(f)
        if(!['all','none','choose'].includes(entry?.mode)||!Array.isArray(entry.ids))return null
        const indices=[...new Set(entry.ids.map(id=>rows.findIndex(row=>row[0]===id)))]
        if(indices.includes(-1))return null
        picks[f]=entry.mode==='choose'?indices:defaultsFor(f,entry.mode==='all'?0:1)
      }
      return {picks,shop0:o.shops.summons,shop1:o.shops.record,preset:2}
    }catch{return null}
  }
  function checkDraft(value){
    s.draft=value
    const ok=draftConfig(value)
    $('#patch-issue').textContent=ok?'Valid family and shop choices':'Check the JSON, modes and item IDs.'
    $('.sheet .command .strong').disabled=!ok
  }
  function contentAdvanced(){
    const text=s.draft??JSON.stringify(patchConfig(),null,2)
    const apply=()=>{
      const patch=draftConfig(s.draft??text)
      if(patch)change({...patch,step:'review',draft:null},true)
    }
    const toolbar=top(innerBack('Review',()=>change({step:'review',draft:null},true)),meta('Advanced · Choice preview'))
    const edit=`<textarea id="patch-text" aria-label="Content choices in JSON" spellcheck="false">${escapeHtml(text)}</textarea>`
    const details=panel('Before editing',familySummary()+`<p>Each family accepts all, none or choose. Choose uses a list of item IDs from Custom banners.</p><p id="patch-issue" class="note" aria-live="polite">Valid family and shop choices</p>`)
    return toolbar+split(edit,details,'even json-pane')+actionBar('Edits affect the sample configuration.',btn('Reset',()=>change({draft:null}))+primary('Apply choices',apply,!draftConfig(text)))
  }
  const totalOptions=patchFamilies.reduce((sum,k)=>sum+familySize(k),0)
  const patchNames=['Everything open','Story only','Custom banners']
  const stockFor=mode=>Object.fromEntries(patchFamilies.map(k=>[k,defaultsFor(k,mode)]))
  const currentManual=()=>s.applied?.mode??0
  const contentLabel=()=>s.calendar?'Follow the calendar':s.awaiting?'Choose content':patchNames[currentManual()]
  const menuReturn=()=>change({tab:'Content',step:null,draft:null,filter:'',at:null},true)
  const contentTop=(title,back=menuReturn,right='')=>top(compact(innerBack('Content',back),meta(title)),right)
  const flyers=(list,cls='')=>`<span class="banner-shelf ${cls}">${list.map(v=>art(v,'','banner-art')).join('')}</span>`
  const bannerKeys=['limited_489','limited_34','limited_498','limited_50']
  function openManual(key){
    const edit=()=>{
      const saved=s.applied
      const active=saved?.picks||stockFor(0)
      change({tab:'Content',step:key,preset:key==='all'?0:2,calendar:false,filter:'',family:'Summons',selectedCard:0,
        picks:structuredClone(active),shop0:saved?.shop0??true,shop1:saved?.shop1??true,draft:null,onlyChosen:false},true)
    }
    if(s.calendar){
      review('Stop following the calendar?',`This stops the 144-week loop. Choose your content and apply it separately. Starting the calendar again begins at launch week.`,'Stop calendar',()=>{s.awaiting=true;edit()})
    }else edit()
  }
  function activityThumb(){
    const counts=weekly.map(w=>w.list.length),max=Math.max(...counts)
    return `<svg viewBox="0 0 292 104" class="week-thumb" aria-label="144 weeks of calendar activity" role="img">${counts.map((count,i)=>{
      const x=(i%18)*16+3,y=Math.floor(i/18)*13+2
      return `<rect x="${x}" y="${y}" width="13" height="10" fill="currentColor" opacity="${(.16+.84*count/max).toFixed(2)}"/>`
    }).join('')}</svg>`
  }
  function contentModes(){
    const time=s.calendar?timeNow():273600,week=weekOf(time)
    const saved=s.applied?.picks
    const selected=saved?patchFamilies.reduce((n,f)=>n+saved[f].length,0):totalOptions
    const manual=!s.calendar&&!s.awaiting
    const modeArt=[
      flyers(['limited_498','limited_34','limited_50'],'fan-shelf'),
      `<span class="choice-stack">${bannerKeys.map((k,i)=>`<span class="${[0,3].includes(i)?'marked':''}">${art(k,'','banner-art')}<i>${[0,3].includes(i)?'✓':''}</i></span>`).join('')}</span>`,
      `<span class="week-preview"><span>W 01</span><span>144 WEEKS</span>${activityThumb()}</span>`
    ]
    const cases=[
      ['Everything open','All 155 summon banners and 110 events, with their medal shops.','Review everything',manual&&currentManual()===0,()=>openManual('all')],
      ['Custom banners','Choose individual summons and events. Set the shops or keep only the story.','Choose banners',manual&&currentManual()!==0,()=>openManual('custom')],
      ['Follow the calendar','Replay the original schedule. Events, summons and shops open and close over time.',s.calendar?'Week '+week+' · View schedule':'Preview calendar',s.calendar,()=>change({tab:s.calendar?'Schedule':'Content',step:s.calendar?null:'start',filter:'',at:null},true)]
    ]
    const cards=cases.map(([title,note,call,live,go],i)=>btn(
      `<span class="choice-art cornered">${modeArt[i]}</span>
      <span class="choice-heading"><b>${title}</b>${live?'<small>Active</small>':''}</span>
      <span class="choice-copy">${note}</span><span class="choice-call">${call}${next}</span>`,
      go,'mode-card '+(live?'live':'')+' option-'+i,false,'content-'+['all','custom','calendar'][i])).join('')
    const now=s.calendar?'Week '+week+' of 144 · '+currentAt(time).length+' open':s.awaiting?'Calendar off · Apply your selection':currentManual()===0?'All '+totalOptions+' entries open':contentLabel()+' · '+selected+' open'
    const reset=()=>review('Start a new day','Reset daily quests, missions, shop stock, free summons, cheers and login rewards. The game closes. Weekly limits stay unchanged.','Start a new day')
    const calendarControls=()=>review('Turn off the calendar?','The loop stops. Choose your content and apply it to replace the current schedule.','Turn off',()=>change({calendar:false,awaiting:true}))
    return top(heading('Choose how content opens'),meta(now))+
      `<div class="mode-menu">${cards}</div>`+
      actionBar('Story and permanent quests stay available.',btn('Previous versions',()=>change({tab:'Previous versions'},true))+
        btn('Original file',()=>change({tab:'Original file'},true))+btn(s.calendar?'Turn off calendar':'Start a new day',s.calendar?calendarControls:reset))
  }
  function startCalendar(){
    const initial=273600,opening=currentAt(initial)
    const artList=opening.filter(e=>e.artwork).map(e=>e.artwork).slice(0,3)
    const chart=`<div class="first-week cornered">${flyers(artList.length===3?artList:['limited_45','limited_34','limited_50'],'fan-shelf')}<span>Week 01 / 144</span></div>`
    const dates=pair('Starts','12 Dec 2026')+pair('Original date','31 Jul 2021')+pair('Loop ends at 1×','12 Sep 2029')
    const changes=[
      ['calendar','Events, summons and shops','Only the current ones are open. Event medals expire when their shop closes.'],
      ['Shard (Automata Crossover)','Summon shards','Leftover shards convert to medals soon after their summon ends.'],
      ['Arena Coin','Arena and monthly passes','Rewards arrive when a season or pass ends.'],
      ['Abstract Hunter','Your progress stays','Keep characters, equipment, items and story progress.']
    ]
    const notes=changes.map(([k,h,n])=>`<div class="start-rule">${k==='calendar'?icon(k):art(k,'','token')}${description(h,n)}</div>`).join('')
    const go=()=>review('Start the original calendar?','The schedule resets to launch week. Manual selections pause. A running game returns to the title screen. Otherwise, the change starts on your next Deploy.','Start calendar',()=>{
      change({tab:'Schedule',calendar:true,awaiting:false,now:initial,replayBase:Date.UTC(2026,11,9,2),speed:'Real time',dates:'Original dates',loop:1,kind:'All',filter:'',step:null,at:null,event:null},true)
      done('Calendar started at week 1')
    })
    return contentTop('Follow the calendar',menuReturn,meta('Original schedule · 144 weeks'))+
      split(panel('Launch week',chart+dates),panel('What changes',notes),'even calendar-invite')+
      actionBar('Starts at the title screen or on your next Deploy.',btn('Cancel',menuReturn)+primary('Start calendar',go,false,'calendar-start'))
  }
  function patchShops(mode){
    const cfg=patchConfig(mode)
    return pair('Summon medal shops',cfg.shops.summons&&cfg.summons.mode!=='none'?'Open':'Closed')+
      pair('Record medal shops',cfg.shops.record&&cfg.record.mode!=='none'?'Open':'Closed')
  }
  function applyManual(mode){
    if(s.calendar)return
    const picks=stockFor(mode),cfg=patchConfig(mode)
    const count=Object.values(picks).reduce((n,v)=>n+v.length,0)
    const type=count===totalOptions&&cfg.shops.summons&&cfg.shops.record?0:count===0?1:2
    const saved={mode:type,picks,shop0:cfg.shops.summons,shop1:cfg.shops.record}
    review('Apply '+patchNames[type].toLowerCase()+'?',`${picks.Summons.length} summon banners and ${count-picks.Summons.length} events will be open. Bunker backs up the current master data before rebuilding it.`,'Apply',()=>{
      s.history=[s.applied||{mode:0,picks:stockFor(0),shop0:true,shop1:true},...(s.history||[])].slice(0,5)
      s.applied=structuredClone(saved)
      s.awaiting=false
      menuReturn()
      done('Content applied')
    })
  }
  function everythingOpen(){
    const cover=`<div class="ever-cover cornered">${flyers(['limited_498','limited_489','limited_50'],'fan-shelf')}</div>`
    const left=panel('All banners and events',cover+
      '<p>Keep every configured event and summon open together. Both types of medal shop are included.</p>')
    const right=panel('After applying',familySummary(0)+patchShops(0))
    return contentTop('Everything open',menuReturn,meta('No calendar'))+split(left,right,'even all-open')+
      actionBar('Story, character quests and permanent chapters remain open.',btn('Customize',()=>openManual('custom'))+primary('Apply everything',()=>applyManual(0)))
  }
  const optionInfo=(family,id)=>calendarBook.contents[family.toLowerCase()+'-'+id]||[[],'',[]]
  const sumChosen=()=>patchFamilies.reduce((n,k)=>n+defaultsFor(k,2).length,0)
  function itemDetail(family,index){
    const [id,name,banner]=familyRows(family)[index]
    const [codes,summary,prizes]=optionInfo(family,id)
    const reward=key=>{
      const [sub,title,starsN,type]=calendarBook.prizes[key]
      return `<div class="prize-line">${art(key,'','avatar')}<span><b>${escapeHtml(title)}</b><small>${escapeHtml(sub)} ${stars(starsN)}</small></span></div>`
    }
    const header=`<div data-pick-family="${family}" data-event-id="${id}" class="picker-caption"><b>${escapeHtml(name)}</b>${meta('#'+id)}</div>`
    const text=summary?`<div class="chapter-summary">${escapeHtml(summary.replace(': ',' · '))}</div>`:''
    const rewards=prizes.map(([key,label,count,type,id])=>`<div class="bonus-line" data-reward="${type}-${id}">${art(key,'','tiny')}<span>${escapeHtml(label)}</span><b>×${format(count)}</b></div>`).join('')
    const img=banner?`<div class="prize-poster cornered">${art(banner,'wide','banner-art')}</div>`:''
    const count=+summary.split(' ')[0]
    const quest=count?`<div class="quest-sum">${!banner?art('e-'+id,'','event-poster'):''}${arc(count,count,{center:`<b>${count}</b>`,ticks:true})}<span>${text}${segments(count,Math.max(40,count),20,2)}</span></div>`:''
    const inners=codes.length?heading('Contains · '+codes.length)+`<div class="prize-grid">${codes.map(reward).join('')}</div>`:''
    return header+img+quest+(rewards?heading('First clear')+rewards:'')+inners+
      (!codes.length&&!rewards&&!summary?'<p class="note">No linked reward data for this entry.</p>':'')
  }
  function customContent(){
    s.preset=2
    s.picks??=stockFor(0)
    s.family??='Summons'
    const family=s.family,rows=familyRows(family),chosen=defaultsFor(family,2)
    const variants=patchFamilies.map((key,i)=>{
      const n=defaultsFor(key,2).length
      return btn(`<span>${key}</span><small>${n}/${familySize(key)}</small>${segments(n,familySize(key),12,i)}`,()=>change({family:key,filter:'',selectedCard:0,onlyChosen:false},true),'pick-tab'+(family===key?' current':''),false,'family-'+key.toLowerCase())
    }).join('')
    const nav=`<nav class="pick-tabs" aria-label="Content families">${variants}</nav>`
    const alter=(ids,more={})=>change({picks:{...s.picks,[family]:ids},draft:null,...more})
    const selectOne=i=>alter(chosen.includes(i)?chosen.filter(x=>x!==i):[...chosen,i],{selectedCard:i})
    const needle=(s.filter||'').trim().toLowerCase()
    const available=rows.map(([id,name,key],i)=>{
      const [contents,,rewards]=optionInfo(family,id)
      const names=[...contents.map(c=>calendarBook.prizes[c].slice(0,2).join(' ')),...rewards.map(r=>r[1])].join(' ')
      return {id,name,key,i,names}
    }).filter(v=>(!s.onlyChosen||chosen.includes(v.i))&&(!needle||[v.id,v.name,v.names].join(' ').toLowerCase().includes(needle)))
    const current=available.find(v=>v.i===s.selectedCard)??available[0]
    const tools=`<div class="pick-actions">${btn('All',()=>alter(rows.map((r,i)=>i)),'minor',chosen.length===rows.length)}
      ${btn('None',()=>alter([]),'minor',!chosen.length)}
      ${btn('Choose',()=>change({onlyChosen:false}),'minor'+(s.onlyChosen?'':' pressed'))}
      ${btn('Selected · '+chosen.length,()=>change({onlyChosen:true}),'minor'+(s.onlyChosen?' pressed':''))}
      ${meta(available.length+' shown')}</div>`
    const entries=available.map(({id,name,key,i})=>{
      const active=chosen.includes(i)
      const [codes,summary]=optionInfo(family,id)
      const label=escapeHtml(name.replaceAll('\\n',' '))
      const artCode=key||'e-'+id
      const photo=key?art(key,'','banner-art'):art(artCode,'','event-poster')
      const info=key?'':`<small>${escapeHtml(summary.split(':')[0]||family)} · #${id}</small>`
      return `<div data-pick-family="${family}" data-event-id="${id}" class="banner-tile ${active?'picked':''} ${current.i===i?'looking':''}">
        <button type="button" class="content-focus" aria-label="Inspect ${label}" aria-pressed="${current.i===i}" data-action="${on(()=>change({selectedCard:i}))}">
          ${photo}<span>${label}${info}</span></button>
        <label class="content-entry" title="${active?'Remove':'Include'} ${label}">
          <input aria-label="Include ${label}" type="checkbox"${active?' checked':''} data-action="${on(()=>selectOne(i))}"></label></div>`
    }).join('')
    const catalogBody=entries?`<div class="banner-wall${family==='Summons'?'':' event-list'}">${entries}</div>`:'<p class="note">No results. Try another title, character or ID, or switch to Choose.</p>'
    const inspector=current?itemDetail(family,current.i):'<p class="note">Pick a banner or event to inspect its contents.</p>'
    const toggleCurrent=current?btn(chosen.includes(current.i)?'Remove':'Include',()=>selectOne(current.i)):''
    const stepBack=()=>change({step:'review',filter:''},true)
    const toolsRight=toggleCurrent+primary('Review choices',stepBack)
    return top(compact(innerBack('Content',menuReturn),nav),searchBox('Banner, character or ID'))+
      split(tools+catalogBody,inspector,'curator')+
      actionBar(`${sumChosen()} / ${totalOptions} open · ${family} ${chosen.length} / ${rows.length}`,btn('Story only',()=>change({picks:stockFor(1),step:'review',draft:null,filter:''},true))+toolsRight)
  }
  function reviewChoices(){
    const count=sumChosen(),title=count===0?'Story only':'Custom banners'
    const compactNames=patchFamilies.map((key,i)=>{
      const ids=defaultsFor(key,2)
      const current=ids.slice(0,6)
      const list=current.map(j=>{
        const [n,,banner]=familyRows(key)[j]
        return `<span data-pick-family="${key}" data-event-id="${n}" class="av-event-key">${art(banner||'e-'+n,'',banner?'recap-art banner-art':'event-poster')}</span>`
      }).join('')
      return record(description(key,ids.length+' / '+familySize(key))+`<span class="recap-list">${list||'None'}</span>`,()=>change({step:'custom',family:key,selectedCard:ids[0]||0,filter:'',onlyChosen:false},true))
    }).join('')
    const changeShops=(i,kind)=>defaultsFor(patchFamilies[i],2).length?toggle('shop'+i,kind+' medal shops',true,redraw):pair(kind+' medal shops','Closed')
    const left=panel('Choose content',compactNames)
    const right=panel('After applying',familySummary(2)+changeShops(0,'Summon')+changeShops(1,'Record')+
      (!defaultsFor('Summons',2).length?'<p class="note">The event summon and ticket summons stay open.</p>':''))
    const pick=all=>change({picks:stockFor(all?0:1),shop0:true,shop1:true,draft:null},true)
    return contentTop(title,menuReturn,compact(btn('Everything',()=>pick(true)),btn('Story only',()=>pick(false)),btn('Advanced',()=>change({step:'advanced',draft:null},true))))+
      split(left,right,'even curating')+
      actionBar(count+' selected · Permanent quests stay open.',btn('Edit selection',()=>change({step:'custom',filter:'',onlyChosen:false},true))+primary('Apply choices',()=>applyManual(2)))
  }
  function patcher(){
    s.tab??='Content'
    const calendarOn=s.calendar??['Schedule','Timeline'].includes(s.tab)
    s.calendar=calendarOn
    if(s.step==='start'&&!calendarOn)return startCalendar()
    if(!calendarOn&&s.tab==='Content'){
      if(s.step==='all')return everythingOpen()
      if(s.step==='custom')return customContent()
      if(s.step==='review')return reviewChoices()
      if(s.step==='advanced')return contentAdvanced()
    }
    if(s.tab==='Content')return contentModes()
    if(s.tab==='Previous versions'){
      const initial=[{mode:1,date:'10 Dec · 13:02'},{mode:0,date:'08 Dec · 20:15'},{mode:2,date:'02 Dec · 11:28',picks:{Summons:[0,3,5],Record:[0,2],Variation:[6],Bonus:[1]},shop0:true,shop1:true}]
      const history=[...(s.history||[]),...initial]
      const idx=Math.min(s.version||0,history.length-1),entry=history[idx],mode=entry.mode
      const records=history.map(({mode:v,date,picks},i)=>{
        const total=v===0?totalOptions:v===1?0:Object.values(picks).reduce((n,list)=>n+list.length,0)
        return record(arc(total,totalOptions,{ticks:true,center:`<b>${twoDigits(i+1)}</b>`})+description(patchNames[v],date||'This session')+meta(total+' open'),()=>change({version:i}),idx===i)
      }).join('')
      const prior=s
      s={...s,picks:entry.picks,shop0:entry.shop0??true,shop1:entry.shop1??true}
      const summary=familySummary(mode)+patchShops(mode),picks=stockFor(mode)
      s=prior
      const restore=()=>review('Restore content','Replace the current settings with '+patchNames[mode]+'?','Restore',()=>{
        s.applied={mode,picks,shop0:entry.shop0??true,shop1:entry.shop1??true}
        s.awaiting=false;menuReturn();done('Restore previewed')
      })
      return contentTop('Previous versions')+split(panel('Saved configurations',records),panel(patchNames[mode],summary),'even patch-plans')+
        actionBar(calendarOn?'Stop the calendar before changing manual content.':'Sample configuration history',primary('Restore',restore,calendarOn))
    }
    if(s.tab==='Original file'){
      const current=pair('Current mode',contentLabel())+`<p>Load an original master file to use it as the source for patches. Export saves a copy of the current data.</p>`
      return contentTop('Original file')+split(panel('Original master data',`<div class="file-visual">${compass()}${icon('files')}</div>`+pair('File','origin.bin.e')+pair('Region','Global')),
        panel('Current preview',current),'even original-data')+
        actionBar('Local preview only',btn('Use original file',()=>review('Use original file','Choose the original master data for future patches?','Use original'))+primary('Export current data',()=>done('Export preview')))
    }
    if(!s.calendar)return contentModes()
    if(s.step==='map')return weekMap()
    if(s.step==='jump'&&weekOf(timeNow())<144)return scheduleJump()
    if(s.step==='next'||s.step==='week')return scheduleNext()
    const nav=top(compact(innerBack('Content',menuReturn),tabs(['Schedule','Timeline'],'tab','tabs',{step:null,at:null})),btn('Turn off calendar',()=>{
      review('Turn off the calendar?','Choose content and apply your selection after stopping. Restarting the calendar begins a new loop.','Turn off',()=>{s.calendar=false;s.awaiting=true;menuReturn()})
    }))
    return s.tab==='Timeline'?calendarTimeline(nav):calendarSchedule(nav)
  }

  function users(){
    s.players??=[['Lumen',74,'Today',162],['Aster',28,'09 Dec',37],['Nox',6,'03 Dec',4]]
    s.active??=1
    s.picked??=1
    const id=s.picked
    const [name,level,last,visits]=s.players[id-1]
    const toolbar=top(tabs(['Identity','Currencies','Inventory']),btn('+ New player',()=>review('New player','Start a new player on this device? The current player is kept.','Start',()=>{
      s.players.push(['New player',1,'Never',0])
      change({picked:s.players.length,active:s.players.length})
    }),'minor',false,'new-player'))
    const profileArt=i=>['Abstract Hunter','Abstract Captain','Abstract Assassin'][i-1]||'Reborn Revolutionary'
    const list=s.players.map((p,i)=>p?record(art(profileArt(i+1),'','avatar')+description(p[0],'Level '+p[1]+' · '+p[2])+meta(i+1===s.active?'In use':''),()=>change({picked:i+1}),id===i+1):'').join('')
    function open(route,tab){
      if(tab)(state[route+'-'+id]??={}).tab=tab
      switchTool(route,id)
    }
    const amount=(k,target=id)=>money(k,target)
    const routes=[['items','Items'],['costumes','Costumes'],['weapons','Weapons'],['memoirs','Memoirs'],
      ['upgrades','Upgrades'],['story','Story Jump'],['missions','Missions']]
    const inspect=()=>dialog('Identity · '+name,detailRows([
      ['User ID',id],['Player ID','0000 0010 '+twoDigits(id)],['Profile code','demo-0000-'+twoDigits(id)],
      ['Registered',id>3?'Today':'18 May 2026'],['Last login',last],['Logins',visits]
    ])+compact(button('close','Done','strong')))
    const hero=`<div class="profile-band cornered">${art(profileArt(id),'cutout')}<span class="profile-copy"><strong>${name}</strong><small>Player ${twoDigits(id)}</small></span>${arc(level,100,{size:6,ticks:true,center:'<b>'+level+'</b>',alt:'Level '+level})}</div>`
    const routesArt=['Gold','Guardian Traveler','Faith','Solemnity','Medium Slab Fragment','Will','Premium Summon Ticket']
    const contents={
      Identity:hero+pair('Player ID','0000 0010 '+twoDigits(id))+pair('Last login',last)+pair('Total logins',visits)+compact(btn('Profile details',inspect,'minor',false,'identity')),
      Currencies:['Free gems','Paid gems','Gold'].map((k,i)=>`<div class="cash-line">${art(k,'','avatar')}<span>${k}${segments(amount(k),Math.max(1,...s.players.map((p,i)=>p?amount(k,i+1):0)),20,i)}</span><b>${format(amount(k))}</b></div>`).join('')+
        '<p class="bar-desc">Bars compare each balance with the highest for that currency.</p>'+compact(btn('Edit gems',()=>open('items','Gems')),btn('Edit gold',()=>open('items','Consumables'))),
      Inventory:'<div class="route-grid">'+routes.map(([route,label],i)=>
        btn(art(routesArt[i],'','token')+label+(i<3?meta(collectionTotal(route,id)):i===3?meta([32,16,11][id-1]??0):next),()=>open(route),'route-item')).join('')+'</div>'+
        '<p class="note">Open an editor for '+name+' without changing the active player.</p>'
    }
    const inUse=id===s.active
    return toolbar+split(panel('Players',list),panel(name+' · '+s.tab,contents[s.tab]),'even')+
      actionBar(inUse?'This device signs in as '+name+'.':liveNote(),
        inUse?primary(s.tab==='Inventory'?'View identity':'Open inventory',()=>change({tab:s.tab==='Inventory'?'Identity':'Inventory'})):
          btn('Delete player',()=>review('Delete '+name,'Remove this player and everything they own? '+backup,'Delete',()=>{
            s.players[id-1]=null
            change({picked:s.active})
          }),'minor danger')+
          primary('Use this player',()=>review('Switch player','Sign in as '+name+'? The previous player is kept.','Switch',()=>{setProfile();change({active:id})})))
  }

  function gift(){
    const recipient=s.player||activePlayer()
    const target=choose('player','Player',Array.from(new Set([activePlayer(),'Player 01','Player 02','Player 03','Guest'])),activePlayer(),true)
    s.sent??=s.waiting?[
        {name:'Free gems',count:300,player:'Player 01'},
        {name:'Advanced Handbook',count:4,player:'Player 01'},
        {name:'Black Pearl',count:1,player:'Player 02'}
      ]:[]
    if(s.waiting){
      const deliveries=s.sent
      const ix=Math.min(s.sentIndex||0,deliveries.length-1)
      const item=deliveries[ix]
      return top(innerBack('Choose a gift',()=>change({waiting:false})),meta(deliveries.length+' waiting'))+
        split(panel('Gift Box',deliveries.map((g,i)=>record(art(g.name,'','avatar')+description(g.name,g.player)+meta('× '+format(g.count)),()=>change({sentIndex:i}),ix===i)).join('')),
          panel('Delivery',`<div class="parcel">${art(item.name,'','badge')}<h3>${item.name}</h3></div>`+pair('Recipient',item.player)+pair('Quantity',format(item.count))+pair('Status','Waiting')))+
        actionBar('Gifts stay in the Gift Box until claimed in game.',primary('Choose another',()=>change({waiting:false})))
    }
    const nav=tabs(Object.keys(podStudy.gifts),'tab','tabs',{sub:null,chosen:0,count:1,searchGroup:null})
    const groups=podStudy.gifts[s.tab]
    const names=Object.keys(groups)
    if(!groups[s.sub])s.sub=names[0]
    const term=(s.filter||'').trim().toLowerCase()
    const all=Object.entries(podStudy.gifts).flatMap(([card,groups])=>
      Object.entries(groups).flatMap(([sub,items])=>items.map(name=>({name,sub,card}))))
    const found=all.filter(({name,sub,card})=>term?
      [name,sub,card,sub==='Characters'?'Costumes '+catalog.costumes[name][1]:''].join(' ').toLowerCase().includes(term):
      card===s.tab&&sub===s.sub)
    const matches=term&&s.searchGroup?found.filter(row=>row.card===s.searchGroup):found
    const selected=Math.min(s.chosen??0,matches.length-1)
    const current=matches[selected]
    const noExchange=({name,sub})=>sub==='Debris'||(sub==='Characters'&&catalog.costumes[name][0]===25000)
    const blocked=entry=>{
      if(!noExchange(entry))return ''
      const id=Number(recipient.split(' ')[1])||0
      const name=entry.name
      const owned=entry.sub==='Debris'?(id===1&&name==='Toughness Fragment'||id===2&&name==='Aegis Fragment'):
        (state['costumes-'+id]?.[name]??(id>0&&id<=3&&defaultOwned(sampleCostumes.indexOf(name),id)))
      if(owned)return 'Owned'
      if(s.sent.some(g=>g.player===recipient&&g.name===name))return 'In Gift Box'
      return ''
    }
    const list=matches.map((row,i)=>{
      const {name,sub}=row
      const hint=blocked(row),who=sub==='Characters'?catalog.costumes[name][1]:''
      return record(art(name,'','avatar')+description(name,term?sub:who)+(hint?meta(hint):''),()=>change({chosen:i,count:1}),i===selected)
    }).join('')||'<p>No matches. Try a gift or group name.</p>'
    const single=current&&podStudy.singleGift.includes(current.sub)
    const reason=current?blocked(current):''
    const tip=reason?'The recipient already has this item.':single?(noExchange(current)?'One per gift. No duplicate exchange.':'Duplicates may become exchange items.'):'Maximum quantity in preview · 999'
    const detail=current?`<div class="gift-image cornered">${compass()}${art(current.name,'hero')}</div><h3>${current.name}</h3>`+
      target+(reason?pair('Status',reason):single?pair('Count','1 per gift'):field('Count',num('count','Count',1,999,1,1)))+`<p class="gift-tip">${tip}</p>`:target
    const send=()=>{
      if(!current||reason||!valid())return
      const count=single?1:Number(s.count??1)
      s.sent.unshift({name:current.name,count,player:recipient})
      change({sentIndex:0})
      done('Sent '+current.name+' ×'+count)
    }
    const show=()=>s.sent.length?change({waiting:true}):dialog('Gift Box','<p>Nothing waiting. Send a sample gift to see it here.</p>')
    const reset=()=>change({filter:'',searchGroup:null,chosen:0,count:1},true)
    const railContent=term?`<nav class="vertical-tabs">${[null,...new Set(found.map(r=>r.card))].map(card=>{
      const count=card?found.filter(r=>r.card===card).length:found.length
      return btn((card||'All cards')+' · '+count,()=>change({searchGroup:card,chosen:0,count:1},true),(s.searchGroup??null)===card?'active':'')
    }).join('')}</nav>`:tabs(names,'sub','vertical-tabs',{chosen:0,count:1})
    const toolbar=top(term?compact(innerBack('Gift groups',reset),meta(found.length+' matched')):nav,searchBox('Find a gift'))
    return toolbar+triple(panel(term?'Card':'Group',railContent),panel((term?'Results':s.sub)+' · '+matches.length,list),panel('Send to Gift Box',detail))+
      actionBar('Gift Box · '+s.sent.length+' waiting',btn('Show gifts',show)+primary('Send',send,!current||!!reason))
  }

  function story(){
    const nav=tabs(['Girl','Sun / Moon','People / World'],'tab','tabs',{chapter:2,quest:'Chapter start'})
    const first=s.tab==='Girl', second=s.tab==='Sun / Moon'
    const route=first?1:second?(s.route==='Route 2'?3:2):4
    const chapters=catalog.chapters[route]
    const target=s.chapter??3
    const [id,title,n,banner]=chapters[target]
    const progress=s.progress??{season:1,index:2,quest:2}
    const season=first?1:second?2:3
    const current=season===progress.season?progress.index:season<progress.season?chapters.length:-1
    const other=second&&s.taken&&s.taken!==route
    const values=['Chapter start',...Array.from({length:n-1},(_,i)=>'Quest '+(i+2))]
    if(!values.includes(s.quest))s.quest=values[0]
    const q=values.indexOf(s.quest)
    const allowed=!other && (current<target||current===target&&q>progress.quest)
    const before=chapters.slice(0,target).reduce((acc,x)=>acc+x[2],0)+q
    const at=chapters.slice(0,Math.max(current,0)).reduce((acc,x)=>acc+x[2],0)+(current>=0&&current<chapters.length?progress.quest:0)
    const skip=Math.max(0,before-at)
    const thumb=(artId,large=false)=>art(artId,'','chapter-art story-still'+(large?' scene':''))
    const rows=chapters.map(([chapter,name,size,artId],i)=>{
      const state=other?'Other route':i===current?'Here':i<current?'Cleared':'Ahead'
      const rank=i===current?progress.quest:i<current?size:0
      return `<button data-chapter="${chapter}" class="quest-line ${i===target?'selected':''}" data-action="${on(()=>change({chapter:i,quest:'Chapter start'}))}" aria-pressed="${target===i}">
        ${thumb(artId)}<span><span class="quest-number">${twoDigits(chapter)}</span><b>${name}</b></span>
        <span class="quest-meter">${segments(rank,size,size,i===current?1:0)}<small>${state} · ${rank}/${size}</small></span></button>`
    }).join('')
    const picture=`<div data-chapter="${id}" class="destination cornered">${thumb(banner,true)}<div><small>CH. ${twoDigits(id)} · ${n} ${n===1?'quest':'quests'}</small><b>${title}</b></div></div>`
    const steps=`<div class="quest-steps" aria-label="Quest sequence">${values.map((label,i)=>
      `<button class="${q===i?'active':''}" title="${label}" aria-label="${label}" data-action="${on(()=>change({quest:label}))}">${i+1}</button>`).join('')}</div>`
    // Only preview rewards that belong to quests in the jump, in this route.
    const slice=chapters.flatMap(([chapter])=>catalog.storyRewards[chapter]).slice(at,before)
    const offered=new Map()
    for(const [key,label,count,type,id] of slice.flat()){
      const reward=offered.get(key)||{key,label,count:0,type,id}
      reward.count+=count
      offered.set(key,reward)
    }
    const preview=[...offered.values()].sort((a,b)=>Number(b.type===12)-Number(a.type===12))
    const reward=preview.slice(0,3).map(({key,label,count})=>art(key,'','token',label+' ×'+format(count))).join('')
    const amount=skip?`${skip} earlier ${skip===1?'quest':'quests'} in this season`:'No earlier quests in this season'
    const data=picture+steps+choose('quest','Jump to',values,values[0],true)+
      (allowed?`<div class="jump-rewards"><span>${amount}${reward?'<small>First-clear rewards include</small>':''}</span><div>${reward}</div></div>`:
        `<p class="note">${other?'This save took the other route.':current===target&&progress.quest+1<n?'Select a later quest in this chapter.':'Already reached. Jumps only move forward.'}</p>`)
    const routeControl=second?choose('route','Route',['Route 1','Route 2'],'Route 1',()=>change({chapter:1,quest:'Chapter start'})):meta(activePlayer())
    const jump=()=>review('Jump to '+title,`${s.quest} · ${amount}. Bunker clears earlier quests and pays first-clear rewards, including previous seasons. This is forward only. ${backup}`,'Jump',()=>{
      change({progress:{season,index:target,quest:q},taken:second?route:s.taken})
      done('Jump previewed')
    })
    queueMicrotask(()=>{
      const row=$('.sheet-story .quest-line.selected'),list=row?.parentElement
      if(row&&list)list.scrollTop=Math.max(0,row.offsetTop-list.offsetTop-(list.clientHeight-row.clientHeight)/2)
    })
    return top(nav,routeControl)+split(panel('Chapters · '+chapters.length,`<div class="chapter-list">${rows}</div>`),panel('Destination',data),'story-pane')+
      actionBar(liveNote(),primary('Review jump',jump,!allowed,'review-jump'))
  }

  function missionCatalog(){
    const groups=Object.entries(catalog.totals).sort((a,b)=>b[1]-a[1])
    const sum=groups.reduce((n,[,count])=>n+count,0)
    const selected=s.statGroup||s.tab||'Daily'
    const rows=groups.map(([label,count],i)=>
      btn(`<span>${dot(i)} ${label}</span>${rail(count,groups[0][1],i)}<b>${format(count)}</b><small>${(count/sum*100).toFixed(1)}%</small>`,
        ()=>change({statGroup:label}),'report-row'+(selected===label?' marked':''))).join('')
    const selectedRows=catalog.missions[selected]
    const awards=selectedRows.filter(row=>row[3]).slice(0,3).map(([id,label,goal,prize,count])=>
      `<div class="reward-example">${art(prize,'','token')}<span>${label}</span><b>×${format(count)}</b></div>`).join('')
    const values=groups.map(([,v])=>v)
    const chart=`<div class="catalog-ratio">${ring(values,format(sum),'Catalog')}<div><b>${format(catalog.totals[selected])}</b><span>${selected}</span><small>${selectedRows.length} examples</small></div></div>`
    const open=()=>change({report:false,tab:selected,filter:'',hide:false,open:false},true)
    return top(innerBack('Missions',()=>change({report:false},true)),meta('Catalog · '+groups.length+' categories'))+
      split(panel('Missions by category',rows),panel('Sample rewards',chart+awards),'catalog-report')+
      actionBar('Counts come from the full mission catalog.',primary('Open '+selected,open))
  }
  function missions(){
    if(s.report)return missionCatalog()
    const categories=podStudy.missions
    s.tab??='Daily'
    s.results??={}
    const list=categories[s.tab]
    const open=(cat,i)=>i!==categories[cat].length-1
    const allowed=(cat,i)=>s.open===false||open(cat,i)
    const sampleComplete=[2,4,1,3,2,5,1,1,3]
    const statusOf=(cat,i)=>{
      const n=sampleComplete[Object.keys(categories).indexOf(cat)]
      return s.results[categories[cat][i][0]]??(i===n-1?'Ready':i<n?'Claimed':'')
    }
    const finished=cat=>categories[cat].filter((_,i)=>statusOf(cat,i)).length
    const status=()=>s.as==='Claimed (no reward)'?'Claimed':'Ready'
    const counts=Object.keys(categories).map(cat=>{
      const done=finished(cat),total=categories[cat].length
      return btn(arc(done,total,{size:11})+`<span>${cat}</span>`+meta(done+'/'+total),()=>change({tab:cat,filter:''},true),s.tab===cat?'active':'')
    })
    const left=`<nav class="mission-rail" aria-label="Mission categories">${counts.join('')}</nav>`
    const rows=list.map(([id,label,goal,reward,amount],i)=>{
      const state=statusOf(s.tab,i)
      if(!allowed(s.tab,i)||(s.hide&&state))return ''
      const progress=state?goal:Math.floor((i%4+1)*goal/6)
      const prize=amount?`<span class="prize" title="${reward}" aria-label="${reward} ×${format(amount)}">${art(reward,'','token')}${format(amount)}</span>`:''
      return `<button class="mission-row ${state?'complete':''}" data-row="${id}" data-mission="${id}"
        data-action="${on(()=>{s.results[id]=state?'':status();redraw()})}">
        ${icon(state?'check':'cross')}<span class="mission-text"><b>${label}</b><span>${rail(progress,goal,i%3)}
        ${meta((state||(!open(s.tab,i)?'Closed':'Open'))+' · '+format(progress)+' / '+format(goal))}</span></span>${prize}</button>`
    }).join('')
    const inView=list.filter((_,i)=>allowed(s.tab,i)&&(!s.hide||!statusOf(s.tab,i)))
    const middle=`<div class="mission-search">${searchBox('Mission or ID')}<span id="shown" class="meta">${inView.length} shown</span></div>`+
      (rows||'<p class="no-missions">No missions to show. Clear a filter to see more.</p>')+blank
    function bulk(all,reset){
      const selected=all?Object.entries(categories).flatMap(([cat,data])=>data.filter((r,i)=>allowed(cat,i)).map(r=>r[0])):$$('[data-mission]:not([hidden])').map(el=>el.dataset.mission)
      const n=selected.length
      const label=reset?'Reset':'Complete'
      const scope=all?'All nine categories'+(s.open===false?', including closed missions.':', open missions only.'):'Only the visible missions in '+s.tab+'.'
      const result=reset?'Progress will return to zero.':status()==='Ready'?'Rewards will be ready to claim.':'Rewards will be marked as claimed without paying them.'
      review(`${label} ${n} ${n===1?'mission':'missions'}`,`${scope} ${result} ${backup}`,label,()=>{
        for(const id of selected)s.results[id]=reset?'':status()
        redraw()
        done(n+' missions updated')
      })
    }
    const count=finished(s.tab)
    const summary=`<div class="mission-count">${arc(count,list.length,{size:8,ticks:true,center:`<b>${count}/${list.length}</b>`})}
      <span><b>${s.tab}</b><small>${format(catalog.totals[s.tab])} in catalog</small><small>${count} of ${list.length} examples complete</small></span></div>`
    const right=summary+choose('as','Complete as',['Ready to claim','Claimed (no reward)'])+
      toggle('open','Open now only',true,redraw)+toggle('hide','Hide completed',false,redraw)+
      panel('All categories',compact(btn('Complete all',()=>bulk(true,false),'minor',false,'all-missions'),btn('Reset all',()=>bulk(true,true))))
    return triple(left,middle,right)+actionBar(activePlayer(),btn('Catalog',()=>change({report:true,statGroup:s.tab},true))+btn('Reset shown',()=>bulk(false,true),'minor',!inView.length)+primary('Complete shown',()=>bulk(false,false),!inView.length))
  }

  // The editor's four grant groups, name families and the master collection bonuses are separate views.
  const sortedNames=values=>[...new Set(values)].sort((a,b)=>a.localeCompare(b,'en',{numeric:true}))
  const families=sortedNames(sampleCostumes.map(k=>catalog.costumes[k][4]))
  const cast=sortedNames(sampleCostumes.map(k=>catalog.costumes[k][1]))
  const collections=Object.entries(catalog.collections)
  const bonusTitle=key=>({2:'Costume EXP',3:'Drop rate',4:'Gold'}[catalog.collections[key][3]]||'Bonus')+' · '+key
  function collectionBrowser(rows,have,groupOf,groups){
    const lenses=['Series','Characters','Bonuses','Groups']
    const lens=lenses.includes(s.lens)?s.lens:'Series'
    const byName=Object.fromEntries(rows.map(r=>[r.entry,r]))
    function roster(label,members,k=null){
      const items=members.map(x=>byName[x])
      return {label,items,k,owned:items.filter(x=>x.count).length}
    }
    const shelves=lens==='Bonuses'?collections.map(([k,[members]])=>roster(bonusTitle(k),members,k)):
      (lens==='Groups'?groups:lens==='Characters'?cast:families).map(v=>
        roster(v,rows.filter(x=>v===(lens==='Groups'?groupOf(x.entry):catalog.costumes[x.entry][lens==='Series'?4:1])).map(x=>x.entry)))
    const v=s.filter?.toLowerCase().trim()||''
    const subset=shelves.filter(g=>{
      if(s.unfinished&&g.owned===g.items.length)return false
      return !v||[g.label,...g.items.map(x=>x.entry+' '+catalog.costumes[x.entry][1]+' '+catalog.costumes[x.entry][0])].join(' ').toLowerCase().includes(v)
    })
    const current=subset.find(g=>g.label===s.focusShelf)||subset[0]
    const complete=shelves.filter(g=>g.owned===g.items.length).length
    const nav=`<nav class="tabs" aria-label="Browse costumes by">${lenses.map(key=>btn(key,()=>change({lens:key,focusShelf:null,filter:'',unfinished:false},true),key===lens?'active':'' )).join('')}</nav>`
    const bar=top(compact(innerBack('Costumes',()=>change({summary:false,filter:'',unfinished:false},true)),nav),searchBox('Series, name or ID'))
    const open=(g,missing)=>change({tab:missing?'Missing':'All',summary:false,group:g.label,index:null,listPage:0,filter:'',focusShelf:g.label},true)
    const cells=subset.map((g,i)=>{
      const lead=g.items.find(x=>x.count)||g.items[0]
      const info=lens==='Bonuses'?g.items.map(x=>catalog.costumes[x.entry][1]).join(' · '):g.owned===g.items.length?'Complete':(g.items.length-g.owned)+' missing'
      return btn(art(lead.entry,'portrait','crop')+`<span><b>${g.label}</b><small>${info}</small>${segments(g.owned,g.items.length,Math.min(17,g.items.length),i%5)}</span>`+meta(g.owned+'/'+g.items.length),()=>change({focusShelf:g.label}),'shelf-row'+(g===current?' marked':''),false,'shelf-'+i)
    }).join('')
    let detail=''
    if(current){
      const {label,items,k,owned}=current
      const artStack=items.slice(0,4).map(({entry})=>art(entry,'portrait','crop',entry)).join('')
      const status=`<div class="shelf-header"><div><h2>${label}</h2>${meta(owned+' owned · '+(items.length-owned)+' missing')}</div>${arc(owned,items.length,{size:7,ticks:true,center:`<b>${Math.round(owned/items.length*100)}%</b>`})}</div>`
      const bonus=k?catalog.collections[k]:null
      const effect=bonus?`<div class="bonus-info"><p>${bonus[1].replace('+{0} ','').replace(/^(.)/,c=>c.toUpperCase())}</p>
        <div class="effect-bars" aria-label="Effect values from game data">${bonus[2].map(n=>`<span><b>${n}</b>${segments(n,Math.max(...bonus[2]),10,1)}</span>`).join('')}</div><small>Five bonus levels · game data values</small></div>`:''
      const cards=items.map(({entry,count})=>btn(art(entry,'','avatar')+description(entry,catalog.costumes[entry][1])+meta(count?'Owned':'Missing')+next,
        ()=>change({summary:false,tab:'All',group:label,index:sampleCostumes.indexOf(entry),listPage:Math.floor(items.findIndex(x=>x.entry===entry)/8),filter:''},true),'shelf-item')).join('')
      detail=status+`<div class="collection-art cornered">${artStack}</div>`+effect+cards
    }
    const deck=`<div class="shelf-title">${heading(subset.length+' '+lens.toLowerCase())}${toggle('unfinished','Incomplete',false,redraw)}</div><div class="shelves">${cells}</div>`
    return bar+split(deck,detail||'<p class="note">No collection matches. Clear the filter to see every entry.</p>','collection-report lookbook')+
      actionBar(`${have} / ${rows.length} owned · ${complete} / ${shelves.length} complete`,
        btn('View missing',()=>open(current,true),'minor',!current||current.owned===current.items.length)+primary('Open collection',()=>open(current,false),!current))
  }
  function growthPlot(id,level){
    const values=growth[id],cap=values.length
    const x=lv=>((lv-1)/(cap-1))*376+8
    const fmt=(n,i)=>i>=4?n/10+'%':format(n)
    const data=values[level-1]
    const lines=data.map((value,i)=>{
      const max=values.at(-1)[i]
      const y=v=>Math.round(58-51*v/max)
      const path=values.map((v,j)=>(j?'L':'M')+x(j+1).toFixed(1)+' '+y(v[i])).join('')
      const diff=value-values[0][i]
      const name=['HP','ATK','DEF'][i]
      return `<div class="growth-row"><div>${dot(i)}<span>${name}</span><b>${fmt(value,i)}</b><small>+${format(diff)}</small></div>
        <svg viewBox="0 0 392 64" role="img" aria-label="${name} ${format(value)} of ${format(max)} at level ${level}" preserveAspectRatio="none">
          ${[8,33,58].map(y=>`<path d="M8 ${y}H384" stroke="var(--hair)" stroke-dasharray="3 4"/>`).join('')}
          <path d="${path}L384 58H8Z" fill="${visual.ink[i]}" opacity=".14"/>
          <path d="${path}" fill="none" stroke="${visual.ink[i]}" stroke-width="2.1" vector-effect="non-scaling-stroke"/>
          <path d="M${x(level)} 0V64" stroke="currentColor" opacity=".65"/>
          <circle cx="${x(level)}" cy="${y(value)}" r="4.8" fill="${visual.ink[i]}" stroke="var(--paper)" stroke-width="1.2"/>
        </svg>
        <div class="max-stat"><small>Lv. ${cap}</small><b>${fmt(max,i)}</b></div></div>`
    }).join('')
    const fixed=catalog.stats[id]?.slice(3).map((n,i)=>`<span>${['Agility','Crit','Crit DMG'][i]} <b>${fmt(n,i+3)}</b></span>`).join('')
    return lines+(fixed?`<div class="fixed-stats">${fixed}</div>`:'')
  }
  function adjustLevel(input){
    s.level=+input.value
    $('#level-text').textContent='Lv. '+s.level
    $('#growth-plot').innerHTML=growthPlot(input.dataset.curve,s.level)
  }
  function statPage(chosen){
    const [id,n,r]=catalog[page][chosen],cap=growth[id].length,level=Math.min(s.level||cap,cap)
    const root=page==='costumes'?'Costumes':'Weapons'
    const toolbar=top(innerBack(root,()=>change({stats:false},true)),meta('ID '+id+' · '+activePlayer()))
    const cover=`<div class="karma-portrait level-preview cornered${page==='weapons'?' model-weapon':''}">${compass()}${art(chosen,'hero')}<div class="plate-caption">${stars(r)}<strong>${chosen}</strong><small>${n}</small></div></div>`
    const slider=`<label class="level-slider"><b id="level-text">Lv. ${level}</b><input aria-label="Level" data-curve="${id}" value="${level}" type="range" min="1" max="${cap}"><span>${cap}</span></label>`
    const detail=panel('Base stats · Level 1 to '+cap,slider+`<div id="growth-plot">${growthPlot(id,level)}</div>`)
    return toolbar+split(cover,detail,'reverse stats-inspection')+
      actionBar('Gains from level 1 · Base stats only',btn('Level 1',()=>change({level:1}))+primary('Max level',()=>change({level:cap})))
  }
  function updateAmount(input){
    const el=$('#result-count'),n=Number(input.value)
    el.textContent=input.validity.valid?format(Math.min(2147483647,Number(el.dataset.owned)+n)):'—'
  }
  // A continuous gallery gives wide screens room for extra columns. The preview stays put.
  function wardrobe({rows,have,visible,chosen,count,selected,grant,bulk,reviewChosen,groups,groupOf,itemId}){
    const group=s.group||'All groups'
    const groupMenu=[['Grant groups',groups],['Series',families],['Characters',cast],['Bonuses',collections.map(([k])=>bonusTitle(k))]]
    const goGroup=name=>change({group:name,index:null,filter:'',tab:'All'},true)
    const select=`<label class="tailor-group"><select aria-label="Group" data-action="${on(goGroup)}"><option>All groups</option>${
      groupMenu.map(([label,values])=>`<optgroup label="${label}">${values.map(v=>`<option${v===group?' selected':''}>${escapeHtml(v)}</option>`).join('')}</optgroup>`).join('')
    }</select></label>`
    const statusTabs=['All','Owned','Missing'].map((name,i)=>
      btn(name+`<small>${[rows.length,have,rows.length-have][i]}</small>`,()=>change({tab:name,index:null},true),name===s.tab?'active':'')).join('')
    const tools=`<div class="tailor-filter"><nav class="tabs" aria-label="Ownership">${statusTabs}</nav>${select}${searchBox('Name or ID')}</div>`
    const openIndex=()=>change({summary:true,filter:'',unfinished:false},true)
    const mode=(dense,label,svg)=>`<button type="button" aria-pressed="${!!s.dense===dense}" data-action="${on(()=>change({dense},'focus'))}" title="${label}" aria-label="${label}"><svg viewBox="0 0 20 20" aria-hidden="true" fill="currentColor">${svg}</svg></button>`
    const shape=n=>Array.from({length:n*n},(_,i)=>`<rect x="${1+(i%n)*18/n}" y="${1+Math.floor(i/n)*18/n}" width="${18/n-1.6}" height="${18/n-1.6}"/>`).join('')
    const mini=`<div class="tailor-density">${mode(false,'Portraits',shape(2))}${mode(true,'Compact',shape(3))}</div>`
    const index=`<div class="tailor-index">${btn(icon('archive')+'Collections'+next,openIndex,'go-shelves',false,'collections')}
      <div class="tailor-gauge">${segments(have,rows.length,25,0)}${meta(Math.round(have/rows.length*100)+'%')}</div>
      ${meta(visible.length+' shown')}${mini}</div>`
    const grid=visible.map(({entry,i,count})=>{
      const [id,who,r]=catalog.costumes[entry],checked=s['pick'+entry]
      const label=entry+' · '+who+' · '+(count?'Owned':'Missing')
      const check=count?'<span class="tailor-owned" title="Owned" aria-hidden="true">✓</span>':
        `<label class="tailor-tick"><input type="checkbox" aria-label="Choose ${escapeHtml(entry)}" data-action="${on(v=>change({['pick'+entry]:v}))}" ${checked?'checked':''}></label>`
      return `<div class="tailor-item ${checked?'picked':''} ${entry===chosen?'selected':''}" data-piece="${id}">
        <button type="button" class="art-choice" title="${escapeHtml(label)}" aria-label="${escapeHtml(label)}" aria-pressed="${entry===chosen}" data-action="${on(()=>change({index:i}))}">
        <span class="tailor-face">${art(entry,'portrait','crop')}${stars(r)}</span><b>${escapeHtml(entry)}</b></button>${check}</div>`
    }).join('')
    const list=grid||`<div class="tailor-none">No matching costumes${btn('Clear filters',()=>goGroup('All groups'))}</div>`
    const catalogPane=`<div class="tailor-catalog">${index}<div class="scroll tailor-scroll" tabindex="0" aria-label="Costume roster"><div class="tailor-grid${s.dense?' dense':''}">${list}</div></div></div>`
    let preview=`<div class="tailor-none">${compass()}${meta('No selection')}</div>`
    if(chosen){
      const [id,who,r,grp,family]=catalog.costumes[chosen]
      const cap=growth[id].length,stats=growth[id].at(-1)
      const maxima=stats.map((_,i)=>Math.max(1,...sampleCostumes.map(k=>growth[catalog.costumes[k][0]].at(-1)[i])))
      const statLine=`<div class="tailor-stats"><small>Lv. ${cap}</small>`+['HP','ATK','DEF'].map((label,i)=>`<span><small>${label}</small><b>${format(stats[i])}</b>${segments(stats[i],maxima[i],14,i)}</span>`).join('')+'</div>'
      const variants=rows.filter(({entry})=>who===catalog.costumes[entry][1])
      const own=variants.filter(x=>x.count).length
      const switchTo=i=>{
        const reset=!visible.some(x=>x.i===i)
        change({index:i,...(reset?{filter:'',tab:'All',group:who}:{})},'focus')
      }
      const miniCards=variants.map(({entry,i,count})=>btn(art(entry,'portrait','crop',entry)+`<i>${count?'✓':''}</i>`,()=>switchTo(i),entry===chosen?'active':'')).join('')
      const sameCast=`<div class="tailor-variants">${btn(who+' · '+own+' / '+variants.length+next,()=>goGroup(who),'tailor-character')}<div class="scroll tailor-kin">${miniCards}</div></div>`
      const imageKey=catalog.figures[chosen]
      const picture=archiveDesk.backdrop(2147)
      const openBook=()=>archiveDesk.openAsset(imageKey)
      const title=`<div class="tailor-poster cornered" data-selection="${imageKey}"><div class="tailor-scene">${picture}</div>${compass()}${art(chosen,'hero','tailor-hero')}
        <div class="tailor-label"><small>${escapeHtml(who)}</small><h2>${escapeHtml(chosen)}</h2>${stars(r)}
        <p>${groupOf(chosen)}</p>${btn(icon('archive')+'Archive',openBook,'tailor-book',false,'outfit-archive')}</div>
        <span class="tailor-state">${count?'✓ Owned':'Missing'}<small>ID ${itemId(chosen)}</small></span></div>`
      const actions=`<div class="tailor-act">${count?btn('Karma slots',()=>change({editing:true},true),'minor',false,'edit-karma'):btn('Grant',()=>grant([chosen]),'strong',false,'grant-costume')}${
        btn('Stats'+next,()=>change({stats:true,level:Math.min(65,cap)},true),'minor',false,'outfit-stats')}${btn('Series'+next,()=>goGroup(family),'minor',false,'outfit-series')}</div>`
      preview=title+statLine+sameCast+actions
    }
    const selectMissing=visible.filter(x=>!x.count)
    const allChosen=selectMissing.every(x=>s['pick'+x.entry])
    const multi=btn(allChosen&&selectMissing.length?'Deselect shown':'Select missing',()=>{
      for(const {entry} of selectMissing)s['pick'+entry]=!allChosen
      redraw()
    },'link',!selectMissing.length,'pick-missing')
    const reset=selected.length?btn('Clear',()=>{for(const key of selected)s['pick'+key]=false;redraw()},'link',false,'clear-picked'):''
    const batch=`<div class="tailor-batch"><span><small>${activePlayer()} · </small>${selected.length} chosen</span>${reset}${multi}
      ${btn('Grant all missing',bulk,'minor',have===rows.length,'grant-missing')}${primary('Grant chosen',reviewChosen,!selected.length,'grant-chosen')}</div>`
    return tools+`<div class="tailor-body">${catalogPane}<div class="scroll inspector tailor-preview">${preview}</div></div>`+batch
  }
  function inventory(){
    const items=page==='items', costume=page==='costumes'
    const sets={Consumables:consumables,Materials:materials,Gems:currency,'Important items':important}
    const names=items?Object.keys(sets):['All','Owned','Missing']
    const groups=podStudy.gearGroups.filter((_,i)=>!costume||i!==4)
    const nav=tabs(names,'tab','tabs',{index:null,editing:false,summary:false,listPage:0})
    const entries=items?sets[s.tab]:costume?sampleCostumes:sampleWeapons
    const unique=!items||s.tab==='Important items'
    const itemId=entry=>items?catalog.ids[entry]:catalog[page][entry][0]
    const assetId=entry=>catalog.figures[entry]?.replace(/^[a-z_]+/,'')||''
    const groupOf=entry=>groups[catalog[page][entry][3]]
    const owned=(entry,i)=>quantityFor(page,entry,i)
    const rows=entries.map((entry,i)=>({entry,i,count:owned(entry,i)}))
    const have=rows.filter(r=>r.count>0).length
    const selected=entries.filter(n=>s['pick'+n])
    const groupOptions=costume?[...groups,...families,...cast,...collections.map(([k])=>bonusTitle(k))]:[...groups,...elements]
    function inGroup(entry){
      if(!s.group||s.group==='All groups'||groupOf(entry)===s.group)return true
      if(!costume)return s.group===catalog.weapons[entry][1]
      const c=catalog.costumes[entry]
      return s.group===c[1]||s.group===c[4]||collections.some(([k,[members]])=>bonusTitle(k)===s.group&&members.includes(entry))
    }
    const groupFilter=items?'':choose('group','Group',['All groups',...groupOptions],'All groups',()=>change({index:null,filter:'',listPage:0},true))
    const toolbar=top(nav,`<div class="stock-tools">${groupFilter}${searchBox(costume?'Name or ID':'Find by name or ID')}</div>`)
    const needle=(s.filter||'').trim().toLowerCase()
    const visible=rows.filter(({entry,i,count})=>{
      const details=items?'':catalog[page][entry][1]+' '+groupOf(entry)
      const search=[entry,itemId(entry),assetId(entry),details].join(' ').toLowerCase()
      return search.includes(needle) && (items||((s.tab==='All'||(s.tab==='Owned')===!!count)&&inGroup(entry)))
    })
    const perPage=8
    const pages=Math.ceil(visible.length/perPage)
    const current=Math.max(0,Math.min(s.listPage||0,pages-1))
    const inView=costume?visible:visible.slice(current*perPage,(current+1)*perPage)
    const ix=inView.find(x=>x.i===s.index)?.i??inView[0]?.i
    const chosen=entries[ix], count=chosen?owned(chosen,ix):0
    const amount=entry=>unique?1:Number(s['amount'+entry]??1)
    function grant(targets,set=false){
      if(!valid())return
      for(const entry of targets){
        const n=owned(entry,entries.indexOf(entry))
        s[entry]=set?amount(entry):unique?1:Math.min(2147483647,n+amount(entry))
        s['pick'+entry]=false
      }
      redraw()
      done(set?'Amount set':targets.length+(targets.length===1?' entry granted':' entries granted'))
    }
    const bulk=()=>{
      if(items){
        const text=s.tab==='Consumables'?'Add 50 million gold and thousands of each ticket, medal, coin, fragment and shard?':'Add about 5,000 of each material except Longing Flicker and Recalling Light?'
        return review('Max all '+s.tab.toLowerCase(),text,'Max all',()=>{
          for(const name of entries)s[name]=Math.min(2147483647,owned(name,entries.indexOf(name))+(name==='Gold'?50000000:5000))
          redraw()
          done('Sample amounts increased')
        })
      }
      const missing=entries.filter((n,i)=>!owned(n,i)&&(costume||s.dark||groupOf(n)!=='Dark Memory'))
      const extra=costume?'This can unlock characters.':(s.dark?'Includes Dark Memory.':'Excludes Dark Memory.')+' '+(cap-have)+' open slots.'
      review('Grant all missing',`${missing.length} missing ${page} across all groups. ${extra}`+previewGrant(missing),'Grant',()=>grant(missing))
    }
    const previewGrant=targets=>`<span class="grant-recap">${targets.slice(0,12).map(entry=>`<span>${art(entry,'','token')}<b>${entry}</b><em>+${format(amount(entry))}</em></span>`).join('')}${targets.length>12?'<em>And '+(targets.length-12)+' more</em>':''}</span>`
    const reviewChosen=()=>{
      if(!valid())return
      if(selected.some(n=>!Number.isInteger(amount(n))||amount(n)<1||amount(n)>2147483647))return message('Enter a positive amount for each choice.')
      review('Grant chosen',activePlayer()+' · '+selected.length+' chosen. '+liveNote()+previewGrant(selected),'Grant',()=>grant(selected))
    }
    if(s.stats&&chosen&&!items)return statPage(chosen)
    const cap=999
    if(s.summary&&costume)return collectionBrowser(rows,have,groupOf,groups)
    if(s.summary){
      const groupsView=groups.map((name,i)=>{
        const group=rows.filter(x=>groupOf(x.entry)===name)
        const unlocked=group.filter(x=>x.count).length
        return btn(art(group[0].entry,'','avatar')+`<span><b>${name}</b>${segments(unlocked,group.length,12,i)}</span>`+meta(unlocked+' / '+group.length)+next,()=>change({summary:false,tab:'All',group:name,index:null,listPage:0,filter:''}),'group-report')
      }).join('')
      const elemental=elements.map((e,i)=>{
        const group=rows.filter(x=>catalog.weapons[x.entry][1]===e),n=group.filter(x=>x.count).length
        return '<div class="element-row">'+elementTag(e)+segments(n,group.length,18,i)+meta(n+' / '+group.length)+'</div>'
      }).join('')
      const report=panel('Owned by affinity',elemental+pair('Catalog',have+' / '+rows.length)+pair('Free slots',cap-have))
      return top(innerBack(costume?'Costumes':'Weapons',()=>change({summary:false})),meta(activePlayer()+' · '+have+' / '+rows.length))+
        split(panel('Collection by group',groupsView),report,'collection-report')+
        actionBar('Choose a group to view its entries.',primary('View missing',()=>change({tab:'Missing',summary:false,group:'All groups',index:null,listPage:0,filter:''})))
    }
    if(s.editing&&costume&&chosen&&count){
      const slots=[1,2,3].map(i=>choose('draft'+i,'Slot '+i,['Keep current','ATK','HP','Agility','Critical rate','DEF'],s[chosen+i]||'Keep current')).join('')
      const leave=()=>{for(let i=1;i<=3;i++)delete s['draft'+i];change({editing:false})}
      return top(innerBack('Costumes',leave),meta('Karma · '+activePlayer()))+
        split(`<div class="karma-portrait cornered">${compass()}${art(chosen,'hero')}<div class="plate-caption">${stars(catalog.costumes[chosen][2])}<strong>${chosen}</strong><small>${catalog.costumes[chosen][1]}</small></div></div>`,
          panel('Karma slots',slots+'<p class="note">Keep current leaves that slot unchanged. Review the three effects together before applying.</p>'),'even')+
        actionBar(liveNote(),btn('Cancel',leave)+primary('Update karma',()=>review('Update karma',chosen+' · '+[1,2,3].map(i=>s['draft'+i]||s[chosen+i]||'Keep current').join(' / '),'Update',()=>{
          for(let i=1;i<=3;i++)if(s['draft'+i]&&s['draft'+i]!=='Keep current')s[chosen+i]=s['draft'+i]
          leave();done('Karma updated')
        })))
    }
    if(costume)return wardrobe({rows,have,visible,chosen,count,selected,grant,bulk,reviewChosen,groups,groupOf,itemId})
    const grid=inView.map(({entry,i,count})=>{
      const picked=!!s['pick'+entry], info=items?null:catalog[page][entry]
      const status=unique?(count?'Owned':'Missing'):format(count)
      const badge=items?'':stars(info[2])
      return `<div class="stock tile ${i===ix?'current':''} ${picked?'picked':''}">
        <button type="button" class="art-choice ${i===ix?'selected':''}" aria-pressed="${i===ix}" data-action="${on(()=>change({index:i}))}">
          <span class="art-body">${art(entry,costume?'portrait':'',costume?'crop':'')}<span class="tile-status">${status}</span>${badge}</span>
          <b>${entry}</b>
        </button>
        <input type="checkbox" aria-label="Choose ${entry}" data-action="${on(v=>change({['pick'+entry]:v}))}" ${picked?'checked':''}${disabled(unique&&count>0)}>
      </div>`
    }).join('')
    const pageButtons=pages>1?`<div class="paging">${btn(icon('back'),()=>change({listPage:current-1,index:null}),'',current===0,'back-page')}
      ${pages>5?`<select class="stock-page" aria-label="Page" data-action="${on(v=>change({listPage:Number(v),index:null}))}">${Array.from({length:pages},(_,i)=>'<option value="'+i+'"'+(i===current?' selected':'')+'>'+(i+1)+' / '+pages+'</option>').join('')}</select>`:meta((current+1)+' / '+pages)}${btn(next,()=>change({listPage:current+1,index:null}),'',current+1===pages,'forward-page')}</div>`:''
    const number=costume?btn('Collections · '+have+' / '+entries.length,()=>change({summary:true,filter:'',unfinished:false},true),'link',false,'collections')
      :items?meta(s.tab+' · '+visible.length):btn('Collection · '+have+' / '+entries.length,()=>change({summary:true,filter:''},true),'link')
    const gauge=items?'':segments(have,entries.length,18)
    const left=`<div class="stock-line">${number}${gauge}${pageButtons}</div>`+
      (grid?`<div class="stock-grid ${costume?'wardrobe':items?'objects':'equipment'} ${s.tab==='Gems'?'balances':''}">${grid}</div>`:
      '<p class="no-results">No matching entries. Change the group or search.</p>')
    let details='<p class="no-results">Choose a matching entry to see its details.</p>'
    if(chosen){
      const info=items?null:catalog[page][chosen]
      const tag=info?info[1]:(s.tab==='Gems'?'Balance':'Item '+itemId(chosen))
      const visual=costume?'cutout':items?'':'hero'
      const mainArt=costume&& !catalog.native[catalog.figures[chosen]+'.cutout']?'hero':visual
      const poster=`<div class="stock-poster cornered ${items?'item':costume?'outfit':'gear'}">
        <div class="stock-art">${compass()}${art(chosen,mainArt)}</div>
        <div class="poster-type"><small>${tag}</small><h3>${chosen}</h3>${info?stars(info[2])+`<p>${groupOf(chosen)}</p>`:`<b>${format(count)}</b> <span>owned</span>`}</div>
      </div>`
      const editor=unique?
        `<div class="stock-owner">${meta(count?'Owned':'Missing')}${info?meta('ID '+itemId(chosen)):''}</div>`:
        field('Amount',num('amount'+chosen,'Amount',1))+
          `<div class="sumline"><span>After grant</span><b id="result-count" data-owned="${count}">${format(Math.min(2147483647,count+amount(chosen)))}</b></div>`
      details=poster+editor+compact(!unique?btn('Set',()=>grant([chosen],true)):'',
        btn('Grant',()=>grant([chosen]),'minor',unique&&count>0),costume?btn('Karma slots',()=>change({editing:true}),'minor',!count):'',!items?btn('Stats',()=>change({stats:true,level:Math.min(65,growth[info[0]].length)},true)):'')
    }
    const dark=!items&&!costume?toggle('dark','Include Dark Memory weapons'):''
    const many=!items||['Consumables','Materials'].includes(s.tab)
    return toolbar+split(left,details+dark,'stocks')+
      actionBar(`${activePlayer()} · ${selected.length} chosen`,(many?btn(items?'Max all':'Grant all missing',bulk,'minor',false,'grant-missing'):'')+primary('Grant chosen',reviewChosen,!selected.length,'grant-chosen'))
  }

  const upgradeArt={
    Characters:[['Abstract Hunter','Guardian Traveler','Abstract Captain','Abstract Gunman'],['Small Slab Fragment','Medium Slab Fragment','Large Slab Fragment']],
    Inventory:[['Bear · Indy','Bear · Precious','Bear · Sandra','Bear · Patch'],['Remnants: A Place Called Home','Remnants: After the Dream','Remnants: Families and Mountains','Remnants: The Path Unknown'],['Vigor Fragment','Toughness Fragment','Fleetfoot Fragment','Aegis Fragment']],
    'Mass upgrades':[['Bear · Patch','Bear · Precious','Bear · Indy','Bear · Sandra'],['Abstract Captain','Abstract Hunter','Abstract Monster','Abstract Assassin'],['Faith','Phoenix Dagger','Ancient Overlord','Bloodied Broadknife'],['Karma Stone','Dark Karma Stone','Dusk Karma Stone'],['Reborn Swordmaster','Reborn Beast','Reborn Adventurer','Reborn Revolutionary']]
  }
  function upgrades(){
    const work=podStudy.upgrades
    const toolbar=top(tabs(Object.keys(work),'tab','tabs',{index:0}),meta(activePlayer()))
    const rows=work[s.tab]
    const ix=s.index||0
    const [name,n,total]=rows[ix]
    const weapons=name.includes('weapons'),karma=name.includes('karma')
    const pending=s[name]??n
    const before=total-pending
    const eligible=weapons&&!s.dark?Math.max(0,pending-4):pending
    const after=before+eligible
    const entries=rows.map(([label,target,max],i)=>{
      const remain=s[label]??target
      const body=arc(max-remain,max,{size:5,center:art(upgradeArt[s.tab][i][0])})+
        `<span class="desc"><b>${label}</b><span>${segments(max-remain,max,20,i)}</span></span>`+meta(remain+' left')
      return record(body,()=>change({index:i}),ix===i)
    }).join('')
    const extra=weapons?toggle('dark','Include Dark Memory weapons',false,redraw):karma?[1,2,3].map(i=>choose('slot'+i,'Slot '+i,['ATK','HP','DEF','Agility'],['ATK','HP','DEF'][i-1],true)).join(''):''
    const artGroup=upgradeArt[s.tab][ix]
    const icons=artGroup.map(label=>`<div class="change-art${catalog.costumes[label]?' near':''}">${art(label,catalog.costumes[label]?'portrait':'hero',catalog.costumes[label]?'crop':'',label)}</div>`).join('')
    const numeric=`<div class="gain-summary"><div><small>Current</small><b>${before} / ${total}</b></div><div>${next}</div><div><small>After</small><b>${after} / ${total}</b></div>${arc(after,total,{size:5,center:`<b>${Math.round(after*100/total)}%</b>`})}</div>`
    const preview=panel(name,`<div class="gain-icons">${icons}</div>`+numeric+extra)
    const apply=()=>review(name,`Apply to ${eligible} eligible entries? ${backup}`+(karma?`<p>${[1,2,3].map((k,i)=>'Slot '+k+' · '+(s['slot'+k]||['ATK','HP','DEF'][i])).join(' &nbsp; / &nbsp; ')}</p>`:''),'Run',()=>{
      change({[name]:pending-eligible});done('Upgrade previewed')
    })
    return toolbar+split(panel('Available actions',entries),preview,'even upgrade-view'+(karma?' has-karma':''))+
      actionBar(liveNote(),primary('Run upgrade · '+eligible,apply,!eligible))
  }

  // UI units are tenths of one percent, except agility and flat attributes.
  // [default, best roll, maximum] mirrors memoir_service and deckbuilder.raise_.
  const memoOptions={'Critical rate':[250,50,250],'Critical damage':[60,60,360],'ATK %':[50,25,125],'HP %':[25,25,125],'DEF %':[25,25,125],Agility:[12,12,72],'ATK flat':[500,0,9999],'HP flat':[6500,0,9999],'DEF flat':[350,0,9999]}
  const memoPieces=['Piece 1','Piece 2','Piece 3']
  const memoKeys=Object.keys(memoOptions)
  const allMemories=Object.values(catalog.memoirs).flat()
  const memoUnit=(k,n)=>k.endsWith('flat')||k==='Agility'?format(n):(n/10)+'%'
  const legalMemo=()=>s.legal??true
  const memoMain=(i,legal)=>legal?['ATK %','HP %','DEF %',...([[],['Critical rate','Critical damage'],['Agility']][i])]:memoKeys.slice(0,6)
  function selectedMemo(){
    return s.tab==='Build a set'?catalog.memoirs[s.set||series[0]][memoPieces.indexOf(s.piece||'Piece 1')]:s.memoir||allMemories[0]
  }
  function memoState(name=selectedMemo()){
    const legal=legalMemo(),pos=allMemories.indexOf(name)%3,fix=s.tab==='Fix slots'
    const key=(fix?'fix':'create')+name+(legal?'limited':'free')
    const mainKey=key+'main'
    const primary=fix?['ATK %','Critical rate','Agility'][pos]:s[mainKey]||(legal?['ATK %','Critical rate','ATK %'][pos]:['Critical rate','Critical damage','ATK %'][pos])
    const slots=[0,1,2,3].map(i=>{
      const statKey=key+'s'+i,valueKey=key+'n'+i
      const stat=s[statKey]||memoKeys[i]
      const [start,roll,max]=memoOptions[stat]
      const raw=s[valueKey]??(fix?[100,120,50,25][i]:start)
      const amount=+raw
      const cost=roll?Math.ceil(amount/roll):0
      return {statKey,valueKey,stat,raw,amount,max,cost}
    })
    const total=slots.reduce((a,b)=>a+b.cost,0)
    let issue=''
    if(slots.some(r=>r.raw===''||!Number.isInteger(r.amount)||r.amount<0||r.amount>9999))issue='Enter whole values from 0 to 9,999.'
    else if(legal){
      if(new Set(slots.map(r=>r.stat)).size!==4)issue='Use four different stats.'
      else if(slots.some(r=>r.amount>r.max))issue='A slot exceeds its stat limit.'
      else if(total>9)issue='Use at most nine rolls.'
    }
    return {slots,primary,mainKey,total,issue,pos}
  }
  function memoBudget(m){
    const left=legalMemo()?`${m.total} / 9 rolls`:'Custom values'
    const badges=m.slots.map((r,i)=>`<span>${dot(i)} ${legalMemo()?r.cost:format(r.amount)}</span>`).join('')
    return `<div class="roll-label"><span>${left}</span><div>${badges}</div></div>`+
      (legalMemo()?`<svg class="roll-chart" viewBox="0 0 360 13" preserveAspectRatio="none" aria-hidden="true">${Array.from({length:9},(_,i)=>{
        let n=0
        const slot=m.slots.findIndex(r=>(n+=r.cost)>i)
        return `<rect x="${i*40}" width="36" height="13" fill="${visual.ink[slot]||'var(--hair)'}"/>`
      }).join('')}</svg>`:'')
  }
  function memoIssue(){
    if(s.tab==='Build a set'){
      for(const name of catalog.memoirs[s.set||series[0]]){
        const msg=memoState(name).issue
        if(msg)return (name===selectedMemo()?'':name+' · ')+msg
      }
      return ''
    }
    return memoState().issue
  }
  const slotVisual=(r,i)=>`<span>${r.raw===''?'—':memoUnit(r.stat,r.amount)}</span>${rail(r.amount,r.max,i)}`
  function updateSlot(){
    const m=memoState(),issue=memoIssue()
    $('#roll-budget').innerHTML=memoBudget(m)
    m.slots.forEach((r,i)=>$('#slot-plot-'+i).innerHTML=slotVisual(r,i))
    $('#roll-note').textContent=issue||'Enter percentages ×10. 125 gives 12.5%.'
    $('#roll-note').classList.toggle('warning',!!issue)
    $('.sheet .command .strong').disabled=!!issue
  }
  function memoirs(){
    const nav=tabs(['Build a set','Sets','Fix slots','Mass actions'])
    const total=[32,16,11][playerId()-1]??0
    const ownedMemos=allMemories.slice(0,total)
    if(s.tab==='Sets'){
      const selected=s.set||series[0]
      const list=series.map((key,i)=>btn(art(catalog.memoirs[key][0],'hero','crop')+`<span><b>${key}</b><small>${catalog.sets[key][0]}</small></span>`+next,
        ()=>change({set:key}),'shelf-row'+(selected===key?' marked':''),false,'series-'+i)).join('')
      const pictures=catalog.memoirs[selected].map((n,i)=>btn(`<span class="memo-name">Piece ${i+1}</span>${art(n,'hero')}<span class="memo-caption">${n}</span>`,()=>change({tab:'Build a set',piece:memoPieces[i]},true),'memo-piece')).join('')
      return top(nav,meta(series.length+' sets · '+allMemories.length+' pieces'))+
        split('<div class="shelves">'+list+'</div>',panel(selected,`<div class="memo-tiles">${pictures}</div>`+
          catalog.sets[selected].map((text,i)=>`<div class="memo-perk"><b>${i+2} pieces</b><span>${text}</span></div>`).join('')),'lookbook memoir-craft')+
        actionBar('Select a piece to edit its stats.',primary('Build this set',()=>change({tab:'Build a set',piece:'Piece 1'},true)))
    }
    if(s.tab==='Mass actions'){
      const n=s.maxed?0:Math.round(total*.40625)
      const summary=`<div class="memo-totals">${ring([total-n,n],total,'Owned')}<div>${pair('Level 15',total-n)}${pair('Below 15',n)}${pair('After upgrade',total+' / '+total)}</div></div>`
      const pieces=ownedMemos.map((name,i)=>btn(art(name,'hero','',name)+`<small>Lv. ${s.maxed||i>=n?15:6+i%9}</small>`,()=>change({tab:'Fix slots',memoir:name}),'owned-memo')).join('')
      return top(nav,meta(activePlayer()))+
        split(panel('Collection · '+total+' owned',`<div class="owned-memos">${pieces}</div>`),panel('Upgrade to level 15',summary+'<p>Every owned memoir reaches level 15. Secondary stats stay the same.</p>'),'even')+
        actionBar(liveNote(),primary('Upgrade all',()=>review('Upgrade all memoirs','Upgrade '+n+' memoirs. '+backup,'Run',()=>{change({maxed:true});done('Upgrade previewed')}),!n))
    }
    const build=s.tab==='Build a set',legal=legalMemo()
    if(!total&&s.tab==='Fix slots')return top(nav)+panel('No memoirs','Build a set to start this player’s collection.')
    const name=selectedMemo(),m=memoState()
    const chooseSet=build?choose('set','Set',series,series[0],true):choose('memoir','Owned',ownedMemos,allMemories[0],true)
    const cards=catalog.memoirs[s.set||series[0]].map((entry,i)=>btn(
      `<span class="memo-name">${memoPieces[i]}</span>${art(entry,'hero')}<span class="memo-caption">${entry}</span>`,()=>change({piece:memoPieces[i]}),'memo-piece'+(entry===name?' marked':''))).join('')
    const pieceView=build?`<div class="memo-tiles">${cards}</div>`:`<div class="fix-piece">${art(name,'hero')}<div>
      <span class="instrument">Original slots</span>
      ${['Critical rate','Critical damage','ATK %','HP %'].map((k,i)=>`<div><span>${k}</span><b>${memoUnit(k,[100,120,50,25][i])}</b></div>`).join('')}</div></div>`
    const slots=m.slots.map((r,i)=>{
      const select=choose(r.statKey,'Slot '+(i+1),memoKeys.slice(0,legal?6:9),r.stat,v=>change({[r.valueKey]:memoOptions[v][0]}))
      return `<div class="slot">${select}${num(r.valueKey,'Slot '+(i+1)+' value',+r.raw,legal?r.max:9999)}
        <span class="slot-plot" id="slot-plot-${i}">${slotVisual(r,i)}</span></div>`
    }).join('')
    const issue=memoIssue()
    const info=build?choose(m.mainKey,'Primary',memoMain(m.pos,legal),m.primary,true):pair('Primary · fixed',m.primary)
    const detail=panel(name+' · '+(build?'Lv. 15':'Fix slots'),info+slots+
      `<div class="visual-note${issue?' warning':''}" id="roll-note" aria-live="polite">${issue||'Enter percentages ×10. 125 gives 12.5%.'}</div>`)
    const label=build?'Grant set at Lv. 15':'Rewrite slots'
    const apply=()=>{
      if(!valid()||memoIssue())return
      const names=build?catalog.memoirs[s.set||series[0]]:[name]
      const details=names.map(n=>{
        const row=memoState(n)
        return `<span>${art(n,'','token')}<b>${n} · ${row.primary}</b><em>${legal?row.total+' rolls':'Custom'}</em></span>`
      }).join('')
      review(label,(build?s.set||series[0]:name)+' · '+backup+`<span class="grant-recap">${details}</span>`,build?'Grant set':'Rewrite')
    }
    return top(nav,toggle('legal','Game-legal only',true,redraw))+
      split(chooseSet+pieceView+`<div id="roll-budget">${memoBudget(m)}</div>`,detail,'even memoir-craft')+
      actionBar(liveNote(),primary(label,apply,!!issue))
  }

  // Measured Arena results are two 64-lineup samples of Bunker's all-maxed bake.
  const plans={burst:'Burst',compromise_counter:'Compromise counter',tank:'Tank & provoke',stall:'Stall',mono:'Mono-element',dauntless:'Dauntless'}
  const effects={from_start:'From start',compromise:'Compromise',revive:'Revive',cleanse:'Cleanse',provoke:'Provoke',dauntless:'Dauntless',indomitable:'Indomitable'}
  const elements=['Fire','Water','Wind','Light','Dark']
  const scoreKeys=['HP','ATK','DEF','Agility','Crit','Crit DMG']
  const partySlots=['Left','Middle','Right']
  const allRanks=Object.values(catalog.arena)
  const unit=id=>catalog.roster[id]
  const scoreCeil=[800000,80000,8000,3000,1000,2200]
  const rosterCeil=scoreKeys.map((label,i)=>Math.max(...Object.values(catalog.roster).map(u=>u.stats[i])))
  const effectCount=(list,id)=>list.filter(row=>row.effects.includes(id)).length
  const forecast={Fire:'Fiery',Water:'Soggy',Wind:'Windy',Light:'Bright',Dark:'Bleak'}
  const filterPages=['Strategy','Characters','Effects','Elements','Minimums']

  const defenses=Object.values(catalog.defense)
  const deckGoals=['Attack','Defense','Subjugation']
  const alwaysOwned=[34048,34020,32035,31032,35036,33029,31025,32022,31015,33025]
  const owners=()=>state.users?.players??[['Lumen',74],['Aster',28],['Nox',6]]
  const sampleHas=id=>playerId()<=3&&(alwaysOwned.slice(0,[10,5,3][playerId()-1]).includes(+id)||id%(playerId()+2)===0)
  // Ownership and missing pieces belong to the example player. The displayed
  // win rates always describe the bundled general matchups in All maxed.
  const needs=id=>sampleHas(id)?((id+playerId())%5===0?1:0):1+id%3
  const toAdd=deck=>deck.party.reduce((n,id)=>n+needs(id),0)
  const ownLimit=()=>s.own==='What I own'&&s.allow!=='All'?Number(s.allow??2):Infinity
  const isBoss=()=>s.tab==='Subjugation'
  const isDefense=()=>s.tab==='Defense'
  const rankingKey=()=>isDefense()?'defense':'attack'
  const deckRows=()=>isDefense()?defenses:allRanks
  const isFilter=k=>['strategy',...partySlots].includes(k)||/^(roster|must|skip|min)/.test(k)
  const filterCount=()=>Object.keys(s).filter(k=>isFilter(k)&&s[k]&&!['any','Any','0'].includes(s[k])).length
  const filterButton=from=>btn(icon('options')+' Filters'+(filterCount()?' · '+filterCount():''),()=>change({screen:'filters',fromPage:from,filter:'',index:0},true))
  const goalSet=(goal,screen)=>change({tab:goal,screen,index:0,member:0,filter:'',phase:0,variant:0,gear:5,compareTo:null},true)
  const chooseGoals=()=>`<nav class="tabs quick-goal" aria-label="Deck for">${deckGoals.map(goal=>btn(goal,()=>goalSet(goal,'results'),s.tab===goal?'active':'')).join('')}</nav>`
  function deckOwner(){
    const options=owners().map((p,i)=>p?`<option value="${i+1}"${playerId()===i+1?' selected':''}>${escapeHtml(p[0])} · Lv. ${p[1]}</option>`:'').join('')
    return field('Player',`<select aria-label="Player" data-action="${on(value=>{
      setProfile(+value)
      Object.assign(state[stateKey('decks')]??={},{screen:'setup',tab:s.tab})
      redraw(true)
    })}">${options}</select>`)
  }
  const opponents=[['General best',[]],['Sol · 2,840 pts',[31032,35036,33029]],['Nocturne · 2,640 pts',[32032,32022,32035]],['Iris · 2,290 pts',[32035,31015,35036]]]
  const gods=elements.map(e=>forecast[e]+' Cursed God')
  const selectedBoss=()=>Math.max(0,gods.indexOf(s.boss))
  const supportChoice=()=>choose('boss','Boss',gods,gods[0],()=>change({phase:0,variant:0},true))+choose('difficulty','Difficulty',['5','4','3','2','1'],'5',true)
  const deckPurpose=[
    ['Arena offense','Rank by attack win rate',35036],
    ['Arena defense','Rank by defense win rate',34020],
    ['Three phases','Build for total damage',34048]
  ]
  function deckSetup(){
    const goal=deckGoals.indexOf(s.tab)
    const cards=deckGoals.map((title,i)=>{
      const [sub,desc,id]=deckPurpose[i],chosen=i===goal
      const plate=`<span class="class-art">${compass()}${art(unit(id).art,'cutout','crop')}</span>`
      const name=`<span class="deck-class"><small>${sub}</small><b>${title}</b><em>${desc}</em></span>`
      return `<button type="button" aria-label="${title}" aria-pressed="${chosen}" class="goal-card goal-${i} cornered ${chosen?'goal-selected':''}" data-action="${on(()=>goalSet(title,'setup'))}">${plate}${name}<i></i></button>`
    }).join('')
    const own=s.own==='What I own'
    const baseOptions=`<div class="source-choice">${['What I own','All maxed'].map(k=>btn(k,()=>change({own:k,index:0}),s.own===k?'active':'')).join('')}</div>`
    const details=own?choose('allow','Allow up to',['0','1','2','3','5','10','20','All'],'2',true)+'<p class="explain">Missing pieces may be added when writing a deck.</p>':
      '<p class="explain">Rank every costume at full strength. Review additions and upgrades before writing.</p>'
    const opt=opponents.find(([o])=>o===s.against)||opponents[0]
    const versus=choose('against','Against',opponents.map(row=>row[0]),'General best',()=>change({index:0}))+
      (opt[1].length?`<div class="vs-side">${partyArt(opt[1])}<span>${opt[1].map(id=>unit(id).character).join(' · ')}<small>Example opponent · General estimates</small></span></div>`:
        `<div class="vs-side">${partyArt(deckRows()[0].party)}<span>General best<small>Top ${s.tab.toLowerCase()} lineup · ${deckRows()[0][rankingKey()]}% win rate</small></span></div>`)
    const scenario=isBoss()?`<div class="hunt-select">${supportChoice()}</div>`:versus
    const title=isBoss()?'Subjugation target':'Arena opponent'
    const scope=own?'What I own · '+(s.allow==='All'?'Any additions':(s.allow||'2')+' additions allowed'):'All maxed · '+(isBoss()?'Nine characters':'General rankings')
    const inspect=()=>change({screen:'results',index:0,filter:'',variant:0},true)
    return top(heading('Deck for'),deckOwner())+
      `<div class="builder-intro"><div class="goal-options">${cards}</div>
      <div class="setup-fields">${panel('Build from',baseOptions+details)}${panel(title,scenario)}</div></div>`+
      actionBar(scope,filterButton('setup')+primary(isBoss()?'Find loadouts':'Find '+s.tab.toLowerCase()+' decks',inspect,false,'find-build'))
  }
  function deckOptions(){
    return deckRows().filter(row=>{
      if(toAdd(row)>ownLimit())return false
      if(s.strategy&&s.strategy!=='any'&&!row.strategy.includes(s.strategy))return false
      if(Object.keys(effects).some(k=>s['must'+k]&&!row.effects.includes(k)))return false
      if(partySlots.some((slot,i)=>s[slot]&&s[slot]!=='Any'&&unit(row.party[i]).element!==s[slot]))return false
      if(row.party.some(id=>s['skip'+unit(id).element]||s['roster'+id]===2))return false
      if(Object.keys(catalog.roster).some(id=>s['roster'+id]===1&&!row.party.includes(+id)))return false
      return ![0,1,3,4].some(i=>row.party.some(id=>unit(id).stats[i]<Number(s['min'+i]||0)))
    }).sort((a,b)=>s.sort==='Force'?b.force-a.force:s.sort==='Fewest to add'?toAdd(a)-toAdd(b):a.rank-b.rank)
  }
  function bestParty(filtered){return filtered.length?portraits(filtered[0].party,()=>change({screen:'results',index:0}))+`<div class="match-summary">${meta('ATK '+filtered[0].attack+'%')}${meta('DEF '+filtered[0].defense+'%')}${meta('Force '+format(filtered[0].force))}</div>`:'<p>No matching lineup. Remove one requirement or clear the filters.</p>'}
  function updateMatches(){
    const out=$('#match-count')
    if(!out)return
    const filtered=deckOptions(),preview=$('#best-match')
    out.textContent=filtered.length+' / '+deckRows().length+' match'
    if(preview&&preview.dataset.rank!==String(filtered[0]?.rank??0)){
      preview.dataset.rank=filtered[0]?.rank??0
      preview.innerHTML=bestParty(filtered)
    }
  }
  function partyArt(party,shape='mini'){
    return `<span class="party ${shape}">${party.map(id=>art(unit(id).art,shape==='mini'?'':'portrait','crop',unit(id).character)).join('')}</span>`
  }
  const elementTag=element=>`<span class="element ${element.toLowerCase()}"><i></i>${element}</span>`
  function portraits(party,fn,active=-1){
    return `<div class="portraits">${party.map((id,i)=>{
      const u=unit(id)
      return btn(art(u.art,'portrait','crop')+elementTag(u.element)+`<span class="fighter-name"><strong>${u.character}</strong><small>${u.outfit}</small></span>`,()=>fn(i),'character-tile cornered'+(active===i?' chosen':''))
    }).join('')}</div>`
  }
  function deckFilters(){
    const nav=tabs(filterPages,'filterTab')
    const toolbar=top(nav,`<span id="match-count" class="meta">${deckOptions().length} / ${deckRows().length} match</span>`)
    const filtered=deckOptions()
    const left=panel('Best matching lineup',`<div id="best-match" data-rank="${filtered[0]?.rank??0}">${bestParty(filtered)}</div>`)
    const show=()=>change({screen:'results',index:0,variant:0,filter:''},true)
    const reset=()=>{
      for(const key of Object.keys(s)){
        if(isFilter(key))delete s[key]
      }
      change({filter:''})
    }
    let body
    if(s.filterTab==='Strategy'){
      const rows=Object.entries({any:'Any strategy',...plans}).map(([key,label])=>{
        const n=deckRows().filter(x=>key==='any'||x.strategy.includes(key)).length
        return btn(`<span>${label}</span>${rail(n,deckRows().length,1)}${meta(n)}`,()=>change({strategy:key}),'plan-row'+((s.strategy||'any')===key?' active':''))
      }).join('')
      body=split(panel('Lineups by strategy',rows),left,'even scout')
    }else if(s.filterTab==='Characters'){
      const choices=Object.entries(catalog.roster).sort((a,b)=>a[1].character.localeCompare(b[1].character)).map(([id,u])=>{
        const tag=s['roster'+id]||0
        return `<button class="roster-option choice-${tag}" title="${escapeHtml(u.outfit)}" data-row="${escapeHtml(u.character)} ${escapeHtml(u.outfit)} ${id}" data-action="${on(()=>change({['roster'+id]:(tag+1)%3}))}" aria-label="${u.outfit} · ${['Any','Required','Excluded'][tag]}">
          ${art(u.art,'','avatar')}<span>${u.character}<small>${['Any','Required','Excluded'][tag]}</small></span></button>`
      }).join('')
      body=split(`<div class="roster-top">${searchBox('Find a character')}<span class="visual-note">Select to require, exclude or clear</span></div><div class="roster">${choices}</div>`+blank,left,'scout roster-pane')
    }else if(s.filterTab==='Effects'){
      body=split(panel('Required effects',Object.entries(effects).map(([k,name])=>toggle('must'+k,`<span>${name}</span>${segments(effectCount(deckRows(),k),deckRows().length,16,2)}`,false,redraw)).join('')),left,'even scout')
    }else if(s.filterTab==='Elements'){
      const slots=partySlots.map(slot=>choose(slot,slot,['Any',...elements],'Any',true)).join('')
      const exclude=elements.map(e=>btn(elementTag(e),()=>change({['skip'+e]:!s['skip'+e]}),s['skip'+e]?'active':'')).join('')
      body=split(panel('Element by position',slots)+panel('Exclude from lineup',`<div class="chipline affinity">${exclude}</div>`),left,'even scout')
    }else{
      const minimums=[3,0,1,4].map(i=>field(scoreKeys[i]+(i===4?' (‰)':''),num('min'+i,scoreKeys[i],0,scoreCeil[i]))).join('')
      body=split(panel('Minimum for every slot',minimums+'<p class="note">This study filters on level-90 base stats before equipment.</p>'),left,'even scout')
    }
    return toolbar+body+actionBar(s.tab+' · '+deckRows().length+' sample lineups',btn('Build setup',()=>change({screen:'setup',filter:''},true))+btn('Clear filters',reset)+primary(isBoss()?'Show loadouts':'Show decks',show))
  }
  function deckDetail(deck){
    const selected=s.member??0
    const who=deck.party[selected]
    const u=unit(who)
    const nav=top(innerBack('Rankings',()=>change({screen:'results'})),meta((isBoss()?'Phase '+((s.phase||0)+1):s.tab+' · Rank '+format(deck.rank))+' · '+format(deck.force)+' Force'))
    const stats=u.stats.map((value,i)=>`<div class="stat-line"><span>${scoreKeys[i]}</span>${rail(value,rosterCeil[i],i%4)}<b>${i>=4?value/10+'%':format(value)}</b></div>`).join('')
    const chart=radar(['HP','ATK','DEF','AGI','CRIT','DMG'],u.stats.map((x,i)=>x/rosterCeil[i]),'Scale · Maxima in the '+Object.keys(catalog.roster).length+'-costume roster. '+scoreKeys.map((k,i)=>k+' '+u.stats[i]).join(', '))
    const slotNames=['Main','Sub 1','Sub 2','Ally','Debris','Set']
    const slot=s.gear??5
    const [asset,title]=u.gear[slot]
    const gear=u.gear.map(([key,name],i)=>btn(art(key,'','token',name)+`<small>${slotNames[i]}</small>`,()=>change({gear:i}),'gear-piece'+(i===slot?' viewed':''))).join('')
    return nav+split(panel('Select a position',portraits(deck.party,i=>change({member:i}),selected)+`<div class="kit-list">${gear}</div>`),
      panel(u.character+' · Lv. 90 base stats',`<div class="base-stats">${chart}<div>${stats}</div></div>`+`<div class="kit-info">${art(asset,'','token')}<span><small class="instrument">${u.role} · ${u.element} · ${slotNames[slot]}</small><b>${title}</b></span></div>`),'even detail-loadout')+
      actionBar('Base stats relative to '+Object.keys(catalog.roster).length+' costumes.',btn('Why this build?',()=>change({screen:'why'},true))+primary('Write deck',()=>change({screen:'raises'},true)))
  }

  const goBackList=()=>change({screen:'results'},true)
  const selectMember=member=>change({screen:'detail',member,gear:5},true)
  function rateSummary(deck){
    return `<div class="vs-rates">${['Attack','Defense'].map((key,i)=>{
      const n=deck[key.toLowerCase()]
      return `<div><div>${key} <b>${n}%</b></div>${segments(n,100,24,i)}</div>`
    }).join('')}<div class="deck-force"><span class="instrument">Force</span><b>${format(deck.force)}</b></div></div>`
  }
  function deckCompare(ranked,chosen){
    const alt=ranked.filter((d,i)=>i!==chosen)
    const reference=ranked[chosen],other=alt.find(d=>d.rank===+s.compareTo)||alt[0]
    const column=(d,position)=>{
      const dif=(num,kind)=>{
        const diff=num-reference[kind]
        return position&&diff?`<em class="delta ${diff>0?'up':'down'}">${diff>=0?'+':'−'}${format(Math.abs(diff))}${kind==='force'?'':' pp'}</em>`:''
      }
      const attr=[['Attack','attack'],['Defense','defense'],['Force','force']].map(([label,key],i)=>{
        const value=d[key]
        return `<div class="compare-line"><span>${label}</span>${rail(value,key==='force'?Math.max(other.force,reference.force):100,i)}<b>${format(value)}${key==='force'?'':'%'}</b>${dif(value,key)}</div>`
      }).join('')
      return panel('Rank '+format(d.rank)+' · '+toAdd(d)+' to add',portraits(d.party,member=>change({member,screen:'detail',index:ranked.indexOf(d)},true))+attr)
    }
    const select=field('Compare with',`<select aria-label="Compare with" data-action="${on(value=>change({compareTo:value}))}">${alt.map(d=>`<option value="${d.rank}"${d===other?' selected':''}>Rank ${format(d.rank)}</option>`).join('')}</select>`)
    return top(compact(innerBack('Rankings',goBackList),meta(s.tab+' · Rank '+format(reference.rank))),select)+
      split(column(reference,false),column(other,true),'even duel')+
      actionBar('Rate differences use percentage points.',btn('Keep #'+format(reference.rank),goBackList)+
        primary('Use #'+format(other.rank),()=>change({screen:'results',index:ranked.indexOf(other),compareTo:reference.rank},true)))
  }
  function rankCurve(key,deck){
    const stats=catalog.traces[key],total=stats.total
    const x=v=>34+416*Math.log10(v)/Math.log10(total)
    const y=v=>10+134*(1-v/100)
    const coords=stats.sampled.map(([n,v])=>[x(n),y(v)]),path=coords.map(([x,y],i)=>(i?'L':'M')+x.toFixed(1)+' '+y.toFixed(1)).join(' ')
    const marker=deck?`<path d="M${x(deck.rank)} 144V${y(deck[key])}H34" fill="none" stroke="var(--terra)" stroke-dasharray="3 3"/>
      <circle cx="${x(deck.rank)}" cy="${y(deck[key])}" r="4.3" fill="var(--terra)" stroke="var(--paper)"/>`:''
    return `<svg class="rank-curve" viewBox="0 0 472 166" role="img" aria-label="${key} win rate by rank. Highest ${stats.sampled[0][1]}%, lowest ${stats.sampled.at(-1)[1]}%.">
      ${[0,25,50,75,100].map(v=>`<path d="M34 ${y(v)}H450" stroke="var(--hair)" stroke-dasharray="3 3"/><text x="29" y="${y(v)+3}" text-anchor="end">${v}%</text>`).join('')}
      ${[1,10,100,1000,10000,total].map(v=>`<text x="${x(v)}" y="161" text-anchor="middle">${v>=1000?v/1000+'k':v}</text>`).join('')}
      <path d="${path}V144H34Z" fill="var(--ocean)" opacity=".17"/>
      <path d="${path}" fill="none" stroke="var(--ocean)" stroke-width="2.2"/>${marker}
    </svg>`
  }
  function distribution(deck){
    const key=rankingKey(),stats=catalog.traces[key]
    const current=s.bucket??Math.floor((deck?.[key]??50)/5)
    const counts=stats.byFive,peak=Math.max(...counts)
    const span=i=>i*5+'–'+(i+1)*5+'%'
    const bars=counts.map((v,i)=>{
      const h=v?Math.max(1,98*v/peak):0
      const title=span(i)+' · '+format(v)+' decks'
      return `<button type="button" aria-label="${title}" title="${title}" aria-pressed="${i===current}" data-action="${on(()=>change({bucket:i}))}">
        <svg viewBox="0 0 12 100" preserveAspectRatio="none"><path fill="currentColor" d="M0 ${100-h}H12V100H0Z"/></svg></button>`
    }).join('')
    const first=panel('Win rate by rank · Log scale',rankCurve(key,deck)+
      `<div class="rank-key">${deck?partyArt(deck.party)+meta('Rank '+format(deck.rank))+`<b>${deck[key]}%</b>`:'No deck selected'}</div>`)
    const tail=counts.slice(current).reduce((a,b)=>a+b,0)
    const second=panel('Decks by win rate',`<div class="histogram">${bars}</div><div class="hist-scale"><span>0%</span><span>25%</span><span>50%</span><span>75%</span><span>100%</span></div>`+
      pair(span(current),format(counts[current])+' decks')+pair('At least '+current*5+'%',format(tail)+' / '+format(stats.total)))
    return top(innerBack('Rankings',goBackList),meta(s.tab+' · All maxed · General best'))+
      split(first,second,'even ranking-data')+
      actionBar(format(stats.total)+' ranked entries · All filters off',btn(isDefense()?'Show attack':'Show defense',()=>change({tab:isDefense()?'Attack':'Defense',bucket:null,index:0}))+primary('View decks',goBackList))
  }
  function rationale(deck){
    const rows=deck.party.map((id,i)=>{
      const u=unit(id)
      return record(art(u.art,'','avatar')+description(u.character+' · '+u.outfit,partySlots[i]+' · '+u.role)+elementTag(u.element),()=>change({member:i,gear:0}),s.member===i)
    }).join('')
    const i=s.member??0,id=deck.party[i],chosen=unit(id)
    const explain={
      burst:'Burst',compromise_counter:'Compromise counter',tank:'Tank & provoke',stall:'Stall',mono:'Mono-element',dauntless:'Dauntless'
    }
    const membership=deck.strategy.map(k=>explain[k]).filter(Boolean)
    const signals=deck.effects.map(k=>effects[k]).join(' · ')
    const effectiveness=isBoss()?'Illustrative loadout':s.tab+' · '+deck[rankingKey()]+'% win rate'
    const total=catalog.traces[rankingKey()].appearances[id]||0
    const frequency=isBoss()?'':`<div class="appearance">${meta('Top 1,000 · '+s.tab)}<b>${total} appearances</b>${rail(total,1000,2)}</div>`
    const kit=chosen.gear.map(([asset,name],i)=>btn(art(asset,'','token')+description(name,['Main','Sub 1','Sub 2','Companion','Debris','Memoir set'][i]),()=>change({screen:'detail',gear:i},true),'member-kit')).join('')
    return top(innerBack('Rankings',goBackList),meta(effectiveness))+
      split(panel(membership.join(' / ')||'Lineup',rows+(signals?`<p class="note">${signals}</p>`:'')),
        panel(chosen.character+' · Gear',`<div class="kit-grid">${kit}</div>`+frequency),'even lineup-why')+
      actionBar('Select a piece to see its slot and character.',btn('View stats',()=>change({screen:'detail'},true))+primary('Write deck',()=>change({screen:'raises'},true)))
  }
  const raisedFlag=id=>s['raise-'+id]??(s.own==='All maxed')
  const selectedCostumes=decks=>decks.flatMap(d=>d.party)
  function raiseSummary(decks){
    const raises=selectedCostumes(decks).filter(sampleHas)
    const added=decks.reduce((total,deck)=>total+toAdd(deck),0)
    return `${added} pieces to add · ${raises.filter(raisedFlag).length} to raise`
  }
  function raisePieces(decks){
    const ids=selectedCostumes(decks),owned=ids.filter(sampleHas)
    const line=(id,i)=>{
      const u=unit(id),missing=needs(id)
      const note=missing?missing+' to add':'Complete'
      return `<div class="owned-piece">${art(u.art,'','avatar')}${description(u.outfit,u.character+' · '+(isBoss()?'Phase '+(1+Math.floor(i/3)):partySlots[i]))}${meta(note)}</div>`
    }
    const options=owned.map((id,i)=>{
      const head=unit(id).character,from=50+(id%4)*10
      const label=`<span>${head}<small>Lv. ${from} → 90 · ${id%2?'Rank 10':'Mythic Slab'}</small></span>`
      return toggle('raise-'+id,label,s.own==='All maxed',redraw)
    }).join('')
    const left=panel(isBoss()?'Three phases · Nine positions':'Incoming lineup',ids.map(line).join(''))
    const changes=panel('Raise what you own?',(options||'<p>No owned costumes in this selection.</p>')+
      '<p class="note">Raising a character can affect your other decks. The live builder recalculates the score here.</p>')
    return top(innerBack('Rankings',goBackList),meta(exampleName()+' · '+s.own))+
      split(left,changes,'even preparation')+
      actionBar(raiseSummary(decks),btn('Cancel',goBackList)+primary(isBoss()?'Review phases':'Choose slots',()=>change({screen:'write',dest:'Arena'},true)))
  }
  const existingSlot=(target,i)=>[0,2,7].includes(i)?(target==='Arena'?allRanks:defenses)[i+1].party:null
  function deckWrite(decks){
    const sub=isBoss(),deck=decks[0]
    const places=['Arena','Loadout']
    if(!places.includes(s.dest))s.dest='Arena'
    const positions=Array.from({length:sub?3:15},(_,i)=>i)
    const picked=sub?positions.map(i=>'Subjugation '+(101+i)):places.flatMap(d=>positions.filter(i=>s['write'+d+i]).map(i=>d+' '+twoDigits(i+1)))
    const replaceExisting=sub||places.some(d=>positions.some(i=>s['write'+d+i]&&existingSlot(d,i)))
    const slots=positions.map(i=>{
      const current=existingSlot(s.dest,i)
      const key='write'+s.dest+i
      const active=sub||s[key]
      const faces=sub?partyArt(decks[i].party):current?partyArt(current):'<span class="empty-party"><i></i><i></i><i></i></span>'
      const note=sub?'Phase '+(i+1):s.dest==='Arena'&&i===0?'Defense':current?'In use':'Empty'
      return `<label class="write-slot ${active?'target':''}"><input type="checkbox" aria-label="${sub?'Phase '+(i+1):s.dest+' '+twoDigits(i+1)}" data-action="${on(v=>change({[key]:v}))}" ${active?'checked':''} ${sub?'disabled':''}>
        ${meta(sub?101+i:twoDigits(i+1))}<b>${note}</b>${faces}${meta(active?(current||sub?'Replace':'Fill'):'–')}</label>`
    }).join('')
    const source=decks[sub?s.phase||0:0].party
    const detail=panel(sub?'Replace all three phases':'Incoming · Rank '+format(deck.rank),
      portraits(source,member=>change({screen:'detail',member}))+`<div class="selected-slots">${picked.length?picked.join('  ·  '):'Select one or more destinations.'}</div>`)
    const verb=replaceExisting?'Replace':'Write'
    const apply=()=>review(sub?'Write to Subjugation':verb+' selected decks',`${verb} ${picked.join(', ')}? ${raiseSummary(decks)}. ${backup}`,verb,()=>{
      for(const k in s)if(k.startsWith('write'))delete s[k]
      change({screen:'results'},true)
      done('Deck changes previewed')
    })
    return top(compact(innerBack('Upgrades',()=>change({screen:'raises'},true)),sub?meta('Subjugation'):tabs(places,'dest')),meta(picked.length+' selected'))+
      split(panel(sub?'Destination slots':'Destinations · 15 '+s.dest+' slots',slots),detail,'even writing')+
      actionBar(sub?'One backup covers the three phases.':activePlayer()+' · Selections carry across tabs',primary('Review',apply,!picked.length))
  }
  const buildStart=()=>change({screen:'setup',filter:''},true)
  const rankingTools=()=>top(compact(innerBack('Build',buildStart),chooseGoals()),compact(meta(exampleName()),filterButton('results')))
  function noBuild(){
    const clear=()=>{
      for(const k of Object.keys(s))if(isFilter(k))delete s[k]
      change({own:'All maxed',filter:'',index:0,variant:0,screen:'results'},true)
    }
    const title=isBoss()?'No three-phase loadout':'No decks match'
    const body=isBoss()?'Each phase needs three distinct characters. Try allowing more missing pieces or removing a requirement.':'Try a larger addition limit, a different source or fewer filters.'
    return rankingTools()+split(panel('Current build',pair('Deck for',s.tab)+pair('Build from',s.own)+pair('Filters',filterCount())),panel(title,'<p>'+body+'</p>'),'even')+
      actionBar('No results in this sample.',btn('Edit setup',buildStart)+primary('Clear constraints',clear))
  }
  // Sample phase assignments respect the nine distinct characters. Damage
  // is illustrative. The live search runs a separate simulation for the boss.
  function phaseGroups(rows){
    const results=[],seen=new Set()
    for(const first of rows){
      const decks=[],names=new Set()
      let added=0
      for(const d of [first,...rows]){
        const ids=d.party.map(id=>unit(id).characterId)
        if(new Set(ids).size!==3||ids.some(id=>names.has(id))||added+toAdd(d)>ownLimit())continue
        decks.push(d)
        added+=toAdd(d)
        ids.forEach(id=>names.add(id))
        if(decks.length===3)break
      }
      const key=decks.map(d=>d.rank).sort((a,b)=>a-b).join('/')
      if(decks.length===3&&!seen.has(key)){seen.add(key);results.push(decks)}
      if(results.length===3)break
    }
    return results
  }
  function subjugation(groups){
    const idx=Math.min(s.variant||0,groups.length-1)
    const decks=groups[idx]
    const element=elements[selectedBoss()],lv=Number(s.difficulty||5)
    const waveTimes=catalog.bosses[element][lv][1]
    const rates=[[23,42,60],[28,31,51],[22,35,51],[24,33,39],[14,36,41]][selectedBoss()]
    const amounts=rates.map((n,i)=>Math.round(n*(1+(5-lv)*.17)*(1-idx*(.05+i*.022))))
    const sum=amounts.reduce((n,x)=>n+x,0),active=s.phase||0
    const breakdown=amounts.map((d,i)=>btn(`<span>${dot(i)} Phase ${i+1}</span>${rail(d,Math.max(...amounts),i)}<b>${d}M</b>`,()=>change({phase:i}),'plan-row wave'+(i===active?' active':''))).join('')
    const phases=decks.map((d,i)=>btn(`<span>${i+1}</span>`+partyArt(d.party),()=>change({phase:i}),active===i?'active':'')).join('')
    const overview=`<div class="wave-chart">${ring(amounts,sum+'M','Damage')}<div>${breakdown}</div></div><div class="phase-row">${phases}</div>`
    const variants=groups.map((d,i)=>btn('Build '+(i+1),()=>change({variant:i,phase:0}),'variant'+(i===idx?' active':''))).join('')
    const details=portraits(decks[active].party,selectMember)+
      `<div class="match-summary">${meta(waveTimes[active]+'s')}${meta(amounts[active]+'M damage')}${meta(format(decks[active].force)+' Force')}</div>`
    const name=forecast[element]+' Cursed God'
    return rankingTools()+split(panel(name+' · Difficulty '+lv,overview+`<div class="variants">${variants}</div>`),panel('Phase '+(active+1)+' · Lineup',details),'even sub-battle')+
      actionBar('Illustrative damage · '+s.own,btn('Change boss',buildStart)+primary('Write to Subjugation',()=>change({screen:'raises'},true)))
  }
  function arenaResults(ranked,chosen){
    const deck=ranked[chosen]
    const order=s.sort||'Best match'
    const rows=ranked.map((d,i)=>{
      const value=order==='Force'?format(d.force):order==='Fewest to add'?'+'+toAdd(d):d[rankingKey()]+'%'
      const data=meta('#'+format(d.rank))+partyArt(d.party)+`<b class="score">${value}</b>`
      return record(data,()=>change({index:i,compareTo:null}),i===chosen)
    }).join('')
    const list=`<div class="rank-head">${heading(ranked.length+' decks')}${choose('sort','Sort',['Best match','Force','Fewest to add'],order,()=>change({index:0,compareTo:null},true))}</div>`+rows
    const plansText=deck.strategy.map(k=>plans[k]).join(' / ')||'General best'
    const preview=panel('Rank '+format(deck.rank)+' · '+plansText,
      portraits(deck.party,selectMember)+rateSummary(deck)+
      `<div class="rank-links"><span>${toAdd(deck)} to add</span>${btn('Why this build?',()=>change({screen:'why',member:0},true),'link')}${btn('Rank chart',()=>change({screen:'distribution',bucket:null},true),'link')}</div>`)
    const note=s.against&&s.against!=='General best'?'Example opponent · General win rates':s.own==='What I own'?'Owned sample · All maxed estimates':'All maxed · Simulated win rates'
    return rankingTools()+split(list,preview,'arena-grid')+
      actionBar(note,btn('Compare',()=>change({screen:'compare'},true),'minor',ranked.length<2)+btn('View stats',()=>selectMember(0))+primary('Write deck',()=>change({screen:'raises'},true)))
  }
  function decks(){
    if(!deckGoals.includes(s.tab))s.tab='Attack'
    s.own??='All maxed'
    s.screen??='setup'
    if(s.screen==='setup')return deckSetup()
    if(s.screen==='filters')return deckFilters()
    const ranked=deckOptions()
    const chosen=Math.min(s.index||0,Math.max(0,ranked.length-1))
    const groups=isBoss()?phaseGroups(ranked):[]
    if(s.screen==='distribution')return distribution(ranked[chosen])
    if(!ranked.length||isBoss()&&!groups.length)return noBuild()
    const builds=isBoss()?groups[Math.min(s.variant||0,groups.length-1)]:[ranked[chosen]]
    const deck=builds[isBoss()?s.phase||0:0]
    if(s.screen==='compare'&&ranked.length>1)return deckCompare(ranked,chosen)
    if(s.screen==='detail')return deckDetail(deck)
    if(s.screen==='why')return rationale(deck)
    if(s.screen==='raises')return raisePieces(builds)
    if(s.screen==='write')return deckWrite(builds)
    return isBoss()?subjugation(groups):arenaResults(ranked,chosen)
  }
  // The Overview launcher reads from the same sample state as the editors.
  function openSnapshot(route){
    const active=state.users?.active||1
    const reset={
      users:{picked:active,tab:'Identity'},items:{tab:'Gems',filter:'',index:0,listPage:0},
      costumes:{tab:'All',group:'All groups',stats:false,editing:false,summary:true,filter:''},
      weapons:{tab:'All',group:'All groups',stats:false,filter:'',listPage:0},
      decks:{tab:'Attack',screen:'results',index:0,sort:'Best match'},patcher:{tab:'Content',step:null,filter:'',kind:'All'},
      missions:{tab:'Daily',filter:'',open:true,hide:false,report:false}
    }
    if(route==='story'){
      const st=state['story-'+active]||{}
      const p=st.progress||{season:1,index:2,quest:2}
      reset.story={tab:['Girl','Sun / Moon','People / World'][p.season-1],chapter:p.index,quest:p.quest?'Quest '+(1+p.quest):'Chapter start',route:st.taken===3?'Route 2':'Route 1'}
    }
    if(!Object.hasOwn(reset,route))return
    profile=active
    Object.assign(state[stateKey(route)]??={},reset[route])
    switchTool(route,active)
  }
  function snapshot(){
    if(!hasSave()||(touchLayout&&remote&&!playing()))return launcher()
    profile=state.users?.active||1
    const id=playerId(),get=key=>state[stateKey(key)]||{}
    const [name,lvl]=state.users?.players?.[id-1]||['Lumen',74]
    const portrait=['Abstract Hunter','Abstract Captain','Abstract Assassin'][id-1]||'Abstract Monster'
    const profileButton=button('quick-users',`<span class="ov-insignia">${seal()}</span>${art(portrait,'cutout')}<span class="overview-person"><small>${activePlayer()}</small><b>${escapeHtml(name)}</b><span>Lv. ${lvl}</span></span>${next}`,'overview-portrait cornered')
    const cash=button('quick-items',['Free gems','Paid gems','Gold'].map(k=>`<span>${art(k,'','tiny')}<span class="cash-figure"><small>${touchLayout?`<span class="ov-full-money">${k}</span><span class="ov-mini-money">${k.split(' ')[0]}</span>`:k.split(' ')[0]}</small>${format(money(k))}</span></span>`).join(''),'overview-cash')
    const st=get('story'),pt=st.progress||{season:1,index:2,quest:2}
    const arcNo=pt.season===1?1:pt.season===2?(st.taken||2):4
    const [chapterId,title,count,banner]=catalog.chapters[arcNo][pt.index]
    const story=button('quick-story',`${art(banner,'','crop story-still')}<span class="story-key">${['Girl','Sun / Moon','People / World'][pt.season-1]} &nbsp; / &nbsp; Ch. ${twoDigits(pt.index+1)}</span>
      <span class="cover-title"><strong>${title}</strong><span>${pt.quest} / ${count} quests</span>${segments(pt.quest,count,count,1)}</span>${next}`,'overview-cover cornered').replace('<button ',`<button data-chapter="${chapterId}" `)
    const cfg=get('patcher'),now=cfg.now??78*daySeconds
    const active=currentAt(now),selected=active.filter(e=>e.artwork).sort((a,b)=>a.end-b.end)[0]||active[0]
    const manual=cfg.applied,open=manual?Object.values(manual.picks).reduce((sum,v)=>sum+v.length,0):totalOptions
    const poster=familyRows('Summons')[manual?.picks.Summons[0]??0]?.[2]
    const tile=cfg.calendar?
      selected?`${eventImage(selected)}<span class="overview-event"><b>${shortTitle(selected)}</b><small>Week ${weekOf(now)} · ${Math.ceil((selected.end-now)/daySeconds)}d left</small>${segments(now-selected.start,selected.end-selected.start,22,2)}</span>`:`No events · Week ${weekOf(now)}`:
      `${art(!manual||manual.picks.Summons.length?poster:banner,'','banner-art')}<span class="overview-event"><b>${cfg.awaiting?'Set up content':patchNames[manual?.mode??0]}</b><small>${cfg.awaiting?'Calendar stopped':touchLayout?open+' / '+totalOptions+' open':open+' of '+totalOptions+' entries open'}</small>${segments(cfg.awaiting?0:open,totalOptions,22,2)}</span>`
    const schedule=button('quick-patcher',tile+next,'overview-schedule')
    const mission=get('missions'),list=podStudy.missions.Daily
    const complete=list.filter(([id],i)=>mission.results?.[id]??i<2).length
    const progress=button('quick-missions',arc(complete,list.length,{size:7,ticks:true,center:`<b>${complete}/${list.length}</b>`})+
      description('Daily missions',list.length-complete+' remaining')+next,'overview-today')
    const collection=[['costumes','Costumes',sampleCostumes],['weapons','Weapons',sampleWeapons]].map(([key,label,items],i)=>{
      const n=collectionTotal(key,id)
      return button('quick-'+key,art(items[0],'','avatar')+`<span>${label}${segments(n,items.length,items.length,i)}</span>`+meta(n+' / '+items.length)+next,'overview-stock')
    }).join('')
    const first=allRanks[0]
    const arena=button('quick-decks',partyArt(first.party)+description('Arena · #1',format(first.force)+' Force')+`<span class="overview-rate"><b>${first.attack}%</b><small>Attack</small></span>${next}`,'overview-deck')
    return `<div class="ov-field" aria-hidden="true">${seal()}</div><main class="overview" aria-label="Player overview">
      <aside>${presentation()==='quick'?`<div class="ov-player">${profileButton}${profileShortcuts()}</div>`:profileButton}${cash}${deploy()}<div class="overview-links">${button('pods',icon('pods')+`<span class="ov-command">Pod${touchLayout?'<span class="ov-phone-name">s</span><span class="ov-full-name"> Programs</span>':' Programs'}</span>`+next)}${button('archive',icon('archive')+'<span class="ov-command">Archive</span>'+next)}</div></aside>
      <section><div class="overview-top"><div>${heading('Story Jump')}${story}</div><div>${heading(cfg.calendar?'Calendar':'Content')}${schedule}</div></div>
        <div class="overview-bottom"><div>${heading('Progress')}${progress}${arena}</div><div>${heading('Collection')}${collection}</div></div>
      </section></main>${presentation()==='bar'?(touchLayout?touchReadings(true):status()):''}`
  }
  // Report only the built-in example identifier to the local gallery.
  function sampleOf(route){
    const options=podStudy.programs.find(item=>item.id===route)?.views
    if(!options)return
    const st=state[stateKey(route)]||{}
    const pick=fn=>options.find(o=>!o.open&&fn(o.state,o))?.id
    if(route==='gift'&&!st.waiting&&st.filter?.trim())return 'search-find-costumes'
    if(route==='gift')return st.waiting?'delivery-gift-box':pick(q=>q.tab===st.tab&&q.sub===st.sub)
    if(route==='missions'&&st.report)return 'catalog'
    if(route==='mods'&&st.casting)return 'story-characters'
    if(route==='patcher'){
      if(st.step==='custom')return 'choose-content-'+st.family.toLowerCase()
      if(st.step==='review')return Object.values(st.picks||{}).some(a=>a.length)?'review-choices':'story-only'
      if(st.step)return pick(q=>q.step===st.step)
      if(st.tab==='Content')return st.calendar?'calendar-active':'content'
      return pick(q=>q.tab===st.tab)
    }
    if(route==='story'&&st.tab==='Sun / Moon')return pick(q=>q.route===(st.route||'Route 1'))
    if(route==='gacha'&&st.drawChart)return 'draw-chart'
    if(route==='gacha'&&st.tab==='Summons'&&Number(st.four??5)+Number(st.three??15)>100)return 'invalid-total'
    if(route==='costumes'||route==='weapons'){
      if(st.stats)return 'actions-stat-growth'
      if(st.summary)return st.lens&&route==='costumes'?pick(q=>q.lens===st.lens)||'actions-collection':'actions-collection'
      if(st.editing)return 'actions-karma-slots'
      if(route==='costumes'&&st.dense&&st.tab==='All')return 'ownership-compact'
      if(st.group&&st.group!=='All groups'&&st.tab==='All')return pick(q=>q.group===st.group)
    }
    if(route==='memoirs'&&st.tab==='Build a set'){
      if(!legalMemo())return 'build-a-set-unrestricted'
      if(memoIssue())return 'build-a-set-roll-limit'
      return pick(q=>q.piece===(st.piece||'Piece 1'))
    }
    if(route==='upgrades')return pick(q=>q.tab===st.tab&&q.index===(st.index||0))
    if(route==='decks'){
      if(st.screen==='setup'){
        if(st.tab==='Subjugation')return 'build-subjugation'
        if(st.against&&st.against!=='General best')return 'build-opponent'
        if(st.own==='What I own')return 'build-owned'
        return st.tab==='Defense'?'build-defense':'build-attack'
      }
      if(st.screen==='results'){
        if(!deckOptions().length)return 'rankings-empty'
        if(st.tab==='Subjugation')return st.phase?'phase-'+(st.phase+1):'rankings-subjugation'
        return st.tab==='Defense'?'rankings-defense':'rankings-arena'
      }
      if(st.screen==='write')return 'write-to-'+(st.tab==='Subjugation'?'subjugation':st.dest.toLowerCase())
      if(st.screen==='distribution')return st.tab==='Defense'?'defense-chart':'attack-chart'
      return pick(q=>q.screen===st.screen&&(st.screen!=='filters'||q.filterTab===st.filterTab))
    }
    return pick(q=>q.tab===st.tab)||options[0].id
  }
  const views={language,mods,gacha,patcher,users,gift,story,missions,decks,items:inventory,costumes:inventory,weapons:inventory,upgrades,memoirs}
  return {view,seed,setProfile,snapshot,openSnapshot,sampleOf,reset}
})()
