'use strict'

// Stable preview links, sample selections and the notes used by the tab browser.
// Keep the menu names aligned with the pinned Pod Programs templates.
const podStudy = (() => {
  const programs = []
  const slug = name => name.toLowerCase().replace(/[^a-z0-9]+/g,'-').replace(/^-|-$/g,'')
  let category, program
  function start(id,name,group=category) {
    category=group
    program={id,name,group,views:[]}
    programs.push(program)
  }
  function sample(label,note,state={},section='',options={}) {
    const id=options.id || slug([section,label].filter(Boolean).join(' '))
    program.views.push({label,note,state,section,...options,id})
  }
  const tab=(label,note,state={},section='',options)=>sample(label,note,{tab:label,...state},section,options)
  start('display','Display','System')
  sample('GPU','Window mode and resolution apply on save. Choose an upscaler to reveal its quality and sharpening controls.')
  sample('Upscaling','Compare quality with sharpening. Choose Off to remove both dependent controls.',{},'',{settings:{upscale:'AMD FSR 3.1',quality:'Balanced',sharp:35}})
  sample('HDR','Review the experimental Windows GPU controls for peak brightness, paper white and UI brightness. The sample uses nits and does not change the monitor.',{},'',{settings:{hdr:'SDR to HDR'}})
  sample('Software','The CPU renderer removes GPU upscaling. Its change applies on the next launch.',{},'',{settings:{renderer:'Software'}})
  sample('Linux','Check the platform-specific controls for resolution, frame rate and texture size.',{},'',{os:'linux'})

  start('controller','Controller')
  for(const [topic,note,selected] of [
    ['Basics','Pick a mapping to see it on the diagram. Switch pads to compare button names and the same keyboard shortcut.',0],
    ['Field','Movement, auto-run, walk and interaction commands use the left stick and face buttons.',1],
    ['Menus','Check the shoulder buttons for tab navigation and the stick for scrolling lists.',0],
    ['Battle','Select a command to highlight its combination of buttons. Keyboard shortcuts stay alongside it.',1],
    ['All buttons','Scan the complete button table and switch the context between Field, Menus and Battle.',0],
    ['Settings','Adjust the cursor and stick response. Windows also offers the DualSense touchpad setting.',0]
  ])sample(topic,note,{},'',{topic,selected,pad:topic==='Battle'?'playstation':'xbox'})

  for(const [index,context] of ['Field','Menus','Battle'].entries())sample(context,'Compare the PlayStation layout and keyboard shortcuts for '+context.toLowerCase()+'. The diagram follows the selected row.',{},'PlayStation controls',{topic:'All buttons',selected:index,pad:'playstation',settings:{padContext:context}})
  start('language','Language')
  tab('Game language','The active language and the selected pack are shown separately. Pick a translation to inspect its source.',{selected:1})
  tab('Loaded packs','Check locale, fallback and status before removing a local translation. The active pack stays protected.')
  tab('Load a pack','Inspect the example JSON pack and its locale before adding it to the language list.')

  start('mods','Mods')
  tab('Quests','Adjust rewards and EXP separately, or apply a preset across all groups.',{'Free stamina':true,'Reward multiplier':'×3'})
  tab('Items & shops','Review stamina conversion, ticket exchange, shop stock and Lost Items together.',{'Unlimited shop stock':true,'Lost Items give gems':true})
  tab('Summons','Tune duplicate four-star drops and medal conversion independently.',{'No duplicate ★4':true})
  tab('World','Set the main character once, then make exceptions for specific story roles.',{'Play the story as':'Guardian Traveler'})
  sample('Story characters','Choose an outfit for a single role. Reset the overrides to go back to the story defaults.',{tab:'World',casting:true,role:1})
  tab('Challenges','Check whether comfort options pause challenge rewards before saving a harder ruleset.',{'Hard enemies':'×2','Slow skills':true})
  tab('Startup','Preview the next launch with opening notices and automatic movies skipped. Control daily news separately. Tap to Start and story playback remain available.',{'Skip splash screens and startup videos':true})
  tab('Interface','Preview mission and gift counts and the roulette shortcut. These switches take effect on launch and stay independent of gameplay presets.',{'Hide mission and gift counts':true})
  tab('Camera','Inspect free camera movement, character follow and fixed direction in 3D scenes.',{'Free camera':true})

  start('backups','Save data')
  sample('Backups','Review the sample save files in date order or create a backup for this session.')
  sample('Restore','Check the chosen file before typing RESTORE. An incomplete confirmation cannot proceed.',{},'',{open:'restore'})
  sample('In game','Restore stays locked while Lunar Tear is running. The backup list remains visible.',{},'',{mode:'playing'})

  start('patcher','Content patcher','Progress')
  const selection={Summons:[0,2,3,35,48],Record:[1,2],Variation:[0],Bonus:[1,3,4]}
  const custom={tab:'Content',step:'custom',preset:2,family:'Summons',picks:selection}
  sample('Choose a mode','Start with Everything open, Custom banners or Follow the calendar. Choosing a mode opens a preview before anything is applied.',{tab:'Content'},'Content',{id:'content'})
  sample('Everything open','Check all 155 configured summon banners and 110 events, including both types of medal shop.',{tab:'Content',step:'all'},'Content',{id:'everything-open'})
  sample('Custom banners','Inspect a banner to see its contents. Use the checkboxes to include banners or search for a character across them.',custom,'Content',{id:'custom-content'})
  sample('Follow the calendar','Review the first week, expiring medals, summon shards, season rewards and preserved progress before you start.',{tab:'Content',step:'start'},'Content',{id:'follow-calendar'})
  sample('Calendar active','Try switching to manual content. Stopping the loop and applying content are separate actions.',{tab:'Content',calendar:true},'Content',{id:'calendar-active'})
  for(const [index,family] of ['Summons','Record','Variation','Bonus'].entries()){
    const note=['Inspect the linked costumes and equipment. Use None or All on this family, then refine your choices individually.',
      'Select a Record to see its quest count, first-clear rewards and exchange items.',
      'Compare the difficulty breakdown and first-clear gems of each Variation.',
      'Search the special and seasonal quests by title or ID and check their first-clear rewards.'][index]
    sample(family,note,{...custom,family,selectedCard:index===0?35:0,onlyChosen:index===0},'Choose content')
  }
  sample('Review choices','Inspect four family totals and choose the two medal shop settings independently. Return to any family to edit it.',{...custom,step:'review'},'Choose content',{id:'review-choices'})
  sample('Story only','The quick pick closes all four limited families. The story, permanent quests, event summon and ticket summons remain available.',{...custom,step:'review',picks:{Summons:[],Record:[],Variation:[],Bonus:[]}},'Choose content',{id:'story-only'})
  sample('Advanced','Inspect the pending family and shop selections together. Invalid sample JSON keeps Apply disabled.',{...custom,step:'advanced'},'Choose content',{id:'advanced'})
  const cal={tab:'Schedule',calendar:true}
  const calendarSample=(label,note,args={})=>sample(label,note,{...cal,...args},'Calendar',{id:slug(label)})
  calendarSample('Schedule','Review the current week, calendar speed and date display. Next update previews changes to open content.')
  calendarSample('Timeline','Zoom from two weeks out to three months, filter event families and inspect the selected interval.',{tab:'Timeline',feature:1,zoom:'6 weeks'})
  calendarSample('Week map','Compare 144 weeks of actual event activity by category. Inspect any week or review a jump to a later one.',{step:'map',mapWeek:17})
  calendarSample('Jump to','Search the upcoming weeks and preview open content, missed days and rewards before advancing.',{step:'jump',jump:17})
  calendarSample('Next update','Review what opens and closes together before advancing the calendar.',{step:'next'})
  calendarSample('Next week','Compare the next seven days with what is open now. Review expiring events before moving forward.',{step:'week'})
  sample('Previous versions','Compare past configurations and the current one before restoring a version.',{tab:'Previous versions',version:1},'Files',{id:'previous-versions'})
  sample('Original file','Inspect the original file and preview the two separate actions for using it and exporting the current data.',{tab:'Original file'},'Files',{id:'original-file'})

  start('gacha','Summon rates')
  tab('Summons','Adjust the four-star and three-star shares. The remaining two-star rate updates as you type.')
  sample('Draw chart','Change the draw count to compare the chance of zero, one or multiple four-star results. The chart uses independent base rates.',{tab:'Summons',drawChart:true,draws:20})
  sample('Invalid total','A negative two-star balance disables Save. Lower a rate or choose a preset to correct it.',{tab:'Summons',four:90,three:15})
  tab('Special Gift Roulette','Compare the five rewards with their default chances. The probabilities must add to 100%.',{wheel0:56,wheel1:28,wheel4:1.3})

  start('users','Players')
  tab('Identity','Compare the selected profile with the player currently in use. View details or switch without deleting the active profile.',{picked:2})
  sample('Profile details','Inspect the example account identifiers, registration date and login history.',{tab:'Identity',picked:1},'',{open:'identity'})
  tab('Currencies','Review free gems, paid gems and gold. Open the selected player’s balance in Items.')
  tab('Inventory','Compare inventory counts, then open the relevant editor directly for this profile.')
  sample('New player','Review creation before switching to a fresh, separate player.',{tab:'Identity'},'',{open:'new-player'})

  // The six cards and their 25 groups follow android_gift.py.
  const gifts={
    Currency:{
      'Gems & gold':['Free gems','Paid gems','Gold'],
      'Medals & coins':['Medal','Rare Medal','Arena Coin','Dark Coin','Silver Automata Medal']
    },
    Summoning:{
      'Summon tickets':['Premium Summon Ticket','Premium Summon Ticket x10','Silver Premium Summon Ticket','★★★+ Premium Summon Ticket'],
      'Summon shards':['Shard (Sunset Swimwear)','Shard (Automata Crossover)','Shard (Abstract Monster)']
    },
    'Character growth':{
      Enhancement:['Small Character Enhancement','Medium Character Enhancement','Large Character Enhancement','XL Character Enhancement','Dex. Character Enhancement'],
      Handbooks:['Beginner’s Handbook','Intermediate Handbook','Advanced Handbook'],
      'Wish fragments':['Small Wish Fragment','Medium Wish Fragment','Large Wish Fragment'],
      'Insignias & agents':['Insignia of Skill','Insignia of Quality','Growth Agent','Curing Agent','Active Agent'],
      'Awakening stones':['Awakening Stone · Abstract Girl','Awakening Stone · Abstract Hunter','Awakening Stone · Abstract Monster'],
      'Karma stones':['Karma Stone','Dark Karma Stone','Dusk Karma Stone'],
      Verses:['Verse of Truth']
    },
    'Weapon growth':{
      Enhancement:['Small Weapon Enhancement','Medium Weapon Enhancement','Large Weapon Enhancement','XL Weapon Enhancement'],
      'Slabs & antler bits':['Small Slab Fragment','Medium Slab Fragment','Large Slab Fragment','Small Cursed-God Antler Bit'],
      Adamant:['Adamant','Fire Adamant','Water Adamant','Wind Adamant'],
      Gemstones:['Ruby','Aquamarine','Emerald','Topaz'],
      Minerals:['Nepheline','Zeolite','Rattlestone','Quartz Sand','Yellow Sand'],
      'Pearls & crystals':['Pearl','Natural Pearl','Black Pearl','Rare Cursed God Crystal']
    },
    Collection:{
      Characters:['Abstract Monster','Guardian Traveler','Dissenting Gunman','Bloodless Monster'],
      Weapons:['Faith','Beastbain','Ancient Overlord','Phoenix Dagger'],
      Companions:['Bear · Indy','Bear · Precious','Bear · Sandra','Bear · Patch'],
      Memoirs:['Solemnity','Meetings','Prey','Destiny'],
      Debris:['Toughness Fragment','Vigor Fragment','Aegis Fragment','Fleetfoot Fragment']
    },
    Everyday:{
      Stamina:['Small Stamina Recovery','Medium Stamina Recovery','Large Stamina Recovery'],
      'Skip & explorer tickets':['Skip Ticket','Explorer’s Ticket'],
      Fish:['Small Fish','Medium Fish','Large Fish','Massive Fish']
    }
  }
  const singleGift=['Characters','Companions','Debris']
  const giftNotes={
    'Gems & gold':'Free gems, paid gems and gold stay separate. Choose a player and send a quantity to their Gift Box.',
    'Medals & coins':'Compare regular, rare, Arena, Dark and crossover currency icons before choosing an amount.',
    'Summon tickets':'Check the ticket type and quantity together. A single ticket and a ten-pull ticket have different icons.',
    'Summon shards':'Inspect which banner a shard belongs to before choosing the quantity.',
    Handbooks:'Compare beginner, intermediate and advanced books. The selected book appears next to the recipient.',
    'Wish fragments':'Switch between fragment sizes and check the selected quantity.',
    'Insignias & agents':'Select an insignia or agent to see its full name and icon beside the amount field.',
    'Awakening stones':'Match each awakening stone to its specific costume before sending it.',
    'Karma stones':'Compare the regular, Dark and Dusk variants in a single list.',
    Verses:'Review the Verse of Truth quantity for a single recipient.',
    'Slabs & antler bits':'Look up “slab” to find all fragment sizes and the associated antler group.',
    Adamant:'Choose a general or elemental material. Check the variant and quantity in the inspector.',
    Gemstones:'Switch between Ruby, Aquamarine, Emerald and Topaz to compare each stone’s color and label.',
    Minerals:'Identify the selected mineral by its icon and name. Set a quantity and review the pending gift.',
    'Pearls & crystals':'Inspect the Pearl variants and Cursed God Crystal before sending a gift.',
    Characters:'Search by character or costume name. The inspector explains whether a duplicate has an exchange reward.',
    Weapons:'Preview the selected item and enter how many copies to send.',
    Companions:'Compare companion illustrations. Each gift carries one companion.',
    Memoirs:'Inspect the original artwork for each memoir and set the number of copies to deliver.',
    Debris:'Owned debris and copies already in the Gift Box cannot be added again. Choose another item or player.',
    Stamina:'Compare recovery item sizes and enter the number to send.',
    'Skip & explorer tickets':'Select a ticket, send it and open Show gifts to check the pending delivery.',
    Fish:'Compare the four size variants. Change the recipient while keeping the selected fish in view.'
  }
  start('gift','Gift')
  for (const [section,groups] of Object.entries(gifts)){
    for (const [group,items] of Object.entries(groups)){
      const single=singleGift.includes(group)
      const note=giftNotes[group]||'Compare '+section.toLowerCase()+' materials and choose the size and quantity to send.'
      sample(group,note,{tab:section,sub:group,chosen:0,count:single?1:section==='Collection'?2:items.length===1?3:10},section)
    }
  }
  sample('Find costumes','Search all six gift cards by item, group or character. “Costumes” also matches the Characters category.',{tab:'Collection',sub:'Characters',filter:'costumes',chosen:0},'Search')
  sample('Owned and pending','An owned item without an exchange reward stays unavailable. Choose another recipient to review their sample list.',{tab:'Collection',sub:'Debris',chosen:0,sent:[{name:'Vigor Fragment',player:'Player 01',count:1}]},'Delivery')
  sample('Gift Box','Check the recipient, quantity and status of each pending gift without changing your save.',{tab:'Currency',waiting:true},'Delivery')

  start('story','Story Jump')
  tab('Girl','Compare your current quest with a later destination. The review lists the skipped quests and their example rewards.')
  sample('Route 1','Inspect the Sun / Moon chapters in the first route’s order. A jump commits the sample player to that route.',{tab:'Sun / Moon',route:'Route 1',chapter:1})
  sample('Route 2','Switch perspectives to compare the second route. A previously chosen route locks the other path.',{tab:'Sun / Moon',route:'Route 2',chapter:2})
  tab('People / World','Check the final season and review the first-clear rewards for skipped quests.',{chapter:4})
  sample('Jump review','The last review separates first-clear rewards from the forward-only jump.',{tab:'Girl',chapter:3,quest:'Quest 2'},'',{open:'review-jump'})

  // Category order follows android_missions.py. The real game hides empty categories.
  const missions=catalog.missions
  start('missions','Missions')
  for(const [i,name] of Object.keys(missions).entries()){
    const notes=[
      'Compare open and completed missions. Complete shown affects only the filtered rows.',
      'Check milestones separately from the daily list. Reset shown returns visible missions to progress.',
      'Turn off Open now only to inspect closed events alongside live ones.',
      'Check the limited-time group before completing or resetting a batch.',
      'Hide completed tasks to focus on unfinished costume objectives.',
      'Review chapter and story objectives independently of the Story Jump editor.',
      'Compare ready-to-claim with claimed status before applying an edit.',
      'Review the daily pass tasks without selecting the regular daily group.',
      'Pass specials have their own count. All categories includes the other groups, even those outside this view.'
    ]
    sample(name,notes[i],{tab:name,open:i!==2,hide:i===4,as:i===6?'Claimed (no reward)':'Ready to claim'})
  }
  sample('Catalog','Explore the full counts for all nine categories. Select a row to inspect sample rewards or open the matching list.',{tab:'Daily',report:true,statGroup:'Event'})
  sample('All categories','Compare the number of missions affected across all categories with the number shown in the current group.',{tab:'Daily'},'',{open:'all-missions'})

  start('decks','Deck Builder','Inventory')
  const deckView=(section,label,note,state,id)=>sample(label,note,{tab:'Attack',...state},section,{id})
  const setup=(label,note,state,id)=>deckView('Build',label,note,{screen:'setup',...state},id)
  setup('Attack','Pick a player and choose whether to rank every maxed costume or use the sample collection. Compare the selected build against General best.',{},'build-attack')
  setup('Defense','Use the defense ranking for the same set of Arena controls. The two rankings have different orders.',{tab:'Defense'},'build-defense')
  setup('Subjugation','Select any of the five Cursed Gods and a difficulty. The loadout needs nine different characters in three phases.',{tab:'Subjugation'},'build-subjugation')
  setup('What I own','Set a limit on missing pieces. Zero restricts the selection to complete builds in the sample inventory.',{own:'What I own',allow:'2'},'build-owned')
  setup('Opponent','Review an example opponent and their lineup. This offline sample keeps the general win estimates.',{against:'Sol · 2,840 pts'},'build-opponent')
  const result=(label,note,state,id)=>deckView('Rankings',label,note,{screen:'results',...state},id)
  result('Attack','Browse 64 sampled ranks, sort by win rate, Force or missing pieces and inspect a member. The rates come from Bunker’s all-maxed simulation.',{},'rankings-arena')
  result('Defense','Compare the defense ranking with the attack ranking. Both percentages stay visible.',{tab:'Defense',index:6},'rankings-defense')
  result('Subjugation','Select any phase or build. Each example uses nine different characters. Damage is illustrative.',{tab:'Subjugation'},'rankings-subjugation')
  result('No matches','A conflicting selection leaves the controls available. Clear the constraints or change the source to recover.',{strategy:'mono',mustprovoke:true,min0:800000},'rankings-empty')
  const inspect=(label,note,state,id)=>deckView('Inspect',label,note,state,id)
  inspect('Loadout stats','Pick a member to compare six level-90 base stats with the 89-costume sample. Select equipment for its slot and name.',{screen:'detail',member:0},'rankings-loadout-stats')
  inspect('Why this build?','Inspect a member’s equipment, role, team effects and appearances in the first 1,000 ranks.',{screen:'why',member:0},'inspect-build')
  inspect('Compare','Hold one lineup in place and compare a second one. Rate changes are measured in percentage points.',{screen:'compare',compareTo:9},'compare-decks')
  inspect('Attack chart','Inspect the complete 300,000-entry attack distribution. Choose a five-point interval to see its exact count.',{screen:'distribution',bucket:10},'attack-chart')
  inspect('Defense chart','Compare the defense curve and counts against the attack chart. The left chart uses a logarithmic rank scale.',{screen:'distribution',tab:'Defense',bucket:11,index:6},'defense-chart')
  inspect('Phase 2','Review the second phase of this illustrative loadout. Select a portrait for base stats, then return to the three phases.',{screen:'results',tab:'Subjugation',phase:1},'phase-2')
  inspect('Phase 3','Review the final phase of the three-phase loadout and its contribution to overall damage.',{screen:'results',tab:'Subjugation',phase:2},'phase-3')
  for(const [i,label] of ['Strategy','Characters','Effects','Elements','Minimums'].entries()){
    const notes=[
      'Pick one strategy and compare the matching count before showing results.',
      'Mark costumes as required, excluded or unrestricted. Search the sample roster by name.',
      'Select one or more required effects to narrow the result list.',
      'Set the element for each position, then exclude elements from the entire deck.',
      'Adjust thresholds for agility, HP, attack and critical rate. Watch the number of matches change.'
    ]
    sample(label,notes[i],{tab:'Attack',screen:'filters',filterTab:label},'Filters')
  }
  deckView('Write to','Raise owned','Review which owned characters to raise and how many pieces would be added. All maxed starts with eligible characters checked.',{screen:'raises'},'raise-owned')
  deckView('Write to','Arena','Select the defense slot or one of 15 Arena destinations. Review each replacement and every empty slot to fill.',{screen:'write',dest:'Arena',writeArena0:true},'write-to-arena')
  deckView('Write to','Loadout','Choose among 15 Loadout positions. A combined review includes selections from both tabs.',{screen:'write',dest:'Loadout',writeArena0:true,writeLoadout1:true},'write-to-loadout')
  deckView('Write to','Subjugation','The three phases always replace Subjugation slots 101, 102 and 103 together.',{tab:'Subjugation',screen:'write'},'write-to-subjugation')

  start('items','Items')
  tab('Consumables','Compare current counts with the amount to grant. Set replaces the total and Grant adds to it.')
  tab('Materials','Choose material amounts individually. The Max all preview describes exclusions.',{index:2,'pickLarge Character Enhancement':true,'amountLarge Character Enhancement':40})
  tab('Gems','Free and paid gem balances stay separate. Check the resulting total before applying it.',{index:0,'amountFree gems':300})
  tab('Important items','Unique items already owned stay visible and unavailable for another grant.',{index:1})
  sample('Batch review','Check every chosen item and the quantity to be added before one batch operation.',{tab:'Consumables',pickMedal:true,'pickArena Coin':true,amountMedal:20,'amountArena Coin':10},'',{open:'grant-chosen'})

  const gearGroups=['Other 4-Star','3-Star','Dark Memory','Recollections of Dusk','Subjugation']
  for(const id of ['costumes','weapons']){
    const costume=id==='costumes'
    start(id,costume?'Costumes':'Weapons')
    tab('All',costume?'Scroll through all 258 costumes. Pick an outfit to see its max-level stats, change series or read its Archive entry.':'Compare owned and missing entries. The group filter works alongside the ownership tabs.',{},'Ownership')
    if(costume)sample('Compact','See more portraits at once. The preview and batch remain available as you scroll or narrow the list.',{tab:'All',dense:true},'Ownership')
    tab('Owned',costume?'Select an owned costume to review three karma slots.':'Compare the owned catalog with the available inventory capacity.',{},'Ownership')
    tab('Missing','Check missing entries and choose several for a single grant.',{index:1,[costume?'pickReborn Adventurer':'pickPhoenix Dagger']:true},'Ownership')
    for(const group of gearGroups.slice(0,costume?4:5))sample(group,'The group filter stays active as you switch between All, Owned and Missing.',{tab:'All',group},'Groups')
    sample('Stat growth','Drag the level slider to trace the actual HP, attack and defense curves. The endpoint comes from this entry’s rarity and limit breaks.',{tab:'All',stats:true,level:65},'Actions')
    sample('Collection',costume?'Browse the 40 name families across 258 costumes. Select a series to inspect its members and the share you own.':'Compare the five collection groups and see the share you own of each elemental affinity.',{tab:'All',summary:true},'Actions')
    if(costume){
      sample('Characters','Inspect each of the 33 playable characters with eligible costumes, then open a filtered collection.',{tab:'All',summary:true,lens:'Characters',focusShelf:'Gayle'},'Collections')
      sample('Bonuses','Each of the 21 bonus groups shows its members, quest scope and the five effect values in the game data.',{tab:'All',summary:true,lens:'Bonuses',focusShelf:'Gold · 305'},'Collections')
      sample('Grant groups','Browse the original four editor groups, then open an entry or check what is still missing.',{tab:'All',summary:true,lens:'Groups'},'Collections')
    }
    if(costume)sample('Karma slots','Keep or change each of the three slots independently and review the proposed changes.',{tab:'Owned',editing:true},'Actions')
    else sample('Batch review','Review capacity and the explicit Dark Memory choice before adding missing entries.',{tab:'All',dark:true},'Actions',{open:'grant-missing'})
  }

  const upgrades={
    Characters:[
      ['Exalt available characters',8,14,'Exalt the eligible characters in this profile.'],
      ['Fill Mythic Slab pages',6,14,'Fill the remaining panels on the selected player’s character pages.']
    ],
    Inventory:[
      ['Add missing companions',12,46,'Add only the companions missing from the collection.'],
      ['Add missing remnants',7,21,'Keep existing remnants and add the missing entries.'],
      ['Add missing debris',3,24,'Review how many debris entries the operation will add.']
    ],
    'Mass upgrades':[
      ['Upgrade all companions',17,34,'Bring remaining companions to their maximum level.'],
      ['Upgrade all costumes',37,68,'Inspect the number of owned costumes eligible for this upgrade.'],
      ['Upgrade all weapons',29,84,'Choose whether the bulk operation includes Dark Memory.'],
      ['Fill all karma slots',14,68,'Choose the effect for each of three slots before applying a bulk change.'],
      ['Skip Dark Memory cutscenes',5,12,'Preview the number of remaining scenes affected for this player.']
    ]
  }
  start('upgrades','Upgrades')
  for(const [section,rows] of Object.entries(upgrades))rows.forEach(([name,n,total,note],index)=>{
    const label=name.replace(/^(Add missing |Upgrade all )/,'').replace('Exalt available characters','Exalt').replace('Fill Mythic Slab pages','Mythic Slabs').replace('Fill all karma slots','Karma slots').replace('Skip Dark Memory cutscenes','Cutscenes')
    sample(label[0].toUpperCase()+label.slice(1),note,{tab:section,index},section)
  })

  start('memoirs','Memoirs')
  for(const [i,detail] of ['Start with ATK, HP or DEF as the primary stat.','The second piece also allows critical rate and critical damage.','The third piece adds agility to the available primary stats.'].entries()){
    const piece='Piece '+(i+1)
    sample(piece,detail+' Switch pieces to compare the four secondary slots.',{tab:'Build a set',piece},'Build a set')
  }
  sample('Unrestricted','Switch Game-legal only off to expose the flat secondary stats and unrestricted primary choices.',{tab:'Build a set',piece:'Piece 2',legal:false,'createDevotionfrees3':'HP flat','createDevotionfreen3':6500},'Build a set')
  sample('Roll limit','Try reducing Critical damage to 60 to fit all four slots within nine rolls.',{tab:'Build a set',piece:'Piece 1','createSolemnitylimitedn1':180},'Build a set')
  sample('Sets','Browse all 18 crafting series and 54 memoirs. Compare the two and three piece bonuses, then select a piece to open the builder.',{tab:'Sets'},'Collection')
  sample('Fix slots','Select an existing memoir to compare its primary stat and four editable slots.',{tab:'Fix slots'},'Collection')
  sample('Mass actions','Review how many memoirs are below level 15. Upgrading preserves their secondary stats.',{tab:'Mass actions'},'Collection')

  function get(route,id){
    return programs.find(p=>p.id===route)?.views.find(v=>v.id===id)
  }
  return {programs,get,gifts,singleGift,missions,gearGroups,upgrades,slug}
})()
