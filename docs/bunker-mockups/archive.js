'use strict'

// Offline Archive. All navigation and the return path to a Pod screen stay in this window.
const archiveDesk=(()=>{
  const media=null
  const B=typeof archiveData==='undefined'?null:archiveData
  const keys=new Set(B?.files||[])
  const categories=['Story','Characters','Records','Movies','Gallery','Music','Schedule']
  const types=['stills','events','library','photos']
  const labels=['Stills','Event scenes','Library art','Photos']
  const titleKey=part=>part==='viewer'?'Characters':part[0].toUpperCase()+part.slice(1)
  const fold=t=>String(t??'').normalize('NFKD').toLowerCase().replace(/[\u0300-\u036f]/g,'').replace(/[^\p{L}\p{N}]+/gu,' ').trim()
  const safe=v=>escapeHtml(String(v??''))
  const fmt=n=>Number(n).toLocaleString('en-US')
  const time=n=>Math.floor(n/60)+':'+twoDigits(Math.floor(n%60))
  const clean=t=>safe(String(t||'').replace(/<[^>]*>/g,'').replace(/\n{3,}/g,'\n\n'))
  const nice=t=>clean(t).replaceAll('\n','<br>')
  const file=key=>keys.has(key)?(media?media[key]:'.local/media/'+key):''
  const artKey=k=>(typeof k==='number'?'g'+k:k)+'.webp'
  const picture=(key,cls='',alt='')=>{
    const src=file(artKey(key))
    return src?`<img class="av-img ${cls}" alt="${safe(alt)}" src="${src}" draggable="false">`:catalog.native[key]?visual.image(key,'',cls,alt):`<span class="av-emblem ${cls}">${emblem}</span>`
  }
  const splash=(key,cls='',alt='')=>keys.has(key+'-full.webp')?picture(key+'-full',cls,alt):catalog.native[key+'.hero']?visual.image(key,'hero',cls,alt):picture(key,cls,alt)
  const portrait=key=>catalog.native[key+'.portrait']?visual.image(key,'portrait','crop'):picture(key)
  const artCan=k=>!!(keys.has(artKey(k))||catalog.native[k])
  const pages=(n,total)=>twoDigits(n+1)+' / '+twoDigits(total)
  const meta=t=>`<span class="av-meta">${safe(t)}</span>`
  const kicker=t=>`<div class="av-kicker"><i></i>${safe(t)}</div>`
  const indexOf=(val,len)=>Math.max(0,Math.min(Number(val)||0,len-1))
  const middle=(list,n)=>list[indexOf(n,list.length)]
  const wrap=(i,count)=>(i%count+count)%count
  const ledger=(rows)=>`<dl class="av-ledger">${rows.map(([k,v])=>`<div><dt>${safe(k)}</dt><dd>${safe(v)}</dd></div>`).join('')}</dl>`
  const baseState=()=>({part:'home',at:0,group:0,area:'',detail:false,read:false,skip:0,q:''})
  let s=baseState(),history=[],fns=[],fromPod=null,dispose=()=>{},arrowHandler,afterReady
  const evt=fn=>fns.push(fn)-1
  const btn=(text,fn,cls='',title='',off=false)=>`<button type="button" data-vault="${evt(fn)}" class="${cls}"${title?' title="'+safe(title)+'" aria-label="'+safe(title)+'"':''}${off?' disabled':''}>${text}</button>`
  const primary=(text,fn)=>btn(text+next,fn,'av-primary')
  const arrow=(n,fn,label)=>btn(icon(n<0?'back':'arrow'),fn,'av-arrow',label)
  const arrows=(i,total,fn)=>{
    if(total<2)return ''
    arrowHandler=fn
    return `<div class="av-arrows">${arrow(-1,()=>fn(-1),'Previous')}${meta(pages(i,total))}${arrow(1,()=>fn(1),'Next')}</div>`
  }
  const destination=(part,more={})=>({...baseState(),part,...more})
  function begin(target,ref=''){
    history=[]
    fromPod=null
    const item=typeof target==='string'?archiveSamples.find(x=>x.id===target):null
    s={...baseState(),...(referencedState(item,ref)||item?.state||(target&&typeof target==='object'?target:{}))}
    if(s.part!=='home')history.push({state:baseState()})
    if(partIds.includes(s.part)&&!s.hub)history.push({state:{...baseState(),part:s.part,area:s.area==='Library'?'Library':'',hub:true}})
  }
  function scrolls(){
    return {y:scrollY,pos:$$('.arch .av-scroll,.arch .av-rail,.arch .av-split').map(el=>[el.scrollLeft,el.scrollTop])}
  }
  function paint(restore){
    teardown()
    $('.arch').outerHTML=output()
    mount()
    if(restore?.pos)$$('.arch .av-scroll,.arch .av-rail,.arch .av-split').forEach((e,i)=>{e.scrollLeft=restore.pos[i]?.[0]||0;e.scrollTop=restore.pos[i]?.[1]||0})
    window.scrollTo(0,restore?.y||0)
    publishView()
  }
  function go(target,remember=true){
    if(remember)history.push({state:{...s},...scrolls()})
    const mainTarget=partIds.includes(target.part)&&Object.keys(target).length===1
    s={...baseState(),...target,...(mainTarget?{hub:true}:{})}
    paint()
  }
  function set(fields,stay=false){
    Object.assign(s,fields)
    paint(stay?scrolls():null)
  }
  function backStep(){
    if(!history.length)return false
    const prev=history.pop()
    s=prev.state
    paint(prev)
    return true
  }
  function current(){return groupSample()}
  function jump(part,more={}){go({part,...more})}
  function tabs(options,active,fn){
    return `<nav class="av-tabs" aria-label="Archive sections">${options.map((name,i)=>btn(safe(name),()=>fn(name,i),name===active?'current':'')).join('')}</nav>`
  }
  function pick(label,options,active,fn){
    return `<select aria-label="${safe(label)}" data-av-select="${evt(fn)}">${options.map((t,i)=>`<option value="${i}" ${i===active?'selected':''}>${safe(t)}</option>`).join('')}</select>`
  }
  function searchField(ph='Search the Archive'){
    return `<label class="av-find">${icon('search')}<input type="search" value="${safe(s.q)}" aria-label="${safe(ph)}" placeholder="${safe(ph)}" autocomplete="off"></label>`
  }
  function bar(name,controls='',right=''){
    const backLabel=history.at(-1)?.state?.part==='groups'?'All groups':s.read||s.detail||s.part==='viewer'?name:s.hub||s.part==='setup'||s.part==='search'||s.part==='groups'?'Archive':s.part==='gallery'&&s.area==='Event scenes'&&!s.albums?'Albums':titleKey(s.part)
    return `<div class="av-top">${btn(icon('back')+safe(backLabel),showSectionOrHome,'av-up')}
      ${controls}<div class="av-end">${right}${['search','groups'].includes(s.part)?'':btn(icon('search'),()=>jump('search'),'av-lookup','Search the Archive')}</div></div>`
  }
  function returnToSection(){
    const last=history.at(-1)?.state
    if(last?.part===s.part&&!last.hub&&(!last.detail||(s.read&&!last.read)))return backStep()
    if(s.part==='viewer')return last?.part==='characters'?backStep():showHub('characters',{},false)
    const fields={}
    if(s.part==='story'){
      const area=s.area||'Main'
      fields.shelf=storyIDs[groupOfStory(area,middle(B.books[area],s.at))]
    }
    if(s.part==='characters'&&(!s.area||s.area==='Characters'))fields.roster=guest(B.people[s.at])?2:1
    set(s.read?{...fields,read:false}:{...fields,detail:false,read:false})
  }
  function ribbon(){
    if(s.part==='home')return ''
    return `<nav class="av-rail" aria-label="Archive collections">${categories.map((label,i)=>btn(icon(sections[i][1])+'<span class="av-full">'+label+'</span><span class="av-short">'+(['Story','Cast','Records','Movies','Gallery','Music','Dates'][i])+'</span>',()=>s.hub&&s.part===label.toLowerCase()?set({q:''}):showHub(label.toLowerCase()),titleKey(s.part)===label?'current':'',label)).join('')}</nav>`
  }
  function gridRow(main,sub,fn,key,cls='',more=''){
    return btn((key==null?'':`<span class="av-row-art">${picture(key)}</span>`)+`<span class="av-desc"><b>${safe(main)}</b>${sub?`<small>${safe(sub)}</small>`:''}</span>`+more+next,fn,'av-row '+cls)
  }
  function catalogGrid(rows,draw,cls='',limit=24){
    if(!rows.length)return empty()
    const size=Math.ceil(rows.length/limit)
    const skip=indexOf(s.skip,size)
    const page=rows.slice(skip*limit,(skip+1)*limit)
    const move=delta=>set({skip:wrap(skip+delta,size)})
    return `<div class="av-scroll av-grid-scroll"><div class="av-tiles ${cls}">${page.map(draw).join('')}</div></div>`+
      (size>1?`<div class="av-pages">${meta(fmt(rows.length)+' entries')}${arrows(skip,size,move)}</div>`:'')
  }
  const empty=()=>'<p class="av-nothing">No results. Try a different name or clear the search.</p>'
  const split=(a,b,cls='')=>`<div class="av-split ${cls}"><section class="av-scroll">${a}</section><section class="av-scroll">${b}</section></div>`
  const covers=[2147,'ch008001',1544,'v0',2152,2135,2145]
  function homePage(){
    const i=indexOf(s.at,7),part=categories[i].toLowerCase()
    const scenes=Object.keys(B.lines).length
    const records=Object.values(B.records).reduce((n,rows)=>n+rows.length,0)
    const movies=B.movies.reduce((n,g)=>n+g.items.length,0)
    const music=B.music.reduce((n,g)=>n+g.items.length,0)
    const captions=[
      ['The Cage','41 chapters',fmt(scenes)+' scenes','23,638 lines','Explore story','Open prologue',{detail:true,read:true}],
      ['Rion','34 characters','284 costumes','53 companions','View cast','Character file',{detail:true}],
      ['Recollections',fmt(records)+' entries','5 collections','210 reports','Browse records','Read a report',{area:'Reports',detail:true}],
      ['Moving images',movies+' movies','9 groups','4 excerpts','Browse movies','Play excerpt',{detail:true}],
      ['Through the lens','2,168 images','58 groups','44 photos','View gallery','Open photo',{area:'Photos',at:28,detail:true}],
      ['Sounds of The Cage',music+' tracks','8 groups','521 parts','Explore music','Hear a sample',{detail:true}],
      ['Original schedule','274 events','434 summons','549 shops','View schedule','Inspect an event',{detail:true}]
    ]
    const [title,n,t,v,action,quick,args]=captions[i]
    const cards=['4,666 scenes','34 characters',fmt(records)+' entries',movies+' movies','2,168 images',music+' tracks','1,257 entries']
    const thumbs=[13,'ch008001',2134,'v3',2148,2135,2142]
    const change=delta=>set({at:wrap(i+delta,7)},true)
    const hero=i===1?picture(2132)+splash('ch008001','av-protagonist'):picture(covers[i])
    return `<div class="av-landing">
      <section class="av-cover av-cover-${i}">
        <div class="av-landscape">${hero}</div><div class="av-light"></div>
        <div class="av-home-buttons">${btn(icon('files')+'<span>All groups</span>',()=>jump('groups'),'av-search-home av-groups-home','All groups')}${btn(icon('search')+'<span>Search Archive</span>',()=>jump('search'),'av-search-home','Search Archive')}</div>
        <div class="av-feature">${kicker('Collection '+twoDigits(i+1)+'  /  '+categories[i])}<h2>${safe(title)}</h2>
        <div class="av-facts">${[n,t,v].map(val=>`<span>${safe(val)}</span>`).join('')}</div>
        <div class="av-calls">${primary(action,()=>jump(part))}${btn(quick,()=>jump(part,args),'av-glass')}</div></div>
        ${arrows(i,7,change)}
      </section>
      <nav aria-label="Archive collections" class="av-filmstrip">${categories.map((title,j)=>btn(
        `<div class="av-thumb">${j===1?portrait('ch008001'):picture(thumbs[j])}<span>${twoDigits(j+1)}</span></div>
        <div class="av-caption"><b>${title}</b><small>${cards[j]}</small></div>`,()=>jump(title.toLowerCase()),'av-dest'+(j===i?' current':''),title)).join('')}</nav></div>`
  }
  function setupPage(){
    const show=s.finished
    return bar('Archive')+`<div class="av-cover av-setup">${picture(2139)}<div class="av-feature">${kicker('Archive index')}<h2>${show?'Ready to read':'Indexing The Cage'}</h2>
    <div class="av-facts">${show?'6,633 / 6,633 text bundles':'4,260 / 6,633 text bundles'}</div>${visual.segments(show?6633:4260,6633,48,1)}
    <div class="av-calls">${show?primary('Open Archive',()=>go({part:'home'},false)):primary('Preview completion',()=>set({finished:true}))}
    ${btn('Retry',()=>set({finished:false}),'av-glass')}</div></div></div>`
  }
  const unique=values=>[...new Set(values)]
  const tile=(label,caption,src,fn,extra='',cls='')=>btn(`<div class="av-cell-pic">${src}${extra}</div><div class="av-cell-txt"><b>${safe(label)}</b>${meta(caption)}</div>`,fn,'av-tile '+cls)
  const indexList=rows=>rows.map((r,i)=>[r,i])
  const matches=txt=>!s.q||fold(txt).includes(fold(s.q))
  const prevNext=(rows,key='at',extras={})=>arrows(s[key]||0,rows.length,d=>set({[key]:wrap((s[key]||0)+d,rows.length),...extras}))
  function browseGroup(items,extra={}){
    const n=items.findIndex(([,at])=>at===s.at)
    if(n<0)return ''
    return arrows(n,items.length,d=>set({at:items[wrap(n+d,items.length)][1],...extra}))
  }
  function sceneScene(scene,index){
    const list=B.lines[scene]||[]
    const spoken=list.filter(row=>row[2]).length
    return btn(`<span class="av-no">${twoDigits(index+1)}</span>
      <span class="av-desc"><b>${clean(list[0]?.[1]||'Scene '+(index+1))}</b>${meta(list.length+' lines · '+spoken+' voiced')}</span>
      ${visual.segments(spoken,list.length,12,2)}${next}`,()=>go({...s,read:true,scene:index}),'av-row av-scene')
  }
  function storyPage(){
    const area=s.area||'Main',lib=area==='Library'
    if(!s.detail)return storyListing()
    const rows=B.books[area],row=middle(rows,s.at)
    const zoom=()=>row.sideCharacter?go(byArt(row.sideCharacter).state):row.coverOnly?go({part:'gallery',area:'Stills',group:groupOfStory(area,row)}):jumpToImage(row.image)
    if(s.detail){
      const chapters=row.scenes||row.entries
      const i=indexOf(s.scene,chapters.length)
      const lines=lib?chapters[i]:B.lines[chapters[i]]
      const label=row.coverOnly?'Season gallery':row.sideCharacter?'View costume':'View art'
      const preview=row.sideCharacter||row.image!=null?btn((row.sideCharacter?splash(row.sideCharacter):picture(row.image))+`<small>${icon(row.sideCharacter?'person':'photo')} ${label}</small>`,zoom,'av-still'+(row.sideCharacter?' av-side-portrait':'')):''
      const book=`${kicker(row.section)}<h2>${safe(row.title)}</h2><p class="av-sub">${safe(row.summary||'')}</p>`
      const steps=arrows(i,chapters.length,d=>set({scene:wrap(i+d,chapters.length)}))
      if(lib||s.read){
        const reading=lib?`<h2>${safe(lines[0]||'Written story')}</h2><p class="av-prose">${nice(lines[1])}</p>`:lines.map(([who,txt],j)=>{
          const voice=B.voiced[chapters[i]+'-'+j]
          return `<div class="av-line ${s.line===j?'hit':''}">${meta(twoDigits(j+1))}
            <div>${who?`<b>${safe(who)}</b>`:''}<p>${nice(txt)}</p>${voice?audioBar(voice,'Play line'):''}</div></div>`
        }).join('')
        return bar(lib?'Library':'Scenes',meta(lib?'Recollection':'Scene '+twoDigits(i+1)),steps)+
          split(preview+book+storyLinks(area,row),panelText(lib?row.title:'Scene '+twoDigits(i+1),reading),'av-reading')
      }
      const body=chapters.map(sceneScene).join('')||empty()
      const peers=storyGroup(area,groupOfStory(area,row)),current=peers.findIndex(([,n])=>n===s.at)
      return bar('Story',meta(fmt(row.count)+' lines'),arrows(current,peers.length,d=>set({at:peers[wrap(current+d,peers.length)][1],scene:0})))+split(preview+book+storyLinks(area,row),panelText(chapters.length+' scenes',body),'av-reading')
    }
  }
  const panelText=(title,text)=>heading(safe(title))+text
  // The seven source collections remain stable. These are navigation groups over
  // the native Archive arrays. A direct link never depends on the current filter.
  const partIds=['story','characters','records','movies','gallery','music','schedule']
  const campaignNames=['Girl','Sun / Moon','People / World']
  const seasonCovers=[2147,2143,2151]
  const storyIDs=['girl','sun-moon','people-world','scenes','dark-memories','dusk','side','event-stories']
  const storyNames=[...campaignNames,'Character quests','Dark Memories','Recollections of Dusk','Side stories','Record events']
  const storySource=['Main','Main','Main','Scenes','Scenes','Scenes','Side','Scenes']
  const storyKeys=['1','2','3','Character Quests','Dark Memories','Recollections of Dusk','Side Stories','Events']
  const storyPictures=[...seasonCovers,1379,1114,1464,2155,85]
  const seasonName=n=>'Season '+(n+1)
  const groupOfStory=(area,r)=>{
    if(area==='Main'||area==='Library'&&r.section.startsWith('Season'))return Number(r.section.match(/\d+/)?.[0]||1)-1
    return storyKeys.indexOf(r.section)
  }
  function storyGroup(area,index){
    const source=area==='Library'?'Library':storySource[index]
    return indexList(B.books[source]).filter(([r])=>groupOfStory(source,r)===index)
  }
  const storyPartner=(area,r)=>{
    const group=groupOfStory(area,r)
    if(group===6||group<0)return null
    const other=area==='Library'?storySource[group]:'Library'
    const hit=storyGroup(other,group).find(([entry])=>group<3?entry.title.split(' · ')[0]===r.title.split(' · ')[0]:fold(entry.title)===fold(r.title))
    return hit?{part:'story',area:other,shelf:storyIDs[group],at:hit[1],detail:true}:null
  }
  const guest=p=>['2B','9S','A2','2P','The World-Ender','Emil','Kainé','Zero','Joker','Queen','Fox','Crow'].includes(p.name)
  const recordIDs=['weapons','reports','lost-archives','memoirs','debris']
  const recordAreas=['Weapons','Reports','Lost Archives','Memoirs','Debris']
  const recordKinds=[
    ['By type',r=>({'001':'One-handed swords','002':'Spears','003':'Two-handed swords','004':'Fists','005':'Staves','006':'Guns'}[r[1]?.slice(2,5)]||'Other')],
    ['By character',r=>r[3]||'Other'],['By season',r=>'Season '+r[3]],['By series',r=>r[3]||'Other'],['By form',r=>r[0].split(' ').at(-1)]]
  const amount=(n,one)=>fmt(n)+' '+(n===1?one:one==='entry'?'entries':one==='family'?'families':one+'s')
  const albumID=i=>i<3?'stills-'+i:i<48?'album':i===48?'library-art':i===57?'photos':'art-'+i
  function groupSample(){
    const {part,area,detail,hub}=s
    if(hub)return area==='Library'?'library':part
    if(part==='story')return detail?area==='Library'?'written':s.read?'reader':'chapter':(area==='Library'?'library-':'')+(s.shelf||storyIDs[groupOfStory(area||'Main',middle(B.books[area||'Main'],s.at))])
    if(part==='records'){
      const id=recordIDs[recordAreas.indexOf(area||'Weapons')]
      return detail?id==='weapons'?'record':id+'-entry':id
    }
    if(part==='characters'){
      if(!area||area==='Characters')return detail?s.read?'costume':'character':s.roster===2?'guests':'main-cast'
      return ({'Story cast':'cast',Enemies:'enemies',Companions:'companions'})[area]+(detail?'-detail':'')
    }
    if(part==='movies')return detail?'player':'films-'+s.group
    if(part==='music')return detail?'track':'music-'+s.group
    if(part==='gallery')return detail?'image':s.albums?'event-scenes':albumID(s.group)
    if(part==='schedule')return detail?(area||'Events').toLowerCase().slice(0,-1):(area||'Events').toLowerCase()
    return part
  }
  function showHub(part,opts={},remember=true){go({part,hub:true,...opts},remember)}
  function openSample(id,opts={}){
    const row=archiveSamples.find(r=>r.id===id)
    if(row)go({...row.state,...opts})
  }
  function groupCount(items){
    const total=items.reduce((a,[g])=>a+(g.scenes?.length||g.entries?.length||0),0)
    return fmt(total)
  }
  function collectionPlans(part=s.part,written=s.area==='Library'){
    const rows=[]
    const push=(name,tiles)=>{rows.push([name,tiles])}
    const campaign=(id,g,num,unit,image=seasonCovers[g])=>[id,campaignNames[g],fmt(num)+ ' '+unit,image,seasonName(g)]
    if(part==='story'){
      const writing=written
      const group=i=>storyGroup(writing?'Library':storySource[i],i)
      const item=i=>{
        const items=group(i)
        const measures=i<3?'chapters':i===7?'events':'characters'
        const sub=items.length+' '+measures+' · '+groupCount(items)+(writing?' entries':' scenes')
        return [(writing?'library-':'')+storyIDs[i],storyNames[i],sub,storyPictures[i],i<3?seasonName(i):'',writing?{area:'Library'}:{}]
      }
      push('Main story',[0,1,2].map(item))
      push('Character stories',(writing?[3,4,5]:[3,4,5,6]).map(item))
      push('Event stories',[item(7)])
    }else if(part==='characters'){
      const people=flag=>B.people.filter(p=>guest(p)===flag)
      const cast=(id,title,flag,k)=>[id,title,people(flag).length+' characters · '+people(flag).reduce((n,p)=>n+p.outfits.length,0)+' costumes',k]
      push('Cast & companions',[cast('main-cast','Main cast',false,'ch008001'),cast('guests','Guests',true,B.people.find(p=>p.name==='2B').outfits[0][0]),
        ['companions','Companions',B.companions.length+' stories',B.companions[0][1]]])
      push('Models',[['cast','Story cast',B.models.cast.length+' model families','model-ma001001'],['enemies','Enemies',B.models.enemies.length+' model families','model-mt001001'],['viewer','3D viewer','Rion · Mama · Beast Type','model-ch008001']])
    }else if(part==='records'){
      const cards=recordAreas.map((area,i)=>{
        const items=B.records[area]
        const count=unique(items.map(recordKinds[i][1])).length
        return [recordIDs[i],area,fmt(items.length)+' entries · '+count+' '+['types','characters','seasons','series','forms'][i],items[0][1]]
      })
      push('Documents',[cards[1],cards[2]])
      push('Equipment stories',[cards[0],cards[3],cards[4]])
    }else if(part==='movies'){
      const cards=B.movies.map((r,i)=>['films-'+i,r.name.split(' · ').at(-1),r.items.length+' films',r.items[0][2]])
      push('Main story',B.movies.slice(0,3).map((g,i)=>campaign('films-'+i,i,g.items.length,'films')))
      push('Announcements by year',cards.slice(4,8))
      push('Title & extras',[cards[3],cards[8]])
    }else if(part==='music'){
      const cards=B.music.map((r,i)=>['music-'+i,r.name,amount(r.items.length,'track')+' · '+amount(r.items.reduce((n,t)=>n+t.parts.length,0),'part'),[2147,2145,2149,1423,1302,2157,2142,2135][i]])
      push('Main story',B.music.slice(0,3).map((g,i)=>campaign('music-'+i,i,g.items.length,'tracks')))
      push('Stories & events',cards.slice(3,6))
      push('Battle & other music',cards.slice(6))
    }else if(part==='gallery'){
      const card=i=>{
        const album=B.gallery[i]
        return [albumID(i),i===50?'Record illustrations':album.name,fmt(album.items.length)+' images',album.items[0][0]]
      }
      push('Campaign stills',B.gallery.slice(0,3).map((g,i)=>campaign(albumID(i),i,g.items.length,'stills',g.items[1][0])))
      const albums=B.gallery.filter(g=>g.type==='events')
      push('Events & character art',[['event-scenes','Record events',albums.length+' albums · '+fmt(albums.reduce((n,r)=>n+r.items.length,0))+' images',82],...[51,49,52].map(card)])
      push('Library illustrations',[50,55,48,56].map(card))
      push('Covers & photography',[53,54,57].map(card))
    }else if(part==='schedule'){
      const rows=B.schedule
      push('Original schedule',[['events','Events',rows.events.length+' events · '+unique(rows.events.map(r=>r[0])).length+' types',2145],['summons','Summons',rows.summons.length+' banners',2148],['shops','Shops',rows.shops.length+' shops',2138]])
      const types=unique(rows.events.map(r=>r[0]))
      push('Events by type',types.map((label,i)=>{
        const group=rows.events.filter(r=>r[0]===label)
        const cover=[82,1137,2155,2142,2152,1379,2132,2148,2146,1464,2141][i]
        return ['events',label,amount(group.length,'entry'),cover??(2124+i),'',{group:i+1}]
      }))
      for(const area of ['Summons','Shops']){
        const data=rows[area.toLowerCase()]
        push(area+' by year · January to December',unique(data.map(yearLabel)).map((year,i)=>[area.toLowerCase(),year,fmt(data.filter(r=>yearLabel(r)===year).length)+' entries',2133+i,'',{era:year}]))
      }
    }
    return rows
  }
  const yearLabel=row=>row[0].match(/\b20\d\d\b/)?.[0]||(row[0]==='Always open'?'Always open':'Undated')
  function selectGroup(label,headings,active,fn){
    const opt=([key,text])=>`<option value="${key}"${key===active?' selected':''}>${safe(text)}</option>`
    return `<select aria-label="${safe(label)}" data-av-select="${evt(fn)}">${headings.map(([heading,values])=>`<optgroup label="${safe(heading)}">${values.map(opt).join('')}</optgroup>`).join('')}</select>`
  }
  function mediaPicker(film){
    const data=film?B.movies:B.music
    const option=n=>[n,data[n].name+' · '+data[n].items.length]
    const plans=film?[['Main story',[0,1,2]],['Announcements',[4,5,6,7]],['Title & extras',[3,8]]]:
      [['Main story',[0,1,2]],['Stories & events',[3,4,5]],['Battle & other',[6,7]]]
    const items=plans.map(([heading,rows])=>[heading,rows.map(option)])
    return selectGroup(film?'Movie collection':'Track collection',items,s.group,group=>set({group,at:0,q:'',skip:0,partNo:0}))
  }
  function galleryPicker(){
    const opts=indices=>indices.map(i=>[i,(i<3?campaignNames[i]:i===50?'Record illustrations':B.gallery[i].name)+' · '+B.gallery[i].items.length])
    const items=[['Story stills',opts([0,1,2])],['Record events',opts(Array.from({length:45},(_,i)=>3+i))],
      ['Characters',opts([51,49,52])],['Library',opts([50,55,48,56])],['Covers & photos',opts([53,54,57])]]
    return selectGroup('Gallery album',items,s.group,group=>set({group,area:labels[types.indexOf(B.gallery[group].type)],q:'',at:0,skip:0}))
  }
  function relatedCharacter(name){
    const episodes=[]
    for(const n of [3,4,5,6]){
      const at=storyGroup(storySource[n],n).find(([v])=>v.title===name)?.[1]
      if(at!=null)episodes.push(btn(storyNames[n]+next,()=>jump('story',{area:storySource[n],at,detail:true,shelf:storyIDs[n]}),'av-outline'))
    }
    const reports=unique(B.records.Reports.map(r=>r[3]))
    if(reports.includes(name))episodes.push(btn('Reports'+next,()=>openSample('reports',{group:reports.indexOf(name)+1}),'av-outline'))
    return episodes.length?`<div class="av-companion-links">${episodes.join('')}</div>`:''
  }
  function matchRecord(area,r){
    if(area==='Reports')return findDestination(r[3],'characters','Characters')
    const items=featuredBy.get(r[1])||[]
    return items.length?pickOne(items,r[0]):null
  }
  function recordLinks(area,r){
    const item=matchRecord(area,r)
    if(!item)return ''
    const title=area==='Reports'?r[3]+' · Character file':'Where it appeared'
    return `<div class="av-companion-links">${btn(safe(title)+next,()=>go(item.state),'av-outline')}</div>`
  }
  function yearGroups(rows){
    const years=unique(rows.map(yearLabel))
    const group=s.era||'All years'
    const options=['All years',...years]
    const subset=rows.filter(r=>!s.era||s.era===yearLabel(r))
    const months=unique(subset.map(r=>r[0]))
    const controls=pick('Year',options,Math.max(0,options.indexOf(group)),n=>set({era:n?options[n]:null,group:0,skip:0}))
    const pieces=months.length===1?'':pick('Month',['All months',...months.map(niceMonth)],s.group,group=>set({group,skip:0}))
    return {controls:controls+pieces,months:['All',...months]}
  }
  function groupCard([id,name,sub,key,eyebrow,opts],i){
    const cut=/^(model-|(?:ch|cm|wp|memory|thought)\d)/.test(key)
    const shape=cut?`<div class="av-token-art">${visual.emblem()}${splash(key)}</div>`:picture(key)
    const number=eyebrow?`<span class="av-group-no">${safe(eyebrow)}</span>`:''
    const subtitle=s.part==='story'?sub.split(' · ').map(t=>`<span>${safe(t)}</span>`).join('<i>·</i>'):safe(sub)
    let bars=''
    let help=''
    if(s.part==='schedule'&&/^20\d\d$/.test(opts?.era)){
      const months=Array(12).fill(0)
      B.schedule[id].forEach(row=>{
        if(yearLabel(row)!==opts.era)return
        const m=['Jan','Feb','Mar','Apr','May','Jun','Jul','Aug','Sep','Oct','Nov','Dec'].indexOf(row[0].slice(0,3))
        if(m!==-1)months[m]++
      })
      const bucket=new Map()
      for(const [month] of B.schedule[id])if(/^20\d\d$/.test(yearLabel([month])))bucket.set(month,(bucket.get(month)||0)+1)
      const peak=Math.max(1,...bucket.values())
      const marks=months.map((n,i)=>`<rect x="${10*i+1}" y="${40-n*40/peak}" width="7" height="${n*40/peak}"/>`).join('')
      bars=`<svg class="av-load" viewBox="0 0 120 42" preserveAspectRatio="none" aria-hidden="true"><path d="M0 41h120" stroke="currentColor"/>${marks}</svg>`
      help=' · Jan–Dec · '+months.join(', ')
    }
    return btn(`<div class="av-group-cover">${shape}</div>${number}${bars}
      <div class="av-group-copy"><b>${safe(name)}</b><small>${subtitle}</small></div>${next}`,()=>openSample(id,opts),'av-group-card'+(cut?' token':'')+(eyebrow?' season':''),name+' · '+sub+help)
  }
  const formats=()=>tabs(['Dialogue','Written stories'],s.area==='Library'?'Written stories':'Dialogue',(_,n)=>set({area:n?'Library':'',q:'',skip:0}))
  function hubPage(){
    const part=s.part
    const title=titleKey(part)
    const groups=collectionPlans()
    const total=(rows,n)=>fmt(rows.reduce((a,r)=>a+n(r),0))
    const totals={
      characters:B.people.length+' characters · '+total(B.people,p=>p.outfits.length)+' costumes',
      records:total(Object.values(B.records),r=>r.length)+' entries',
      gallery:total(B.gallery,g=>g.items.length)+' images · '+B.gallery.length+' albums',
      movies:total(B.movies,g=>g.items.length)+' films · '+B.movies.length+' groups',
      music:total(B.music,g=>g.items.length)+' tracks · '+total(B.music,g=>g.items.reduce((n,r)=>n+r.parts.length,0))+' parts',
      schedule:total(Object.values(B.schedule),r=>r.length)+' entries'
    }
    const tools=part==='story'?formats():meta(totals[part])
    const sections=groups.map(([label,items],i)=>`<section class="av-group-section av-band-${i}">
        ${heading(safe(label))}
        <div class="av-groups n-${items.length}">${items.map(groupCard).join('')}</div>
      </section>`).join('')
    return bar('Archive',`<h2 class="av-hub-title">${title}</h2>`,tools)+`<div class="av-scroll av-directory plan-${part}">${sections}</div>`
  }
  function groupBack(){
    const prev=history.at(-1)?.state
    if(prev?.hub&&prev.part===s.part){
      if(s.part==='story')prev.area=s.area==='Library'?'Library':''
      return backStep()
    }
    showHub(s.part,s.area==='Library'?{area:'Library'}:{},false)
  }
  function switchStory(index){
    const area=s.area==='Library'?'Library':storySource[index]
    set({area,shelf:storyIDs[index],q:'',group:0,at:0,skip:0})
  }
  function formatSwitch(area,row,group){
    if(group===6)return ''
    const other=storyPartner(area,row)
    if(!other)return ''
    return btn(icon('book')+(area==='Library'?'Read dialogue':'Written story')+next,()=>go(other),'av-outline')
  }
  function storyLinks(area,row){
    const group=groupOfStory(area,row)
    const person=group>=3&&group<=6?findDestination(row.title,'characters','Characters'):null
    const schedule=group===7?findDestination(row.title,'schedule','Events'):null
    const link=person||schedule
    const related=link?btn(icon(person?'person':'calendar')+(person?'Character file':'Event details')+next,()=>go(link.state),'av-outline'):''
    return `<div class="av-companion-links">${formatSwitch(area,row,group)}${related}</div>`
  }
  function storyListing(){
    const lib=s.area==='Library'
    const id=s.shelf||'girl'
    const ix=Math.max(0,storyIDs.indexOf(id))
    const area=lib?'Library':storySource[ix]
    const defaultRows=storyGroup(area,ix)
    const shown=defaultRows.filter(([row])=>matches(row.title))
    const groups=storyNames.map((name,i)=>[name,i]).filter(([,i])=>!lib||i!==6)
    const menu=pick('Story collection',groups.map(([n])=>n),groups.findIndex(([,k])=>k===ix),n=>switchStory(groups[n][1]))
    const controls=ix===6?'':tabs(['Dialogue','Written stories'],lib?'Written stories':'Dialogue',(_,n)=>set({area:n?'Library':storySource[ix],skip:0,at:0}))
    const tools=bar('Story',menu+controls,ix>2?searchField(ix===7?'Event title':'Character'):'')
    const scale=Math.max(1,...defaultRows.map(([row])=>row.count||row.entries?.length||1))
    const draw=([r,i])=>{
      const totals=lib?r.entries.length+(r.entries.length===1?' entry':' entries'):r.scenes.length+' scenes · '+fmt(r.count)+' lines'
      const idx=defaultRows.findIndex(([,at])=>at===i)
      const badge=twoDigits(idx+1)
      const chapter=lib?r.title.split(' · ')[0]:r.title
      const sub=lib?r.title.split(' · ')[1]:storyPartner(area,r)?middle(B.books.Library,storyPartner(area,r).at).title.split(' · ')[1]:''
      const person=ix>=3&&ix<7?B.people.find(p=>p.name===r.title):null
      const hint=person?portrait(person.outfits[0][0]):r.image!=null?picture(r.image):icon('book')
      return btn(`<div class="av-story-pic">${hint}<em>${badge}</em></div>
        <div class="av-story-data"><b>${safe(chapter.replace(/^Record: /,''))}</b>${sub?`<span>${safe(sub)}</span>`:''}
          ${meta(totals)}${visual.segments(r.count||r.entries.length,scale,22,idx%2?1:2)}</div>${next}`,
        ()=>go({...s,area,at:i,detail:true,scene:0}),'av-story-choice')
    }
    if(!shown.length)return tools+empty()
    const block=(title,items)=>items.length?`<section>${heading(title)}<div class="av-chapter-flow">${items.map(draw).join('')}</div></section>`:''
    let body
    if(ix===1){
      const isMoon=lib?7:8
      body=block('Sun first',shown.slice(0,isMoon))+block('Moon first',shown.slice(isMoon,isMoon*2))+block('Other scenes',shown.slice(isMoon*2))
    }else if(ix===0||ix===2){
      const last=shown.filter(([v])=>v.title==='Other scenes')
      body=block(seasonName(ix)+' · '+storyNames[ix],shown.filter(([v])=>v.title!=='Other scenes'))+block('Other scenes',last)
    }else body=block(storyNames[ix]+' · '+shown.length,shown)
    return tools+`<div class="av-scroll av-chapter-list">${body}</div>`
  }
  function viewAlbums(){
    const list=indexList(B.gallery).filter(([g])=>g.type==='events'&&matches(g.name))
    const all=indexList(B.gallery).filter(([g])=>g.type==='events')
    const album=group=>go({...s,albums:false,group,q:'',skip:0})
    const chooser=pick('Event album',[all.length+' event albums',...all.map(([g])=>g.name.replace(/^Record: /,''))],0,n=>n&&album(all[n-1][1]))
    return bar('Gallery',chooser,searchField('Event title'))+catalogGrid(list,([g,group])=>tile(g.name.replace(/^Record: /,''),g.items.length+' images',picture(g.items[0][0]),()=>album(group)), 'art-cards')
  }
  function showSectionOrHome(){
    if(history.at(-1)?.state?.part==='groups')return backStep()
    if(s.detail||s.read||s.part==='viewer')return returnToSection()
    if(s.hub||s.part==='search'||s.part==='setup'||s.part==='groups'){
      if(history.at(-1)?.state?.part==='home')return backStep()
      return go({part:'home'},false)
    }
    if(s.part==='gallery'&&s.area==='Event scenes'&&!s.albums){
      if(history.at(-1)?.state?.albums)return backStep()
      return set({albums:true,q:'',skip:0})
    }
    groupBack()
  }
  function scopedCatalog(html,title,groups,rows,classify,thumb,labels=t=>t){
    if(groups.length<2)return html
    const buckets=new Map(groups.map(g=>[g,[]]))
    for(const r of rows)buckets.get(classify(r))?.push(r)
    const high=Math.max(1,...Array.from(buckets.values(),v=>v.length))
    const control=(label,group,n,photo)=>{
      const active=group===s.group
      const tags=`<span class="av-scope-photo">${photo||icon('files')}</span>
        <span class="av-scope-name">${safe(label)}</span><small>${fmt(n)}</small>`
      const graph=!photo&&group?`<svg aria-hidden="true" viewBox="0 0 100 2" preserveAspectRatio="none"><rect width="${100*n/high}" height="2"/></svg>`:''
      return btn(tags+graph,()=>set({group,at:0,skip:0,q:''}),'av-scope-choice'+(active?' is-on':''),label+' · '+amount(n,'entry'))
    }
    const items=groups.map((g,i)=>{
      const subset=buckets.get(g)
      return control(labels(g),i+1,subset.length,thumb?.(subset[0],g,i))
    }).join('')
    return `<div class="av-scoped">
      <nav class="av-scroll av-scopes" aria-label="${safe(title)}">
        ${heading(safe(title))}${control('All',0,rows.length,'')}${items}
      </nav><div class="av-contained">${html}</div>
    </div>`
  }
  const niceMonth=t=>t==='No date in the game data'?'Undated':t
  function fitScope(){
    const nav=$('.av-scopes')
    const selected=nav?.querySelector('.is-on')
    if(!selected)return
    if(nav.scrollWidth>nav.clientWidth)nav.scrollLeft=selected.offsetLeft-(nav.clientWidth-selected.offsetWidth)/2
    else nav.scrollTop=selected.offsetTop-(nav.clientHeight-selected.offsetHeight)/2
  }
  let registerMemo
  function archiveRegister(){
    if(registerMemo)return registerMemo
    const entries=[]
    const add=(part,section,label,description,key,target,more={})=>{
      const scope=titleKey(part)
      entries.push({part,scope,section,label,description,key,target,more,query:fold([scope,section,label,description].join(' '))})
    }
    const plans=(part,written=false)=>{
      for(const [title,rows] of collectionPlans(part,written)){
        const group=part==='story'?(written?'Written stories':'Dialogue')+' · '+title:title
        for(const [id,name,details,key,cap,opts] of rows){
          add(part,group,name,cap?cap+' · '+details:details,key,id,opts)
        }
      }
    }
    function breakout(part,group,id,rows,kind,cover){
      const labels=unique(rows.map(kind))
      labels.forEach((tag,n)=>{
        const items=rows.filter(r=>kind(r)===tag)
        const total=items[0]?.models?amount(items.length,'family')+' · '+amount(items.reduce((a,r)=>a+r.models.length,0),'variant'):amount(items.length,'entry')
        add(part,group,tag,total,cover(items[0],tag,n),id,{group:n+1})
      })
    }
    plans('story')
    plans('story',true)
    plans('characters')
    breakout('characters','Companions','companions',B.companions,companionFamily,r=>r[1])
    for(const id of ['cast','enemies'])breakout('characters',id==='cast'?'Story cast':'Enemies',id,B.models[id],modelSection,(r,name,i)=>hasModel(r.models[0].asset)?'model-'+r.models[0].asset:2134+i)
    plans('records')
    recordAreas.forEach((area,i)=>{
      const group=area+' · '+recordKinds[i][0].toLowerCase()
      breakout('records',group,recordIDs[i],B.records[area],recordKinds[i][1],(r,name)=>area==='Reports'?characterCover(name)||r[1]:r[1])
    })
    plans('movies')
    plans('gallery')
    B.gallery.forEach((album,group)=>{
      if(album.type==='events')add('gallery','Record event albums',album.name.replace(/^Record: /,''),album.items.length+' images',album.items[0][0],'album',{group})
    })
    plans('music')
    plans('schedule')
    for(const area of ['Summons','Shops']){
      const id=area.toLowerCase()
      const data=B.schedule[id]
      for(const era of unique(data.map(yearLabel))){
        // Undated and always-open entries already have explicit cards in the year list.
        if(!/^\d{4}$/.test(era))continue
        const rows=data.filter(r=>yearLabel(r)===era)
        const months=unique(rows.map(r=>r[0]))
        months.forEach((month,i)=>{
          const items=rows.filter(r=>r[0]===month)
          const key=items.map(r=>runImage(area,r)).find(Boolean)??(2130+i)
          add('schedule',area+' · '+era,month,amount(items.length,'entry'),key,id,{era,group:months.length===1?0:i+1})
        })
      }
    }
    registerMemo=entries
    return entries
  }
  const characterCover=name=>{
    const person=B.people.find(p=>p.name===name)
    if(!person)return null
    return name==='Levania'?person.outfits.find(r=>r[1]==='Dark Monster')?.[0]||person.outfits[0][0]:person.outfits[0][0]
  }
  function registerPage(){
    const all=archiveRegister()
    const parts=['All',...categories]
    const words=fold(s.q).split(' ').filter(Boolean)
    const list=all.filter(r=>words.every(w=>r.query.includes(w)))
    const groups=parts.map((part,i)=>(i?part:'All groups')+' · '+(i?list.filter(r=>r.scope===part).length:list.length))
    const select=pick('Archive section',groups,s.group,group=>set({group,skip:0}))
    const controls=bar('Archive',select,searchField('Find a group or album'))
    const shown=s.group?list.filter(r=>r.scope===parts[s.group]):list
    if(!shown.length)return controls+empty()
    const sections=new Map()
    for(const item of shown){
      const title=item.scope+' · '+item.section
      if(!sections.has(title))sections.set(title,[])
      sections.get(title).push(item)
    }
    const card=({key,label,description,target,more})=>{
      const fit=/^(model-|ch|cm|wp|memory|thought)/.test(key)
      const art=/^ch\d+/.test(key)?portrait(key):picture(key)
      const image=`<span class="av-reg-photo${fit?' cut':''}">${art}</span>`
      return btn(`${image}<span class="av-reg-title"><b>${safe(label)}</b><small>${safe(description)}</small></span>${next}`,
        ()=>openSample(target,more),'av-reg-choice',label+' · '+description)
    }
    const grid=[...sections].map(([title,rows])=>`<section>${heading(safe(title))}<div class="av-reg-grid">${rows.map(card).join('')}</div></section>`).join('')
    return controls+`<div class="av-scroll av-register">${grid}</div>`
  }
  // Use references into this immutable review catalog. The viewer can link
  // directly to a subgroup or to the same record the Pod opened.
  const refIDs=new Map()
  const recordKey=state=>{
    const {part,at=0}=state
    const area=state.area||({characters:'Characters',records:'Weapons',story:'Main',schedule:'Events'})[part]||''
    const group=['movies','music','gallery'].includes(part)?state.group||0:0
    const costume=part==='characters'&&state.read?state.outfit||0:-1
    return [part,area,group,at,costume].join('/')
  }
  function reference(){
    if(!B)return ''
    if(s.part==='search'&&s.ids?.length&&s.ids.length<=40)return 'm'+s.ids.map(n=>n+1).join('-')
    if(s.detail){
      if(!refIDs.size)records.forEach(({state},i)=>refIDs.set(recordKey(state),'r'+(i+1)))
      return refIDs.get(recordKey(s))||''
    }
    if(s.hub||(!partIds.includes(s.part)&&s.part!=='viewer')||s.q)return ''
    const id=current()
    const entry=archiveRegister().findIndex(({target,more})=>target===id&&
      (more.group??archiveSamples.find(x=>x.id===id)?.state.group??0)===(s.group||0)&&
      (more.era||'')===(s.era||''))
    return entry<0?'':'g'+(entry+1)
  }
  function referencedState(view,ref){
    if(!B||!view||!ref||ref.length>245)return null
    if(/^g[1-9]\d{0,4}$/.test(ref)){
      const item=archiveRegister()[Number(ref.slice(1))-1]
      return item?.target===view.id?{...view.state,...item.more}:null
    }
    if(view.id==='search'&&/^m[1-9]\d{0,4}(-[1-9]\d{0,4}){0,39}$/.test(ref)){
      indexLibrary()
      const ids=ref.slice(1).split('-').map(n=>Number(n)-1)
      return ids.every(i=>records[i])?{part:'search',ids}:null
    }
    if(!view.state.detail||!/^r[1-9]\d{0,4}$/.test(ref))return null
    indexLibrary()
    const state=records[Number(ref.slice(1))-1]?.state
    if(!state||state.part!==view.state.part)return null
    return view.id==='reader'?{...state,read:true}:state
  }
  const artPanel=(key,info='',cls='')=>`<div class="av-specimen ${cls}">${visual.emblem()}${splash(key,'av-figure')}${info}</div>`
  const isIndex=k=>typeof k==='number'
  const hasModel=key=>typeof studyModels!=='undefined'&&!!studyModels[key]
  const open3d=asset=>btn('3D viewer'+next,()=>jump('viewer',{asset}),'av-outline')
  // Asset families keep localized exceptions such as Term Ω with the other dolls.
  const companionFamily=([title,key])=>({
    cm001:'Bear',cm002:'Doll',cm003:'Tome',cm004:'Spirit',cm005:'Dragon',cm006:'Mech',
    cm008:'Moogle',cm009:'Demon',cm010:'Puppet',cm011:'Puppet',cm012:'Mama',cm013:'Carrier',cm014:'Bat'
  }[key.slice(0,5)]||title.split(':')[0])
  const modelSection=p=>({cast:'Main cast',story:'Story characters',enemies:'Enemies',Unnamed:'Unnamed'}[p.section]||p.section)
  const byPerson=()=>B.people
  function peoplePage(){
    const area=s.area||'Characters',companions=area==='Companions',cast=area==='Characters'
    const pickers=['Main cast','Guests','Companions','Story cast','Enemies']
    const cur=cast?s.roster===2?1:0:pickers.indexOf(area)
    const choices=pick('Character collection',pickers,cur,i=>set({area:i<2?'Characters':pickers[i],roster:i+1,group:0,at:0,q:'',skip:0,detail:false}))
    const rows=cast?byPerson():companions?B.companions:B.models[area==='Story cast'?'cast':'enemies']
    const roster=cast?(s.detail?(guest(middle(rows,s.at))?2:1):s.roster||1):0
    const family=companions?companionFamily:modelSection
    const sections=cast?[]:unique(rows.map(family))
    const filter=cast?'':pick(companions?'Companion family':'Model section',['All · '+rows.length,...sections.map(k=>k+' · '+rows.filter(v=>family(v)===k).length)],s.group,n=>set({group:n,at:0,skip:0,q:''}))
    const peers=indexList(rows).filter(([p])=>cast?guest(p)===(roster===2):!s.group||family(p)===sections[s.group-1])
    const cursor=Math.max(0,peers.findIndex(([,i])=>i===s.at))
    const info=middle(rows,s.at),swap=arrows(cursor,peers.length,d=>set({at:peers[wrap(cursor+d,peers.length)][1],outfit:0,variant:0}))
    if(s.detail){
      if(companions){
        const [title,key,story]=info
        return bar(area,meta(family(info)),swap)+split(artPanel(key,'','av-charm'),kicker('Companions')+`<h2>${safe(title)}</h2><p class="av-prose">${nice(story)}</p>`,'av-spread')
      }
      if(!cast){
        const {models,name}=info,selected=indexOf(s.variant,models.length),model=models[selected]
        const tabs=models.map(({label,asset},i)=>gridRow(label,asset,()=>set({variant:i},true),null,selected===i?'current':'')).join('')
        const action=hasModel(model.asset)?open3d(model.asset):`<p class="av-sub">Model files are available in the full Archive.</p>`
        return bar(area,'',swap)+split(`<div class="av-specimen av-named">${visual.emblem()}<div>${kicker(family(info))}<h2>${safe(name)}</h2>${meta(model.asset)}${action}</div></div>`,
          panelText(amount(models.length,'variant'),tabs),'av-spread')
      }
      const {name,outfits,voices}=info
      const oi=indexOf(s.outfit,outfits.length),[key,label,rank,story]=outfits[oi]
      const suit=outfits.map(([asset,n,r],i)=>btn(portrait(asset)+`<span>${safe(n)}${visual.stars(r)}</span>`,()=>{
        if(s.read)set({outfit:i},true)
        else go({...s,read:true,outfit:i})
      },'av-kit'+(i===oi?' current':''))).join('')
      const audio=voices.filter(v=>v[1]).map(([title,data])=>soundPanel(data,title)).join('')
      const card=`<div class="av-nameplate">${kicker(s.read?name:'Character '+twoDigits(s.at+1))}<h2>${safe(s.read?label:name)}</h2>
        ${s.read?visual.stars(rank):meta(outfits.length+' costumes · '+voices.length+' voice lines')}</div>`
      const action=hasModel(key)?open3d(key):''
      const art=artPanel(key,card+action,'av-character')
      const sidebar=s.read?`<div class="av-costume-story">${kicker('Costume story')}<p class="av-prose">${nice(story||'No story was recorded for this costume.')}</p></div>`:
        (audio?panelText('Voice sample',audio):'')
      const actions=panelText('Costumes · '+outfits.length,`<div class="av-suits">${suit}</div>`)
      return bar(s.read?name:area,'',s.read?prevNext(outfits,'outfit'):swap)+split(art,sidebar+(!s.read?relatedCharacter(name):'')+actions,'av-spread av-file')
    }
    const top=bar(area,choices+filter,searchField(cast?'Name or costume':'Search this group'))
    let list=peers.filter(([v])=>matches(cast?v.name+' '+v.outfits.map(o=>o[1]).join(' '):companions?v[0]:v.name+' '+v.family+' '+v.models.map(m=>m.name).join(' ')))
    const open=(i,o=0)=>go({...s,at:i,detail:true,outfit:o})
    if(cast||companions){
      const grid=catalogGrid(list,([r,i])=>{
        if(companions)return tile(r[0],family(r),picture(r[1]),()=>open(i))
        const mask=s.q?Math.max(0,r.outfits.findIndex(v=>matches(v[1]))):0
        const [key,name]=r.outfits[mask]
        return tile(r.name,s.q&&mask?name:r.outfits.length+' costumes',splash(key),()=>open(i,mask),`<span class="av-image-label">${twoDigits(i+1)}</span>`)
      },companions?'charm-cards':'cast-cards')
      return top+(companions?scopedCatalog(grid,'Companion family',sections,rows,family,r=>picture(r[1])):grid)
    }
    if(!list.length)return top+empty()
    const lead=rows[0].models[0].asset
    const leadName=rows[0].name
    const previews=btn(picture(area==='Enemies'?2151:2132)+picture('model-'+lead,'av-figure-preview')+`<div>${kicker('3D viewer')}<h2>${safe(leadName)}</h2><span>${icon('preview')} Inspect model</span></div>`,()=>jump('viewer',{asset:lead}),'av-callout')
    const scale=Math.max(...rows.map(r=>r.models.length))
    const data=sections.map(section=>{
      const members=list.filter(([r])=>family(r)===section)
      if(!members.length)return ''
      return panelText(section+' · '+members.length,members.map(([r,i])=>gridRow(r.name,amount(r.models.length,'variant'),()=>open(i),null,'av-scene',visual.segments(r.models.length,scale,20,2))).join(''))
    }).join('')
    const showcase=(!s.group&&!s.q)||list.some(([r])=>r.models.some(m=>m.asset===lead))
    return top+split(showcase?previews:`<div class="av-specimen av-named">${visual.emblem()}<div>${kicker(area)}<h2>${safe(sections[s.group-1]||'All families')}</h2>${meta(amount(list.length,'family')+' · '+amount(list.reduce((n,[v])=>n+v.models.length,0),'variant'))}</div></div>`,data,'av-spread')
  }
  function recordBook(detail=false){
    const label='No matching artwork in the local game files'
    return `<span class="av-text-record${detail?' av-text-sheet':''}" title="${label}">${icon('book')}<b>Text only</b>${detail?`<small>${label}</small>`:''}</span>`
  }
  const recArt=key=>!artCan(key)?recordBook():isIndex(key)?picture(key):splash(key)
  function recordsPage(){
    const area=s.area||'Weapons',rows=B.records[area],r=middle(rows,s.at)
    const type=recordAreas.indexOf(area)
    const [kind,get]=recordKinds[type],groups=unique(rows.map(get))
    const list=indexList(rows).filter(([row])=>(!s.group||groups[s.group-1]===get(row))&&matches(row[0]+' '+row[3]))
    if(s.detail){
      const [title,key,entries,desc]=r
      const visualPart=!artCan(key)?recordBook(true):isIndex(key)?btn(picture(key)+`<small>${icon('photo')} View in Gallery</small>`,()=>jumpToImage(key),'av-still'):artPanel(key,'','av-relic')
      const chosen=indexOf(s.leaf,entries.length)
      const select=entries.length>1?tabs(entries.map((_,i)=>'Page '+(i+1)),'Page '+(chosen+1),(_,leaf)=>set({leaf},true)):''
      const reading=`${kicker(area)}<h2>${safe(title)}</h2>${desc?`<p class="av-sub">${clean(desc)}</p>`:''}${select}<p class="av-prose">${nice(entries[chosen])}</p>`
      const setName=area==='Memoirs'?Object.keys(catalog.memoirs).find(n=>catalog.memoirs[n].includes(title)):''
      const parts=setName?panelText(setName,catalog.memoirs[setName].map(name=>{
        const at=rows.findIndex(x=>x[0]===name)
        return at<0?'':gridRow(name,'',()=>set({at,leaf:0}),rows[at][1],s.at===at?'current':'')
      }).join('')):''
      return bar(area,'',browseGroup(list,{leaf:0}))+split(visualPart,reading+recordLinks(area,r)+parts,'av-spread av-record')
    }
    const categories=pick('Record collection',recordAreas,type,n=>set({area:recordAreas[n],at:0,group:0,q:'',skip:0}))
    const scope=pick(kind,['All · '+rows.length,...groups.map(g=>g+' · '+rows.filter(r=>get(r)===g).length)],s.group,group=>set({group,at:0,skip:0}))
    const top=bar(area,categories+scope,searchField('Find a record'))
    const grid=catalogGrid(list,([[name,key,leaves,desc],i])=>tile(name,desc||leaves.length+(leaves.length===1?' page':' pages'),recArt(key),()=>go({...s,at:i,detail:true,leaf:0})),
      ['Reports','Lost Archives'].includes(area)?'art-cards':'relic-cards '+(area==='Weapons'?'blade-cards':''))
    const photo=(r,group)=>{
      if(area==='Reports'){
        const key=characterCover(group)
        if(key)return portrait(key)
      }
      return artCan(r[1])?picture(r[1]):icon('book')
    }
    return top+scopedCatalog(grid,kind,groups,rows,get,photo)
  }
  const photoIndex=new Map()
  if(B)B.gallery.forEach((g,group)=>g.items.forEach(([n],at)=>photoIndex.set(n,{part:'gallery',area:labels[types.indexOf(g.type)],group,at,detail:true})))
  function jumpToImage(n){if(photoIndex.has(n))go(photoIndex.get(n))}
  function galleryPage(){
    if(s.albums)return viewAlbums()
    const kind=s.area||labels[0],groups=indexList(B.gallery).filter(([g])=>g.type===types[labels.indexOf(kind)])
    const index=Math.max(0,groups.findIndex(([,i])=>i===s.group))
    const [g,group]=groups[index]
    const story=kind==='Event scenes'?findDestination(g.name,'story','Scenes'):null
    const controls=galleryPicker()
    const menu=story?btn(icon('book')+'Read story',()=>go(story.state),'av-outline'):meta(g.items.length+' images')
    if(s.detail){
      const [n,ch,title]=middle(g.items,s.at)
      const related=findDestination(ch)
      const info=related?btn(icon('book')+safe(ch)+next,()=>go(related.state),'av-related'):meta(ch)
      return bar(kind,meta(g.name),prevNext(g.items,'at',{zoom:false}))+`<div class="av-imageview${s.zoom?' magnified':''}">
        <div class="av-scroll">${btn(picture(n,'',title),()=>set({zoom:!s.zoom}),'av-zoom',s.zoom?'Fit image':'Zoom image')}</div>
        <div class="av-citation"><b>${safe(title)}</b>${info}${btn(s.zoom?'Fit':'Zoom',()=>set({zoom:!s.zoom}),'av-outline')}</div></div>`
    }
    return bar(kind,controls,menu)+catalogGrid(indexList(g.items),([[n,ch,title],i])=>
      tile(title,ch||g.name,picture(n),()=>go({...s,area:kind,group,at:i,detail:true})), 'art-cards '+(kind==='Photos'?'photo-cards':''))
  }
  function moviesPage(){
    const group=middle(B.movies,s.group),rows=group.items
    if(s.detail){
      const [title,size,key,duration,playable]=middle(rows,s.at)
      const feature=playable?`<video playsinline controls preload="metadata" poster="${file(key+'.webp')}" src="${file(key+'.mp4')}" aria-label="${safe(title)}"></video>`:picture(key)
      const player=`<div class="av-screen">${feature}</div><div class="av-cinema">${kicker(group.name)}<h2>${safe(title)}</h2>
        <p class="av-sub">${time(duration)} · ${(size/1048576).toFixed(1)} MB${playable?' · Short excerpt':' · Poster only'}</p></div>`
      const sidebar=rows.map(([name,,k,d,has],at)=>gridRow(name,time(d)+(has?' · Excerpt':''),()=>set({at},true),k,at===s.at?'current':'')).join('')
      return bar('Movies',meta(group.name),prevNext(rows))+split(player,panelText('In this collection',sidebar),'av-playlist')
    }
    const groupPicker=mediaPicker(true)
    const list=indexList(rows).filter(([row])=>matches(row[0]))
    return bar('Movies',groupPicker,searchField('Movie title'))+catalogGrid(list,([[name,,key,d,playable],i])=>tile(name,time(d)+(playable?' · Excerpt':' · Poster'),picture(key),()=>go({...s,at:i,detail:true}),playable?`<div class="av-play-icon">${icon('play')}</div>`:''),'art-cards film-cards')
  }
  function audioBar(key,label){
    return `<span class="av-track"><button data-av-audio aria-label="${safe(label)}" class="av-play">${icon('play')}</button><span>${safe(label)}</span><audio preload="none" src="${file(key+'.m4a')}"></audio></span>`
  }
  function soundPanel(sample,name){
    const [key,full,length,start,wave]=sample
    const svg=wave.map((n,i)=>`<path d="M${i*5+2} ${50-n*.46}v${Math.max(3,n*.92)}"/>`).join('')
    return `<div class="av-track av-sample"><audio preload="metadata" src="${file(key+'.m4a')}"></audio>
      <div class="av-audio-title"><b>${safe(name)}</b>${meta(start||full>length+.2?time(start)+' – '+time(start+length)+' of '+time(full):time(full))}</div>
      <div class="av-wave-row"><button data-av-audio class="av-play" title="Play sample" aria-label="Play sample">${icon('play')}</button>
      <label class="av-wave"><svg viewBox="0 0 ${wave.length*5} 100" preserveAspectRatio="none" aria-hidden="true">${svg}</svg>
        <input type="range" aria-label="Seek in sample" min="0" max="${Math.max(.01,length)}" step="0.01" value="0"></label>
      <button class="av-loop" data-av-loop aria-pressed="false">Loop</button></div><div class="av-current">${meta('0:00 / '+time(length))}</div></div>`
  }
  function setAudio(audio){
    const host=audio.closest('.av-track'),control=host.querySelector('[data-av-audio]')
    const slider=host.querySelector('input')
    const refresh=()=>{
      const play=audio.paused||audio.ended
      control.innerHTML=play?icon('play'):'<svg class="icon" viewBox="0 0 24 24"><path d="M8 4v16m8-16v16" stroke-width="4"/></svg>'
      control.setAttribute('aria-label',play?'Play sample':'Pause')
      control.title=play?'Play sample':'Pause'
    }
    audio.onplay=()=>{
      for(const other of $$('.arch audio'))if(other!==audio)other.pause()
      refresh()
    }
    audio.onpause=audio.onended=refresh
    control.onclick=()=>audio.paused?audio.play().catch(()=>message('This browser could not play the sample.')):audio.pause()
    if(!slider)return
    audio.ontimeupdate=()=>{
      slider.value=audio.currentTime
      const n=Math.round((audio.currentTime/+slider.max)*host.querySelectorAll('.av-wave path').length)
      host.querySelectorAll('.av-wave path').forEach((p,i)=>p.classList.toggle('passed',i<n))
      host.querySelector('.av-current .av-meta').textContent=time(audio.currentTime)+' / '+time(slider.max)
    }
    slider.oninput=()=>{audio.currentTime=+slider.value}
    const loop=host.querySelector('.av-loop')
    loop.onclick=()=>{audio.loop=!audio.loop;loop.setAttribute('aria-pressed',String(audio.loop))}
  }
  function musicPage(){
    const group=middle(B.music,s.group),rows=group.items
    const top=mediaPicker(false)
    const bg=[2135,2146,2145,2152,2153,2141,2124,2147][s.group]
    const row=middle(rows,s.at),part=indexOf(s.partNo,row.parts.length),sample=row.parts[part]?.[1]
    const cover=`<div class="av-album">${picture(bg)}${visual.emblem()}<div>${kicker(group.name)}<h2>Track ${safe(row.track)}</h2>${meta(row.parts.length+' parts · '+row.places.length+' locations')}</div></div>`
    const segments=row.parts.length>1?tabs(row.parts.map(([n])=>'Part '+n),'Part '+row.parts[part][0],(_,partNo)=>set({partNo},true)):''
    const detail=sample?soundPanel(sample,'Part '+row.parts[part][0]+' · Sample'):'<p class="av-sub">Full audio is available in the original Archive.</p>'
    const player=cover+segments+detail
    if(s.detail){
      const related=row.places.map(text=>relatedRow(text)).join('')
      return bar('Music',meta('Track locations'),prevNext(rows,'at',{partNo:0}))+split(player,panelText('Heard in',related||'<p class="av-sub">No location is listed.</p>'),'av-music')
    }
    const entries=indexList(rows).filter(([item])=>matches(item.track+' '+item.places.join(' ')))
    const scale=Math.max(1,...rows.map(x=>x.places.length))
    const list=entries.map(([r,i])=>{
      const sample=r.parts.some(v=>v[1])?' · Sample':''
      const label=meta(r.parts.length+' parts'+sample)
      return btn(`<span class="av-no">${twoDigits(i+1)}</span><span class="av-desc"><b>Track ${safe(r.track)}</b>${label}</span>`+
        visual.segments(r.places.length,scale,16,2)+meta(r.places.length)+next,()=>set({at:i,partNo:0},true),'av-row av-scene'+(s.at===i?' current':''))
    }).join('')
    return bar('Music',top,searchField('Track or location'))+split(player+primary('Track locations',()=>go({...s,detail:true})),panelText('Tracks · Locations',list||empty()),'av-music')
  }
  function runImage(area,r){
    const code=catalog.scheduleArt[area.toLowerCase()+'-'+r[3]]
    return code&&artCan(code)?code:null
  }
  function datesBar(row){
    if(!row[6]||!row[7])return ''
    const low=Date.UTC(2021,6,28),high=Date.UTC(2024,3,30)
    const date=x=>Math.min(100,Math.max(0,(x-low)/(high-low)*100))
    const [first,last]=[date(row[6]),date(row[7])]
    const strip=Array.from({length:34},(_,i)=>`<rect x="${i*10}" y="1" width="9" height="10"/>`).join('')
    return `<div class="av-dates"><svg viewBox="0 0 340 12" preserveAspectRatio="none" aria-hidden="true">${strip}<rect x="${first*3.4}" y="1" width="${Math.max(2,(last-first)*3.4)}" height="10" class="range"/></svg>
      <div>${['Jul 2021','2022','2023','Apr 2024'].map(meta).join('')}</div></div>`
  }
  function schedulePage(){
    const area=s.area||'Events',rows=B.schedule[area.toLowerCase()]
    const dated=area!=='Events'?yearGroups(rows):null
    const groups=dated?.months||['All',...unique(rows.map(x=>x[0]))]
    const options=dated?.controls||pick('Event type',groups,s.group,group=>set({group,at:0,skip:0}))
    const list=indexList(rows).filter(([r])=>(!s.era||yearLabel(r)===s.era)&&(!s.group||r[0]===groups[s.group])&&matches(r[1]+' '+r[3]+' '+r[2]))
    if(s.detail){
      const r=middle(rows,s.at),[group,label,dates,id,items]=r
      const key=runImage(area,r),art=key?picture(key):icon(area==='Events'?'calendar':area==='Shops'?'files':'deck')
      const story=area==='Events'?findDestination(label,'story'):null
      const summary=`<div class="av-event-cover ${key?'':'no-image'}">${art}</div>${kicker(group+' · '+id)}<h2>${safe(label)}</h2><p class="av-sub">${safe(dates)}</p>${datesBar(r)}${story?primary('Read story',()=>go(story.state)):''}`
      const heading=area==='Events'?'Difficulties':area==='Shops'?'Shop inventory':'Exchanges & runs'
      const detail=items.map(([k,v])=>relatedRow(k,v)).join('')
      return bar(area,'',browseGroup(list))+split(summary,featureList(area,id)+panelText(heading,detail||'<p class="av-sub">No additional details listed.</p>'),'av-schedule-view')
    }
    const types=['Events','Summons','Shops']
    const top=bar(area,pick('Schedule',types,types.indexOf(area),n=>set({area:types[n],era:null,group:0,q:'',skip:0}))+options,searchField('Name or ID'))
    const grid=catalogGrid(list,([r,i])=>{
      const key=runImage(area,r)
      return btn((key?`<div class="av-schedule-pic">${picture(key)}</div>`:'')+
        `<div class="av-schedule-name">${kicker(r[0])}<b>${safe(r[1])}</b>${meta(r[2])}${datesBar(r)}</div>`+next,()=>go({...s,at:i,detail:true}),'av-run')
    },'av-runs')
    const data=dated?rows.filter(r=>!s.era||yearLabel(r)===s.era):rows
    return top+scopedCatalog(grid,dated?s.era||'By month':'Event type',groups.slice(1),data,r=>r[0],null,niceMonth)
  }
  // Editor IDs and Archive IDs are different for some summons. Resolve on the
  // actual resource key, with exact localized titles for entries without art.
  const assetMap=new Map(),titleMap=new Map(),records=[],chapterMap=new Map(),eventsMap=new Map(),byId=new Map()
  const origins=Object.create(null)
  const collect=(map,key,val)=>{
    if(!key&&key!==0)return
    if(!map.has(key))map.set(key,[])
    if(!map.get(key).includes(val))map.get(key).push(val)
  }
  function addEntry(state,name,group,key,extra='',aliases=[]){
    const item={state,name,group,key,index:records.length,query:fold([name,group,extra,...aliases].join(' '))}
    records.push(item)
    if(typeof key==='string'&&key&&!/^(gem|consumable\d+)$/.test(key))collect(assetMap,key,item)
    for(const label of [name,...aliases])collect(titleMap,fold(label),item)
    return item
  }
  const pickOne=(list,name='')=>{
    if(!list?.length)return null
    if(list.length===1)return list[0]
    const exact=list.filter(x=>fold(x.name)===fold(name))
    return exact.length===1?exact[0]:{name:name||list[0].name,group:list.length+' matching entries',choices:list,key:list[0].key,state:{part:'search',q:name||list[0].name,ids:list.map(x=>x.index)}}
  }
  const rawKey=key=>String(key??'').replace(/\.(portrait|hero|battle01|cutout|wide|icon)$/,'')
  const byArt=(key,text='')=>pickOne(assetMap.get(rawKey(key)),text)
  function findDestination(text,part='',area=''){
    const list=titleMap.get(fold(text))?.filter(x=>(!part||x.state.part===part)&&(!area||x.state.area===area))
    return pickOne(list,text)
  }
  function indexLibrary(){
    if(!B||records.length)return
    for(const [area,rows] of Object.entries(B.books)){
      rows.forEach(({title,section,image,summary,entries},at)=>{
        const item=addEntry({part:'story',area,at,detail:true},title,'Story · '+area+' · '+section,image,summary||entries?.[0]?.[0])
        if(area==='Main'){
          const id=at<14?at+1:at>=15&&at<=30?at:at>=32&&at<=39?at-1:0
          if(id){
            chapterMap.set(id,item)
            const ch=Object.values(catalog.chapters).flat().find(x=>x[0]===id)
            if(ch&&ch[1]!==title){
              collect(titleMap,fold(ch[1]),item)
              item.query+=' '+fold(ch[1])
            }
          }
        }
      })
    }
    B.people.forEach(({name,id,outfits},at)=>{
      const state={part:'characters',area:'Characters',at,detail:true}
      const item=addEntry(state,name,'Characters',null,String(id))
      item.key=outfits[0][0]
      byId.set('person-'+id,item)
      outfits.forEach(([asset,n,stars,text],outfit)=>{
        const suit=addEntry({...state,outfit,read:true},n,'Costumes · '+name,asset,asset+' '+name,[name+' '+n])
        const label=Object.keys(catalog.costumes).find(t=>catalog.figures[t]===asset)
        if(label){
          collect(titleMap,fold(label),suit)
          suit.query+=' '+fold(label)+' '+catalog.costumes[label][0]
          byId.set('costume-'+catalog.costumes[label][0],suit)
        }
      })
    })
    B.companions.forEach(([name,key],at)=>addEntry({part:'characters',area:'Companions',at,detail:true},name,'Companions',key))
    for(const [index,rows] of Object.entries(B.models))rows.forEach(({name,models,family},at)=>{
      const area=index==='cast'?'Story cast':'Enemies'
      const item=addEntry({part:'characters',area,at,detail:true},name,area,null,family)
      models.forEach(({asset,name,label},variant)=>{
        if(name!==item.name)collect(titleMap,fold(name),item)
        collect(assetMap,asset,{...item,state:{...item.state,variant}})
        item.query+=' '+fold(label)
      })
    })
    for(const [area,rows] of Object.entries(B.records))rows.forEach(([name,key,,sub],at)=>{
      const item=addEntry({part:'records',area,at,detail:true},name,area,key,sub)
      if(area==='Weapons'){
        const display=Object.keys(catalog.weapons).find(t=>catalog.figures[t]===key)
        if(display){
          collect(titleMap,fold(display),item)
          byId.set('weapon-'+catalog.weapons[display][0],item)
          item.query+=' '+fold(display)+' '+catalog.weapons[display][0]
        }
      }
    })
    for(const [key,rows] of Object.entries(B.schedule))rows.forEach(([kind,name,dates,id,,banner],at)=>{
      const area=titleKey(key)
      const item=addEntry({part:'schedule',area,at,detail:true},name,area+' · '+dates,runImage(area,rows[at]),[id,kind,banner].join(' '))
      if(banner)collect(assetMap,banner,item)
      collect(eventsMap,area+'-'+id,item)
    })
    linkSchedule()
    B.movies.forEach(({name,items},group)=>items.forEach(([title,,key],at)=>addEntry({part:'movies',at,group,detail:true},title,'Movies · '+name,key)))
    B.music.forEach(({name,items},group)=>items.forEach(({track,places},at)=>addEntry({part:'music',at,group,detail:true},'Track '+track,'Music · '+name,null,places.join(' '))))
    B.gallery.forEach(g=>g.items.forEach(([n,ch,title])=>addEntry(photoIndex.get(n),title,'Gallery · '+g.name,n,ch)))
    for(const [label,names] of Object.entries(catalog.memoirs)){
      const members=names.map(n=>findDestination(n,'records','Memoirs')).filter(Boolean)
      if(members.length)origins[fold(label)]=pickOne(members,label)
    }
  }
  function relatedRow(text,detail=''){
    const hit=findDestination(text,'story')||findDestination(text)
    return hit?gridRow(text,detail||hit.group,()=>go(hit.state),null,'av-reference'):
      `<div class="av-kv"><span>${clean(text)}</span><b>${clean(detail)}</b></div>`
  }
  const searchGroups=['All','Story','Characters','Records','Movies','Gallery','Music','Schedule']
  let dialogue
  function lookUp(q,section='All',ids=null,limit=240){
    const needle=fold(q)
    const matches=item=>section==='All'||titleKey(item.state.part)===section
    const list=ids?ids.map(i=>records[i]).filter(matches):records.filter(r=>matches(r)&&r.query.includes(needle))
    if(ids||!needle)return list.slice(0,limit)
    const score=r=>fold(r.name)===needle?-2:fold(r.name).startsWith(needle)?-1:0
    list.sort((a,b)=>score(a)-score(b))
    if(list.length<limit&&(section==='All'||section==='Story'||section==='Records'||section==='Characters')){
      if(!dialogue){
        dialogue=[]
        const add=(txt,item,fields)=>{if(txt)dialogue.push({query:fold(txt),line:txt,item,fields})}
        for(const r of records){
          const {part,area,at,outfit}=r.state
          if(part==='story'){
            const row=B.books[area][at]
            if(area==='Library')row.entries.forEach(([name,t],scene)=>add(name+' '+t,r,{scene}))
            else row.scenes.forEach((code,scene)=>B.lines[code]?.forEach(([,t],line)=>add(t,r,{read:true,scene,line})))
          }
          if(part==='records')B.records[area][at][2].forEach((t,leaf)=>add(t,r,{leaf}))
          if(part==='characters'&&outfit!=null)add(B.people[at].outfits[outfit][3],r,{})
          if(area==='Companions')add(B.companions[at][2],r,{})
        }
      }
      for(const {query,line,item,fields} of dialogue){
        if(!matches(item)||!query.includes(needle)||item.query.includes(needle))continue
        const pos=Math.max(0,query.indexOf(needle)-20)
        list.push({...item,state:{...item.state,...fields},snippet:(pos?'…':'')+line.slice(pos,pos+115)+(line.length>pos+115?'…':'')})
        if(list.length>=limit)break
      }
    }
    return list.slice(0,limit)
  }
  function searchPage(){
    const section=s.area||'All'
    const top=bar('Archive',searchField('Find characters, stories, dialogue…'))
    const nav=tabs(searchGroups,section,area=>set({area,skip:0},false))
    if(!s.q&&!s.ids){
      const choices=['Rion','Windblown Sand','Abstract Hunter','Coffin of Repose','The Cage','Mama']
      return top+nav+`<div class="av-scroll av-queries">${kicker('Explore the Archive')}<h2>Search stories and records</h2>${choices.map(n=>btn(n+next,()=>set({q:n}),'av-outline')).join('')}</div>`
    }
    const answers=lookUp(s.q,section,s.ids)
    return top+nav+catalogGrid(answers,r=>btn(`<span class="av-row-art">${artCan(r.key)?picture(r.key):icon('book')}</span>
      <span class="av-desc"><b>${safe(r.name)}</b>${meta(r.group+(r.state.part==='records'&&!artCan(r.key)?' · Text only':''))}${r.snippet?`<small>${clean(r.snippet)}</small>`:''}</span>${next}`,()=>go(r.state),'av-row av-find-hit'),'av-results',20)
  }
  function workbench(q){
    indexLibrary()
    if(!B||!q)return ''
    return lookUp(q,'All',null,10).map(hit=>btn(safe(hit.name)+next,()=>openFromPod(hit),'option')).join('')||'<p>No results in this Archive.</p>'
  }
  const featureKeys=new Map(),featuredBy=new Map(),prizeNames=new Map()
  function linkSchedule(){
    if(typeof archiveRefs==='undefined')return
    for(const [family,rows] of Object.entries(calendarBook.families))for(const [id,caption] of rows){
      const area=family==='Summons'?'Summons':'Events'
      const archiveId=area==='Summons'?archiveRefs.summons[id]:id
      const target=eventsMap.get(area+'-'+archiveId)?.[0]
      if(!target)continue
      const label=caption.replaceAll('\\n',' ')
      collect(titleMap,fold(label),target)
      target.query+=' '+fold(label)
      if(area==='Events'&&/^(quest|quest 1)$/i.test(target.name)){
        target.name=label
        B.schedule.events[target.state.at][1]=label
      }
      const [items]=calendarBook.contents[family.toLowerCase()+'-'+id]||[[]]
      for(const key of items){
        const prize=calendarBook.prizes[key]
        if(!prize)continue
        collect(featureKeys,target.index,key)
        collect(featuredBy,key,target)
        target.query+=' '+fold(prize[1]+' '+prize[0])
        prizeNames.set(key,prize[1])
      }
    }
    // Some equipment has no separate story in this index. Take the reader to
    // the exact featured banner(s), clearly identified as sources of the item.
    for(const [key,items] of featuredBy)if(!assetMap.has(key)){
      const title=prizeNames.get(key)
      const found={name:title,group:'Featured in '+items.length+(items.length===1?' banner':' banners'),choices:items,key,state:{part:'search',q:title,ids:items.map(r=>r.index)}}
      collect(assetMap,key,found)
      collect(titleMap,fold(title),found)
    }
  }
  function featureList(area,id){
    const target=eventsMap.get(area+'-'+id)?.[0]
    if(!target)return ''
    const rows=featureKeys.get(target.index)
    if(!rows?.length)return ''
    const items=rows.map(key=>{
      const [who,name,stars]=calendarBook.prizes[key]
      const item=byArt(key,name),open=item&&!item.choices?.includes(target)
      return btn(`<span class="av-row-art">${picture(key)}</span><span class="av-desc"><b>${safe(name)}</b>${meta(who+' · '+'★'.repeat(stars))}</span>`+(open?next:''),()=>go(item.state),'av-row av-prize','',!open)
    }).join('')
    return panelText('Featured items · '+rows.length,`<div class="av-prize-list">${items}</div>`)
  }
  let engine
  function viewerPage(){
    const demos=[['ch008001','Rion','Sickly Exile'],['ma001001','Mama','Story cast'],['mt001001','Beast Type','Enemies']]
    const [key,name,group]=demos.find(([id])=>id===s.asset)||demos[0]
    const active=!!B.clips[key]?.length
    afterReady=()=>loadModel(key,active)
    const choose=tabs(demos.map(a=>a[1]),name,(_,i)=>set({asset:demos[i][0]}))
    return bar('Characters',choose)+`<div class="av-stage">
      <div id="model-stage" aria-label="Interactive 3D model of ${safe(name)}"><div class="av-model-loading">${meta('Loading '+name)}</div></div>
      <div class="av-model-title">${kicker(group)}<h2>${safe(name)}</h2></div>
      <div class="av-model-nav"><span>Drag to rotate · Pinch or scroll to zoom</span>
        ${active?'<button type="button" id="model-pose" class="av-outline">Idle pose</button>':''}
        <button type="button" class="av-outline" id="model-spin" aria-pressed="false">Spin</button>
        <button type="button" class="av-outline" id="model-home">Reset</button></div>
    </div>`
  }
  function loadModel(key,active){
    const host=$('#model-stage')
    const fallback=()=>{
      if(host.isConnected)host.innerHTML='<div class="av-model-loading">'+picture('model-'+key,'',name)+'<p>3D requires WebGL 2. Try the desktop preview in Chrome or Edge.</p></div>'
      if(host.isConnected)$$('.av-model-nav button').forEach(b=>b.disabled=true)
    }
    const canvas=document.createElement('canvas')
    const context=canvas.getContext('webgl2',{alpha:true,antialias:true})
    if(!context||typeof viewerLibraries==='undefined'||typeof studyModels==='undefined'||!studyModels[key])return fallback()
    if(!engine)engine=viewerLibraries()
    const {THREE,GLTFLoader,OrbitControls}=engine
    const scene=new THREE.Scene()
    const camera=new THREE.PerspectiveCamera(30,1,.05,100)
    const renderer=new THREE.WebGLRenderer({alpha:true,antialias:true,canvas,context})
    renderer.outputColorSpace=THREE.SRGBColorSpace
    renderer.setPixelRatio(Math.min(2,devicePixelRatio))
    renderer.domElement.setAttribute('aria-label','Rotate and zoom the model')
    const controls=new OrbitControls(camera,canvas)
    controls.enableDamping=true
    controls.autoRotateSpeed=1
    const daylight=new THREE.DirectionalLight(0xfff8ee,1.6)
    daylight.position.set(4,7,4)
    scene.add(daylight,new THREE.HemisphereLight(0xffffff,0x908878,2.3))
    const observer=new ResizeObserver(()=>resize())
    let model,mixer,playing=active,spin=false,t0=0,frame=0,stopped=false,box
    const free=obj=>obj.traverse(x=>{
      x.geometry?.dispose()
      const materials=Array.isArray(x.material)?x.material:[x.material]
      for(const m of materials)if(m){
        for(const v of Object.values(m))if(v?.isTexture)v.dispose()
        m.dispose()
      }
      x.skeleton?.dispose()
    })
    dispose=()=>{
      stopped=true
      cancelAnimationFrame(frame)
      observer.disconnect()
      controls.dispose()
      mixer?.stopAllAction()
      free(scene)
      renderer.dispose()
      renderer.forceContextLoss()
    }
    const resize=()=>{
      if(!box||!host.clientWidth||!host.clientHeight)return
      const w=host.clientWidth,h=host.clientHeight
      renderer.setSize(w,h,false)
      camera.aspect=w/h
      const v=THREE.MathUtils.degToRad(camera.fov/2)
      const size=box.getSize(new THREE.Vector3()),center=box.getCenter(new THREE.Vector3())
      const distance=(Math.max(size.y,size.x/camera.aspect)*.56)/Math.tan(v)+size.z*.36
      camera.near=distance/1000
      camera.far=distance*20
      camera.position.set(center.x,center.y+.035*distance,center.z+distance)
      camera.updateProjectionMatrix()
      controls.target.copy(center)
      controls.minDistance=distance*.1
      controls.maxDistance=distance*4
      controls.update()
    }
    const draw=now=>{
      if(stopped)return
      const dt=Math.min(.05,(now-t0)/1000)
      t0=now
      const allow=document.documentElement.dataset.motion!=='off'
      if(playing&&allow&&mixer)mixer.update(dt)
      controls.autoRotate=spin&&allow
      controls.update(dt)
      renderer.render(scene,camera)
      frame=requestAnimationFrame(draw)
    }
    const bytes=Uint8Array.from(atob(studyModels[key]),c=>c.charCodeAt(0))
    new GLTFLoader().parse(bytes.buffer,'',gltf=>{
      if(stopped){free(gltf.scene);return}
      host.replaceChildren(canvas)
      model=gltf.scene
      scene.add(model)
      if(active){
        mixer=new THREE.AnimationMixer(model)
        const clip=THREE.AnimationClip.parse(B.clips[key][0][1])
        clip.uuid=THREE.MathUtils.generateUUID()
        mixer.clipAction(clip).play()
        mixer.update(0)
        const pose=$('#model-pose')
        pose.setAttribute('aria-pressed','true')
        pose.onclick=()=>{
          playing=!playing
          if(playing)mixer.timeScale=1
          else {mixer.stopAllAction();mixer.clipAction(clip).reset();mixer.clipAction(clip).play();mixer.setTime(0)}
          pose.setAttribute('aria-pressed',String(playing))
          pose.textContent=playing?'Idle pose':'Still pose'
        }
      }
      model.updateMatrixWorld(true)
      box=new THREE.Box3().setFromObject(model,true)
      const width=box.getSize(new THREE.Vector3()).length()
      const grid=new THREE.GridHelper(width*2,20,0x96917d,0xa9a080)
      grid.position.y=box.min.y
      grid.material.transparent=true
      grid.material.opacity=.4
      scene.add(grid)
      $('#model-spin').onclick=e=>{spin=!spin;e.currentTarget.setAttribute('aria-pressed',String(spin))}
      $('#model-home').onclick=()=>{spin=false;$('#model-spin').setAttribute('aria-pressed','false');resize()}
      resize()
      observer.observe(host)
      draw(performance.now())
    },fallback)
  }
  let related=[],liveLinks=[],activeOrigin=null
  function bannerMatch(family,id){
    const row=calendarBook.families[family]?.find(x=>String(x[0])===String(id))
    if(!row)return null
    const [,name,key]=row,area=family==='Summons'?'Summons':'Events'
    const title=name.replaceAll('\\n',' ')
    if(typeof archiveRefs!=='undefined'){
      const ref=area==='Summons'?archiveRefs.summons[id]:Number(id)
      const target=pickOne(eventsMap.get(area+'-'+ref),title)
      if(target)return target
    }
    const exact=key&&byArt(key,title)
    if(exact?.state?.area===area)return exact
    if(area==='Events'){
      const entry=pickOne(eventsMap.get(area+'-'+id),title)
      if(entry&&(fold(title)===fold(entry.name)||entry.group.startsWith(area)&&B.schedule.events[entry.state.at]?.[0]===family))return entry
    }
    return findDestination(title,'schedule',area)||findDestination(title,'story','Scenes')
  }
  function calendarMatch(n){
    const [kind,name,start,,art]=calendarBook.events[n]||[]
    const area=({summon:'Summons',event:'Events',shop:'Shops'})[kind]
    if(!area)return null
    if(typeof archiveRefs!=='undefined'&&archiveRefs.timeline[n]!=null){
      const exact=pickOne(eventsMap.get(area+'-'+archiveRefs.timeline[n]),name)
      if(exact)return exact
    }
    const hit=byArt(art,name)
    if(hit&&hit.state.area===area)return hit
    const title=name.replaceAll('\\n',' ')
    const choices=titleMap.get(fold(title))?.filter(r=>r.state.part==='schedule'&&r.state.area===area)||[]
    const timed=choices.filter(c=>B.schedule[area.toLowerCase()][c.state.at][6]===Date.UTC(2021,6,28,2)+1000*start)
    return pickOne(timed.length?timed:choices,title)||findDestination(title,'story','Scenes')
  }
  function gather(link,addCast=true){
    if(!link)return
    const add=item=>{if(item&&!related.some(r=>r.index!=null&&r.index===item.index||r===item))related.push(item)}
    if(link.choices)link.choices.forEach(add)
    else add(link)
    if(addCast&&link.state.area==='Characters'&&link.state.outfit!=null){
      const person=B.people[link.state.at]
      add(byId.get('person-'+person.id))
    }
    if(link.state.part==='schedule'&&link.state.area==='Events'){
      const scene=findDestination(link.name,'story','Scenes')
      if(scene)gather(scene,false)
    }
  }
  function attach(node,item,cls=''){
    if(!node||!item||node.querySelector(':scope > .av-marker'))return
    // Text rows keep a separate link at the end. Thumbnail shortcuts belong
    // to the artwork, independent of the height of a wrapped caption.
    if(node.matches('.gear-piece,.owned-memo,.memo-piece')){
      node=node.querySelector('.art')||node
      cls='tiny-mark'
    }else if(node.matches('.stock.tile')){
      node=node.querySelector('.art-body')||node
    }
    if(node.querySelector(':scope > .av-marker'))return
    if(node.matches('.art'))node.removeAttribute('aria-hidden')
    const inline=node.matches('.record,.shelf-row,.shelf-item,.shelf-header,.member-kit,.owned-piece,.quest-line,.prize-line,.picker-caption,.kit-info,.time-line,.event-list .banner-tile,.row-control,h3,b')
    const badge=document.createElement('a')
    const label='Open in Archive · '+item.name+' · '+item.group
    badge.className='av-marker '+(inline?'inline-mark':'art-mark')+(cls?' '+cls:'')
    badge.tabIndex=0
    badge.setAttribute('role','link')
    badge.setAttribute('aria-label',label)
    // Suppress inherited hover tooltips on the book. The accessible name stays complete.
    badge.title=''
    badge.dataset.arc=liveLinks.push(item)-1
    badge.innerHTML=icon('book')
    if(!inline&&getComputedStyle(node).position==='static')node.classList.add('av-place')
    node.append(badge)
  }
  function decorate(){
    if(!B||page==='archive')return
    const sheet=$('.sheet,.overview')
    const header=$('[data-do="related"]')
    related=[]
    liveLinks=[]
    if(!sheet)return
    indexLibrary()
    const priority='.inspector,.current,.selected,.active,.chosen,.picked,.looking,.viewed,.keeper,.tight-hero'
    const list=sel=>[...sheet.querySelectorAll(sel)].sort((a,b)=>Number(!!b.closest(priority))-Number(!!a.closest(priority)))
    for(const el of list('[data-chapter],[data-time-row],[data-pick-family]')){
      const d=el.dataset
      const item=d.chapter?chapterMap.get(Number(d.chapter)):d.timeRow!=null?calendarMatch(d.timeRow):bannerMatch(d.pickFamily,d.eventId)
      if(!item)continue
      gather(item)
      attach(el.matches('.time-line>span')?el.parentElement:el,item,el.matches('.focus-caption h3,.picker-caption,.destination')?'featured':'')
    }
    for(const el of list('.art[data-art]')){
      if(el.closest('[data-chapter],.prize-poster'))continue
      const key=rawKey(el.dataset.art)
      const item=byArt(key,el.querySelector('img')?.alt)
      if(!item)continue
      if(el.closest('[data-time-row],[data-pick-family]'))continue
      gather(item)
      const host=el.closest('.tailor-item,.tailor-kin button,.tailor-poster,.stock-poster,.karma-portrait,.tile.stock,.gift-image,.parcel,.quest-line,.shelf-item,.gear-piece,.member-kit,.character-tile,.kit-info,.memo-piece,.fix-piece,.owned-memo,.change-art,.prize-line,.casting,.class-art,.banner-tile,.record,.owned-piece,.event-mini,.shelf-row,.memo-set,.prize-poster,.overview-deck,.rank-row')
      if(host?.matches('.tailor-poster'))continue
      if(el.closest('.party,.banner-shelf,.recap-list,.collection-art,.choice-stack')||!host){
        if(el.closest('.art')===el&&el.querySelector('img')){
          el.removeAttribute('aria-hidden')
          attach(el,item,'tiny-mark')
        }
      }else if(host.matches('.shelf-row,.memo-set')){
        const name=host.querySelector('b')?.textContent
        const group=origins[fold(name)]||findDestination(name,'characters','Characters')
        if(group){gather(group);attach(host,group)}
        else {el.removeAttribute('aria-hidden');attach(el,item,'tiny-mark')}
      }else{
        const feature=host.matches('.stock-poster,.gift-image,.karma-portrait,.fix-piece,.kit-info,.casting,.prize-poster,.parcel')
        const thumb=host.matches('.tailor-item,.stock.tile')?'corner-mark':host.matches('.tailor-kin button,.gear-piece,.change-art,.character-tile,.memo-piece,.owned-memo,.class-art')?'tiny-mark':''
        attach(host,item,feature?'featured':thumb)
      }
    }
    for(const el of list('.kit-info b,.member-kit b,.record b,.memo-perk b,.shelf-header h2,.desc b,.field b,.focus-caption h3,.record .desc small,.story-swap b,.player-story b,.banner-title,.hero-name,.boss-name,.calendar-title,.change-art b,.fix-piece b,.pane h3,[data-lookup]')){
      const name=el.dataset.lookup||el.textContent.trim()
      const hit=origins[fold(name)]||findDestination(name)
      if(!hit)continue
      gather(hit)
      const host=el.closest('button,.kit-info,.shelf-header,.fix-piece,.casting,[data-lookup]')||el
      if(!host.matches('.gift-image+h3')&&!host.closest('.focus-caption')&&!host.querySelector('.av-marker')&&host.clientWidth>74)attach(host,hit,'text-mark')
    }
    const boss=sheet.querySelector('select[aria-label="Boss"]')
    if(boss){
      const element=({Fiery:'Fire',Soggy:'Water',Windy:'Wind',Bright:'Light',Bleak:'Dark'})[boss.value.split(' ')[0]]
      const item=findDestination('Cursed God: '+element,'characters','Enemies')
      if(item){gather(item);attach(boss.parentElement,item,'boss-mark')}
    }
    if(header){
      header.classList.toggle('linked',related.length>0)
      header.title=related.length?related.length+' related Archive entries':'Search the Archive'
      header.setAttribute('aria-label',header.title)
    }
  }
  const scrollers=()=>$$('.sheet .scroll,.sheet .tabs,.sheet .banner-wall,.sheet .choices,.sheet .binding-rows,.sheet .rail,.sheet .party,.sheet .tabs,.overview,.library,.catalog')
  function openFromPod(item,origin=activeOrigin||document.activeElement){
    if(!item)return
    if(overlay.open)overlay.close()
    begin(item.state)
    history=[]
    fromPod={page,y:scrollY,pos:scrollers().map(e=>[e.scrollLeft,e.scrollTop]),id:origin?.dataset.arc,control:origin?.dataset.control,focus:origin?.dataset.do}
    activeOrigin=null
    navigate('archive')
  }
  function restore(){
    if(!fromPod||page!==fromPod.page)return
    const {pos,y,id,control,focus}=fromPod
    scrollers().forEach((el,i)=>{el.scrollLeft=pos[i]?.[0]||0;el.scrollTop=pos[i]?.[1]||0})
    window.scrollTo(0,y)
    const target=id!=null?$(`[data-arc="${id}"]`):control?$(`[data-control="${control}"]`):focus?$(`[data-do="${focus}"]`):null
    target?.focus({preventScroll:true})
    fromPod=null
  }
  const openAsset=key=>{indexLibrary();const r=byArt(key);if(r)openFromPod(r);else openRelated()}
  function openRelated(){
    const ref=$('[data-do="related"]')
    if(!related.length)return openFromPod({state:{part:'search'}},ref)
    const list=related.map(item=>btn(`<span class="av-row-art">${artCan(item.key)?picture(item.key):icon('book')}</span>`+
      `<span class="av-desc"><b>${safe(item.name)}</b>${meta(item.group)}</span>`+next,()=>openFromPod(item,ref),'av-row')).join('')
    dialog('Related in Archive',`<div class="av-cross-head"><label class="av-find">${icon('search')}<input type="search" id="related-filter" placeholder="Filter these entries" aria-label="Filter these entries"></label>
       ${btn('All Archive'+next,()=>openFromPod({state:{part:'search',q:$('#related-filter').value}},ref),'av-outline')}</div><div class="av-cross-scroll">${list}</div>`)
    $('#related-filter').oninput=e=>{
      const term=fold(e.target.value)
      $$('.av-cross-scroll button').forEach((b,i)=>b.hidden=!related[i].query.includes(term))
    }
  }
  function takeLink(event){
    const target=event.target.closest('[data-arc]')
    if(!target||event.type==='keydown'&&!['Enter',' '].includes(event.key))return
    event.preventDefault()
    event.stopImmediatePropagation()
    openFromPod(liveLinks[Number(target.dataset.arc)],target)
  }
  document.addEventListener('click',takeLink,true)
  document.addEventListener('keydown',takeLink,true)
  function output(){
    fns=[]
    arrowHandler=null
    afterReady=null
    if(!B)return '<main class="arch"><p class="av-nothing">The Archive requires the local review data. Use the standalone HTML copy for the full study.</p></main>'
    indexLibrary()
    const pages={home:homePage,groups:registerPage,characters:peoplePage,story:storyPage,records:recordsPage,viewer:viewerPage,gallery:galleryPage,movies:moviesPage,music:musicPage,schedule:schedulePage,setup:setupPage,search:searchPage}
    return `<main class="arch arch-${s.part}${s.detail?' av-detail':''}">${s.hub?hubPage():(pages[s.part]||homePage)()}${ribbon()}</main>`
  }
  function mount(){
    if(!$('.arch'))return
    $$('.arch audio').forEach(setAudio)
    for(const n of $$('.arch .current'))if(n.closest('.av-tabs,.av-rail')){
      const host=n.closest('nav')
      if(host)host.scrollLeft=n.offsetLeft-host.offsetLeft-(host.clientWidth-n.clientWidth)/2
    }
    fitScope()
    const hit=$('.arch .av-line.hit')
    if(hit)hit.scrollIntoView({block:'center'})
    const backButton=$('header [data-do="back"]')
    if(backButton){
      const label=history.length?'Back':pageTitle(historyStack.at(-1))
      backButton.title='Back to '+(history.length?'previous Archive view':label)
      backButton.setAttribute('aria-label',backButton.title)
      if(backButton.querySelector('span'))backButton.querySelector('span').textContent=label
    }
    afterReady?.()
  }
  function teardown(){
    dispose()
    dispose=()=>{}
    for(const el of $$('.arch audio,.arch video'))el.pause()
  }
  document.addEventListener('click',e=>{
    const b=e.target.closest('[data-vault]')
    if(b&&!b.disabled)fns[Number(b.dataset.vault)]?.()
  })
  document.addEventListener('change',e=>{
    const el=e.target
    if(el.matches('[data-av-select]'))fns[Number(el.dataset.avSelect)]?.(Number(el.value))
  })
  document.addEventListener('input',e=>{
    const el=e.target
    if(!el.matches('.arch .av-find input'))return
    const cursor=el.selectionStart
    set({q:el.value,skip:0,ids:null})
    const input=$('.arch .av-find input')
    input?.focus({preventScroll:true})
    input?.setSelectionRange(cursor,cursor)
  })
  document.addEventListener('keydown',e=>{
    if(page!=='archive'||overlay.open||e.altKey||e.ctrlKey||e.metaKey||e.target.matches('input,select,textarea,video,audio'))return
    if(e.key==='/'){
      e.preventDefault()
      if(!$('.arch .av-find input'))jump('search')
      $('.arch .av-find input')?.focus()
      return
    }
    if(arrowHandler&&['ArrowLeft','ArrowRight'].includes(e.key)){
      e.preventDefault()
      arrowHandler(e.key==='ArrowLeft'?-1:1)
    }
  })
  const backdrop=k=>B?picture(k):''
  return {output,begin,mount,teardown,current,reference,backStep,restore,decorate,openRelated,openAsset,workbench,backdrop,assetURL:key=>file(artKey(key))}
})()
