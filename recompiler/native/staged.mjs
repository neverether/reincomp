// Global 3.7.1 offline Windows compiler. The trace controls scheduling only.
// Every original entry has an owner, including paths absent from the profile.
import fs from "node:fs";
import path from "node:path";
import os from "node:os";
import {createHash} from "node:crypto";
import {inflateSync} from "node:zlib";
import {setTimeout as sleep} from "node:timers/promises";
import {kitFile, readNumbers, fileSHA256, POLL_FLAGS} from "./compile.mjs";
import {unityVectorTrace} from "./tools.mjs";
import {bindings, directory, imports} from "./staged-coff.mjs";

// This initializer repeats 607 independent store sequences. Cut after
// complete stores, never within a conditional or across a live call frame.
// The original image, heads and optimization levels are pinned by the profile.
export const cuts = Array.from({length:33}, (_,i)=>0x826ac718+0xc60*i);
const special = new Set([unityVectorTrace,0x825b208c,0x826abb34,...cuts]);

export function partition(libraries, tiers, args, profile = {}) {
  const required = new Set(args.filter(a=>a.startsWith("--wrap=sub_")).map(a=>parseInt(a.slice(11),16)));
  const modules = [], buckets = Array.from({length:7},()=>[]);
  let cursor = 0;
  for (const lib of libraries) {
    const {name,heads} = lib;
    for (let i=0; i<heads.length; ++i) {
      const pc = heads[i], tier = tiers[cursor++];
      if (!Number.isInteger(tier) || tier > 6 || (i && pc <= heads[i-1])) throw Error("Invalid profile");
      const level = name === "unity" && [6,301,523].includes(i>>7) ? "-O2" : "-O1";
      const size = Math.min(65536,(heads[i+1] ?? pc+64)-pc);
      // Different thread scheduling on a second clean save pulled Cage and
      // Chapter 1 callbacks into login. Keep those groups resident. Tier 1
      // (opening movie and prologue) can be built during the splash screens.
      const early = tier === 2 || tier === 3 || special.has(pc) || required.has(pc);
      buckets[early ? 0 : tier].push({pc,lib,level,size});
    }
    if (name === "il2cpp") {
      for (const pc of cuts) buckets[0].push({pc,lib,level:"-O1",size:0xc60});
    }
  }
  if (cursor !== tiers.length) throw Error("Mismatched profile length");
  let index = 10000;
  for (const [tier,rows] of buckets.entries()) {
    let m, job;
    for (const {pc,lib,level,size} of rows) {
      // Small cold modules bound the wait on an unobserved route. Keep hot
      // code together to preserve the optimizer's direct calls within a DLL.
      if (!m || (tier === 6 && (m.entries.length >= 512 || m.size+size > 56000))) {
        m = {id:modules.length,tier,entries:[],jobs:[],size:0};
        modules.push(m);
        job = null;
      }
      if (!job || job.lib !== lib || job.level !== level || job.entries.length >= 128 ||
          job.size+size > 11000 || special.has(pc) || special.has(job.entries[0])) {
        job = {index:index++,lib,level,tier,entries:[],size:0};
        m.jobs.push(job);
      }
      m.entries.push(pc);
      m.size += size;
      job.entries.push(pc);
      job.size += size;
    }
  }
  const {shutdown = [], login = [], savedTitle = [], savedCage = []} = profile;
  if (!shutdown.length && !login.length && !savedTitle.length && !savedCage.length) return modules;

  // Unity can run finalizers for code the player has never visited. Move
  // complete optimization units after partitioning, so closing the game
  // needs neither a whole battle DLL nor a second copy of any function.
  // A restored save can also skip all the background compilation time
  // normally spent in the prologue. Group the jobs touched by each load
  // into one request, still deferred and at the normal background budget.
  const resident = new Set([...shutdown,...login]);
  const title = new Set(savedTitle), cage = new Set(savedCage);
  const resume = {tier:1,entries:[],jobs:[],size:0};
  const field = {tier:1,entries:[],jobs:[],size:0};
  for (const m of modules.slice(1)) {
    const remaining = [];
    for (const job of m.jobs) {
      let target;
      if (job.entries.some(pc=>resident.has(pc))) target = modules[0];
      else if (job.entries.some(pc=>title.has(pc))) target = resume;
      else if (job.entries.some(pc=>cage.has(pc))) target = field;
      else { remaining.push(job); continue; }
      target.jobs.push(job);
      target.entries.push(...job.entries);
      target.size += job.size;
      m.size -= job.size;
    }
    if (remaining.length !== m.jobs.length) {
      // Priority anchors can move to an earlier DLL. Keep their old
      // neighbours scheduled in the same order for alternate branches.
      m.hints = m.entries;
      m.jobs = remaining;
      m.entries = remaining.flatMap(job=>job.entries);
    }
  }
  const active = [...modules,resume,field].filter(m=>m.entries.length);
  active.forEach((m,id)=>{m.id=id;});
  return active;
}

async function compile(job, ctx, external) {
  const {pool,cache,generation,scratch,background} = ctx;
  const {entries,lib,level,index} = job;
  const key = "stage-"+generation+"-"+index;
  let result = await cache.get(key,true);
  if (!result) {
    const work = await fs.promises.mkdtemp(path.join(scratch,"job-"));
    try {
      const list = path.join(work,"entries");
      await fs.promises.writeFile(list,entries.map(pc=>"0x"+pc.toString(16)+"\n").join(""));
      const shard = await pool.shard({name:lib.name,index,work,image:lib.image,address:lib.address,
        heads:lib.boundaries,semanticsDir:ctx.kit,entries:list,pollFlags:POLL_FLAGS,
        orderSlots:entries[0] === unityVectorTrace,optimization:level+(background ? "-dll" : "")});
      result = await cache.put(key,shard.object,shard.targets);
    } finally {
      await fs.promises.rm(work,{recursive:true,force:true});
    }
  }
  const own = new Set();
  for (const line of result.targets.trim().split(/\r?\n/)) {
    const match = /^(defined|extern) ([a-f0-9]+)$/.exec(line);
    if (!match) throw Error("Invalid trace index for "+key);
    (match[1] === "defined" ? own : external).add(parseInt(match[2],16));
  }
  if (own.size !== entries.length || entries.some(pc=>!own.has(pc))) throw Error("Incorrect entries for "+key);
  return key;
}

// These four Global jobs took much longer than their guest byte counts
// predicted. Rank them alongside the large jobs without changing their inputs.
const costlyStartup = new Set([0x841e55f0,0x831b4ae8,0x828c1ef4,0x828a3b4c]);
const startupCost = job => costlyStartup.has(job.entries[0]) ? 21500 : job.size;

export async function runStartupJobs(jobs,workers,compileJob,prepareMethods) {
  const ordered = [...jobs].sort((a,b)=>startupCost(b)-startupCost(a) || b.size-a.size);
  const tasks = ordered.map(job=>()=>compileJob(job));
  // Overlap player methods with the last quarter of startup. Use one of
  // the existing lanes so this work stays inside the CPU and memory budget.
  let methods, cursor = 0;
  tasks.splice(Math.ceil(jobs.length * 0.76),0,async ()=>{
    methods = await prepareMethods();
  });
  async function lane() {
    while (cursor < tasks.length) await tasks[cursor++]();
  }
  await Promise.all(Array.from({length:Math.min(workers,tasks.length)},lane));
  return methods;
}

async function build(m,ctx,limit) {
  const {background,progress,log,pool,scratch,generation,positions,cache,folder} = ctx;
  const external = new Set(), keys = [];
  if (!background) {
    let done = 0;
    const methods = await runStartupJobs(m.jobs,pool.workers,async job=>{
      keys.push(await compile(job,ctx,external));
      progress({name:"startup",completed:++done,count:m.jobs.length});
    },ctx.prepareMethods);
    const file = path.join(scratch,"directory.o");
    await fs.promises.writeFile(file,directory(generation,ctx.modules));
    return {keys:keys.sort(),glue:[file,ctx.loader],methods};
  }
  const jobs = [...m.jobs].sort((a,b)=>b.size-a.size);
  let cursor=0;
  async function lane(id) {
    while (cursor < jobs.length) {
      if (id && id >= limit()) await sleep(300);
      if (cursor >= jobs.length) break;
      if (id && id >= limit()) continue;
      const job = jobs[cursor++];
      keys.push(await compile(job,ctx,external));
    }
  }
  await Promise.all(Array.from({length:Math.min(limit(),jobs.length)},(_,i)=>lane(i)));
  keys.sort();
  const temp = await fs.promises.mkdtemp(path.join(scratch,"module-"));
  try {
    const glue = path.join(temp,"imports.o"), def = path.join(temp,"module.def");
    await fs.promises.writeFile(glue,imports(generation,m,positions,external));
    await fs.promises.writeFile(def,"EXPORTS\nstaged_module DATA\n");
    const dll = path.join(temp,m.id+".dll");
    const objects = await Promise.all(keys.map(async key=>(await cache.get(key)).object));
    await pool.tools.link({},["-m","i386pep","--shared","--no-insert-timestamp","--exclude-all-symbols",
      "--disable-auto-import","--disable-runtime-pseudo-reloc","--strip-all","-e","0",def,glue,...objects],dll);
    await fs.promises.rename(dll,path.join(folder,m.id+".dll"));
    await fs.promises.rm(path.join(folder,m.id+".need"),{force:true});
    log(new Date().toISOString(),"Ready module",m.id,"tier",m.tier,"entries",m.entries.length);
  } finally {
    await fs.promises.rm(temp,{recursive:true,force:true});
  }
}

// A second clean save exercised additional calls during the chapter change
// and when preparing and finishing the first battle.
// Identify the observed cold groups by a member address rather than by the
// generated DLL number. The first can also run during the splash screens.
const beforeTitle = 0x82b4f768;
// First launch with a save, in first-use order. Include modules that were
// already cached on the sampled machine, even if they never had to wait.
// The splash and the three profiled story modules have their own priorities.
const relaunch = new Map([
  0x8412d3ac,0x83e52ff8,0x83e8743c,0x845461bc,0x84555f8c,0x842014f8,
  0x8413da74,0x846863e8,0x849a8118,0x8536d11c,0x8255d82c,0x8257dd60,
  0x70fe4868,0x8258fea0,0x8256b50c,0x8457bf50,0x83c16ef4,0x83e994dc,
  0x844a58e8,0x84767294,0x847864bc,0x823c6c0c,0x84e1c5f8,0x84cdf720,
  0x83f366b4,0x8473b64c,0x843e36f0,0x837cda70,0x825b5d04,
].map((pc,index)=>[pc,index]));
const ahead = new Set([beforeTitle,...relaunch.keys(),0x8361e18c,0x831ee128,0x84d46b5c,0x84852e14,
  0x83a572c0,0x842203f8,0x850ff574,0x824fe208,0x827969c0,0x833b8b9c,
  // Longer first wave, including a different damage and skill sequence.
  0x83b03c60,0x832cb59c,0x8335e400,0x82c80468,0x83866b14,
  0x83222bec,0x835df224,0x82c9bf10,0x829d0f58,0x83806264,0x83150208,0x83330b40,
  // Post-quest field initialization and closing from the field or prologue.
  0x82788470,0x834d4778,0x8345bd10,0x8288018c,0x8280f40c,0x829e1a3c,0x82fcf758,
  0x82b082b0,0x8359dffc,0x82cb016c,0x838b220c,0x8273d340,0x82852ddc,0x82a72338,
  0x83e1ad20,0x840f3e18,0x84106044,0x828b9b60,
  0x831dd3d8,0x828172cc,0x831e5988,0x83094524,
  0x8309a8b4,0x82b61d20,0x8346b240,0x8278b3b0,0x83373cd4]);

export function backgroundOrder(modules, battleCalls = new Set()) {
  const title = [], prologue = [], resume = [], early = [], other = [], scores = new Map();
  for (const m of modules.slice(1)) {
    const hints = m.hints ?? m.entries;
    if (m.entries.includes(beforeTitle)) title.push(m);
    else if (m.tier === 1) prologue.push(m);
    else if (m.tier < 6 || hints.some(pc=>ahead.has(pc))) {
      const anchor = hints.find(pc=>relaunch.has(pc));
      if (anchor === undefined) early.push(m);
      else {
        scores.set(m,relaunch.get(anchor));
        resume.push(m);
      }
    } else {
      // Fight duration and skill order vary. Rank whole modules by distinct
      // potential targets of the actual compiled battle code, including
      // branches that no recorded playthrough entered.
      let score = 0;
      for (const pc of m.entries) if (battleCalls.has(pc)) ++score;
      scores.set(m,score);
      other.push(m);
    }
  }
  resume.sort((a,b)=>scores.get(a)-scores.get(b));
  other.sort((a,b)=>scores.get(b)-scores.get(a));
  return title.concat(prologue,resume,early,other);
}

async function battleTargets(ctx) {
  const targets = new Set();
  for (const m of ctx.modules) {
    for (const job of m.jobs) {
      // Keep call hints from battle jobs that are now resident for shutdown.
      if (job.tier !== 4) continue;
      const shard = await ctx.cache.get("stage-"+ctx.generation+"-"+job.index);
      // The cache may have been cleared between sessions. A missing
      // scheduling hint doesn't affect the already installed DLL.
      if (shard) for (const match of shard.targets.matchAll(/^extern ([a-f0-9]+)$/gm))
        targets.add(parseInt(match[1],16));
    }
  }
  return targets;
}

async function backgroundBuild(ctx) {
  const {modules,folder,pool,log} = ctx;
  pool.background = true;
  const missing = new Map(backgroundOrder(modules).filter(m=>!fs.existsSync(path.join(folder,m.id+".dll"))).map(m=>[m.id,m]));
  log("Remaining modules",missing.size);
  const max = Math.max(1,Math.min(pool.workers,Math.floor(os.availableParallelism()/4)));
  // Back off under memory or CPU pressure. Already-running LLVM jobs keep
  // idle priority. Re-evaluate the budget before handing out each new job.
  let budget = max, previous;
  function adjust() {
    let idle = 0, total = 0;
    for (const {times} of os.cpus()) {
      idle += times.idle;
      total += Object.values(times).reduce((s,n)=>s+n,0);
    }
    if (previous && total > previous.total) {
      const spare = (idle-previous.idle)/(total-previous.total);
      if (spare < 0.2) budget = Math.max(1,budget-1);
      else if (spare > 0.4) budget = Math.min(max,budget+1);
    }
    previous = {idle,total};
  }
  adjust();
  const monitor = setInterval(adjust,1000);
  // Reserve capacity for a call from a different route, even during a long
  // unrelated lift. Do not wait for all the profile jobs to finish first.
  let urgent, failure, polling = false, ranked = false;
  async function requests() {
    if (polling || urgent || failure) return;
    polling = true;
    try {
      for (const file of await fs.promises.readdir(folder)) {
        if (!/^\d+\.need$/.test(file)) continue;
        const m = missing.get(parseInt(file));
        if (!m) continue;
        missing.delete(m.id);
        log("Requested module",m.id);
        urgent = build(m,ctx,()=>max).catch(e=>{failure=e;}).finally(()=>{urgent=null;});
        break;
      }
    } catch(e) { failure=e; }
    finally { polling=false; }
  }
  const timer = setInterval(requests,150);
  try {
    while (missing.size || urgent) {
      if (failure) throw failure;
      if (urgent) { await urgent; continue; }
      const m = missing.values().next().value;
      if (!ranked && m.tier === 6 && !(m.hints ?? m.entries).some(pc=>ahead.has(pc))) {
        const calls = await battleTargets(ctx);
        const pending = backgroundOrder(modules,calls).filter(item=>missing.has(item.id));
        missing.clear();
        for (const item of pending) missing.set(item.id,item);
        log("Prioritized potential battle calls",calls.size);
        ranked = true;
        continue;
      }
      missing.delete(m.id);
      const limit = ()=>os.freemem() < 2**31 || urgent ? 1 : m.tier < 6 ? budget : Math.min(budget,2);
      await build(m,ctx,limit);
      if (m.tier === 6) await sleep(100);
    }
    if (failure) throw failure;
  } finally {
    clearInterval(timer);
    clearInterval(monitor);
  }
}

export async function buildModules(ctx) {
  const {plan,kit,recipe,k,read,kitFiles,cache,scratch,background,pool,log,output} = ctx;
  const loader = path.join(pool.tools.dir,"staged-loader.o");
  const profileFile = path.join(import.meta.dirname,"profile-global.json");
  const profile = JSON.parse(await fs.promises.readFile(profileFile));
  if (profile.apk !== plan.apkSHA256) throw Error("Incompatible startup profile");
  const hash = createHash("sha256").update(path.basename(cache.dir)).update(JSON.stringify(recipe));
  for (const file of [loader,profileFile,import.meta.filename,path.join(import.meta.dirname,"staged-coff.mjs")])
    hash.update(await fileSHA256(file));
  const generation = hash.digest("hex").slice(0,16);
  const folder = path.join(path.dirname(output),"compiled-"+generation);
  if (background) {
    await fs.promises.mkdir(folder,{recursive:true});
    if (!fs.lstatSync(folder).isDirectory()) throw Error("Invalid module folder");
    await fs.promises.rm(path.join(folder,"failed"),{force:true});
  }
  try {
    const libraries = [];
    for (const lib of plan.libraries) {
      const {name} = lib;
      const {image,address,valid} = await k.prepareLibrary(await k.patchedMember(read,lib),lib.bias,plan.patches);
      const file = path.join(scratch,name+".image"), boundaries = file+".u32";
      const heads = await readNumbers((await kitFile(kit,lib.heads,profile.heads[name])).path);
      if (kitFiles[lib.heads] !== profile.heads[name] || !heads.every(valid)) throw Error("Invalid startup boundaries");
      const all = name === "il2cpp" ? [...heads,...cuts].sort((a,b)=>a-b) : heads;
      await fs.promises.writeFile(file,Buffer.from(await image.arrayBuffer()));
      await fs.promises.writeFile(boundaries,Buffer.from(Uint32Array.from(all).buffer));
      libraries.push({name,heads,image:file,address,boundaries});
    }
    const modules = partition(libraries,inflateSync(Buffer.from(profile.tiers,"base64")),recipe.arguments,profile);
    const positions = bindings(modules);
    if (positions.size !== 607729+cuts.length) throw Error("Incorrect startup directory");
    log("Local modules",generation,modules.length,"startup entries",modules[0].entries.length);
    Object.assign(ctx,{generation,modules,positions,folder,loader});
    if (!background) return await build(modules[0],ctx,()=>pool.workers);
    await backgroundBuild(ctx);
    await fs.promises.rm(scratch,{recursive:true,force:true});
  } catch(e) {
    if (background) await fs.promises.writeFile(path.join(folder,"failed"),String(e));
    throw e;
  }
}
