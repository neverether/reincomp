const archiveSamples=(()=>{
  const list=[]
  function add(id,label,section,note,opts={}){
    const part=section==='Overview'?id:section.toLowerCase()
    list.push({id,label,section,note,state:{part,...opts},args:{page:'archive',part:id}})
  }
  function front(part,note){add(part.toLowerCase(),part+' index',part,note,{hub:true})}
  add('home','Archive home','Overview','Browse all seven collections. Turn the cover with the arrows or open any section from the filmstrip.')
  add('groups','All groups','Overview','Filter the full Archive by section or search by series, character, event album or month. Open a result to see the collection in context.')
  add('search','Search','Overview','Find a line, record or character, then open a match in context.',{q:'windblown'})
  add('setup','Building the index','Overview','Inspect the first-run progress screen. The total comes from the local index build.')
  front('Story','Choose a campaign season, a character collection or a Record event. Change between dialogue and written stories.')
  const chapters=[['girl','Girl'],['sun-moon','Sun / Moon'],['people-world','People / World'],['scenes','Character quests'],['dark-memories','Dark Memories'],['dusk','Recollections of Dusk'],['side','Side stories'],['event-stories','Record events']]
  chapters.forEach(([id,label],i)=>add(id,label,'Story',i<3?'Browse this season’s chapters and inspect its scenes, art and written recollections.':i===7?'Choose an event to read its script or library text. Open the same event in Schedule.':'Read this collection by character and explore the related character files.',{area:i<3?'Main':i===6?'Side':'Scenes',shelf:id}))
  add('library','Written stories','Story','Read all 133 library collections alongside their matching scene groups.',{area:'Library',hub:true})
  chapters.forEach(([id,label],i)=>{
    if(i!==6)add('library-'+id,label,'Story','Read this collection in the Library. Follow the link on any written entry to open its matching dialogue.',{area:'Library',shelf:id})
  })
  add('chapter','Chapter scenes','Story','Compare the lengths and opening lines of scenes in a chapter.',{area:'Main',detail:true})
  add('reader','Reader','Story','Read the dialogue, change scenes or try the available voice samples.',{area:'Main',detail:true,read:true})
  add('written','Written entry','Story','Switch between the written account and the corresponding dialogue.',{area:'Library',detail:true,at:1})
  front('Characters','Start with the main or guest cast, companions, story models, enemies or the interactive 3D viewer.')
  add('main-cast','Main cast','Characters','Compare the original cast, costume totals and voice samples.',{area:'Characters',roster:1})
  add('guests','Guests','Characters','Browse crossover characters and their costumes.',{area:'Characters',roster:2})
  add('character','Character file','Characters','Browse a character’s outfits, play a voice line or jump to the stories about that character.',{detail:true})
  add('costume','Costume','Characters','Inspect the selected character’s costume and read its story.',{detail:true,read:true})
  for(const [id,area] of [['companions','Companions'],['cast','Story cast'],['enemies','Enemies']]){
    add(id,area,'Characters','Inspect '+area.toLowerCase()+' and the available variants.',{area})
    add(id+'-detail',area==='Companions'?'Companion file':area==='Enemies'?'Enemy variants':'Cast variants','Characters','Open one entry in this collection.',{area,detail:true})
  }
  add('viewer','3D viewer','Characters','Rotate and zoom. Compare Rion, Mama and a Beast Type model.',{part:'viewer'})
  front('Records','Browse reports by character, Lost Archives by season, or collections of equipment stories.')
  for(const [id,area,scope] of [['reports','Reports','character'],['lost-archives','Lost Archives','season'],['weapons','Weapons','type'],['memoirs','Memoirs','series'],['debris','Debris','kind']]){
    add(id,area,'Records','Filter '+area.toLowerCase()+' by '+scope+', or search directly by name.',{area})
    add(area==='Weapons'?'record':id+'-entry',area==='Weapons'?'Weapon story':area==='Reports'?'Report':area==='Memoirs'?'Memoir':area==='Debris'?'Debris entry':'Lost entry','Records','Read an original record, inspect the artwork or switch pages.',{area,detail:true})
  }
  front('Movies','See story films by season, announcements by year, title-screen films and other clips.')
  const seasons=['Girl','Sun / Moon','People / World']
  ;[...seasons,'Title screen','2021','2022','2023','2024','Other clips'].forEach((label,group)=>add('films-'+group,label,'Movies','Browse original posters, runtimes and available excerpts in this collection.',{group}))
  add('player','Movie player','Movies','Play a short excerpt from a local movie.',{detail:true})
  front('Gallery','Find stills by season, albums by event, story artwork, covers, stained glass and photos.')
  seasons.forEach((label,group)=>add('stills-'+group,label,'Gallery','Browse original stills for this campaign season.',{area:'Stills',group}))
  add('event-scenes','Event albums','Gallery','Browse all 45 Record albums by cover or title.',{area:'Event scenes',albums:true})
  add('album','Event images','Gallery','Inspect the images for one event and jump to its story.',{area:'Event scenes',group:3})
  ;['Lost Archives','Dark Memories','Record art','Character quests','Recollections of Dusk','Movie covers','Record covers','Reports','Stained glass','Photos'].forEach((label,i)=>{
    add(i===0?'library-art':i===9?'photos':'art-'+(48+i),label,'Gallery','Browse '+label.toLowerCase()+'. Open an image to zoom and step through this collection.',{area:i===9?'Photos':'Library art',group:48+i})
  })
  add('image','Image viewer','Gallery','Zoom one photo. Use the arrow keys or onscreen controls.',{area:'Photos',group:57,detail:true,at:23})
  front('Music','Find music by season, character, event, side story, battle or other use.')
  ;[...seasons,'Character stories','Events','Side stories','Battle','Other'].forEach((label,group)=>add('music-'+group,label,'Music','Browse a track group, select a part, play a sample or open the original locations.',{group}))
  add('track','Track locations','Music','Select a part, seek, loop or follow a story location.',{detail:true})
  front('Schedule','Inspect event families and browse summons or shops by year and month.')
  for(const [id,area] of [['events','Events'],['summons','Summons'],['shops','Shops']]){
    add(id,area,'Schedule','Inspect '+area.toLowerCase()+' with their original dates and contents.',{area})
    add(id.slice(0,-1),area.slice(0,-1)+' detail','Schedule','Review dates, exchanges and available contents for this entry.',{area,detail:true})
  }
  list.forEach(entry=>{if(entry.state.area==='Library')entry.mode='Written stories'})
  return list
})()
