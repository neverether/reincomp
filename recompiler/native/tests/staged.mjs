import assert from "node:assert/strict";
import test from "node:test";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import {execFileSync} from "node:child_process";
import {inflateSync} from "node:zlib";
import {partition, cuts, backgroundOrder, runStartupJobs} from "../staged.mjs";
import {firstLaunchWorkers} from "../worker-pool.mjs";
import {bindings, directory, imports} from "../staged-coff.mjs";

const profile = JSON.parse(fs.readFileSync(new URL("../profile-global.json",import.meta.url)));
const tiers = inflateSync(Buffer.from(profile.tiers,"base64"));
const generation = "bbccddeeff112233";

test("an upfront install selects the full compiler even with a startup profile", t => {
  const temp = fs.mkdtempSync(path.join(os.tmpdir(), "first-launch-"));
  t.after(() => fs.rmSync(temp, {recursive:true, force:true}));
  const dir = path.join(temp, "game", "compiler", "native");
  fs.mkdirSync(dir, {recursive:true});
  for (const file of ["first-launch.mjs", "worker-pool.mjs", "profile-global.json"]) {
    fs.copyFileSync(new URL("../" + file, import.meta.url), path.join(dir, file));
  }
  // Exercise the real command-line driver without launching native tools.
  fs.writeFileSync(path.join(dir, "compile.mjs"),
    "export async function compileWindows({staged,background}) { console.log('selected',staged,background); }");
  const run = (...args) => execFileSync(process.execPath, [path.join(dir, "first-launch.mjs"), ...args],
    {encoding:"utf8", windowsHide:true, timeout:10000});
  assert.match(run(), /selected true false/);
  assert.match(run("--all"), /selected false false/);
});

test("the first actor above 30 FPS can read and set the physics step without a battle DLL",()=>{
  const heads = [0x84d70000,0x84d7edc4,0x84d7edf8,0x84d82000];
  const modules = partition([{name:"il2cpp",heads}],[0,4,6,6],[],profile);
  assert.ok(modules[0].entries.includes(heads[1]));
  assert.ok(modules[0].entries.includes(heads[2]));
  assert.equal(modules[0].entries.includes(heads[3]),false);
});

test("shutdown keeps whole jobs resident, with no duplicate slots or empty modules",()=>{
  const heads = Array.from({length:135},(_,i)=>0x82000000+4*i);
  const libraries = [{name:"il2cpp",heads}];
  const schedule = Uint8Array.from(heads,(_,i)=>i===0 ? 0 : i===1 ? 1 : i<132 ? 4 : 6);
  const before = partition(libraries,schedule,[]);
  const modules = partition(libraries,schedule,[],{shutdown:[heads[0],heads[1],heads[3],heads[3]]});
  assert.deepEqual(modules.map(m=>[m.id,m.tier]),[[0,0],[1,4],[2,6]]);
  assert.deepEqual(modules[1].entries,heads.slice(130,132));
  assert.deepEqual(modules[0].jobs,[...before[0].jobs,...before[1].jobs,before[2].jobs[0]]);
  const allJobs = list=>list.flatMap(m=>m.jobs).sort((a,b)=>a.index-b.index);
  assert.deepEqual(allJobs(modules),allJobs(before));
  for (const m of modules) {
    assert.deepEqual(m.entries,m.jobs.flatMap(j=>j.entries));
    assert.equal(m.size,m.jobs.reduce((sum,j)=>sum+j.size,0));
  }
  assert.equal(bindings(modules).size,heads.length+cuts.length);
  assert.equal(modules.flatMap(m=>m.entries).length,heads.length+cuts.length);
});

test("a restored save loads its title and field jobs without waiting for a battle",()=>{
  const heads = Array.from({length:9},(_,i)=>0x82000000+12000*i);
  const libraries = [{name:"il2cpp",heads}];
  const schedule = [0,1,4,4,5,6,6,6,6];
  const before = partition(libraries,schedule,[]);
  const modules = partition(libraries,schedule,[],{
    shutdown:[heads[2]],login:[heads[5]],savedTitle:[heads[2],heads[6]],
    savedCage:[heads[3],heads[5],heads[6],heads[7]],
  });
  assert.deepEqual(modules[0].entries,[heads[0],...cuts,heads[2],heads[5]]);
  const queue = backgroundOrder(modules);
  assert.deepEqual(queue.map(m=>m.entries),[
    [heads[1]],[heads[6]],[heads[3],heads[7]],[heads[4]],[heads[8]],
  ]);
  const allJobs = list=>list.flatMap(m=>m.jobs).sort((a,b)=>a.index-b.index);
  assert.deepEqual(allJobs(modules),allJobs(before));
  assert.equal(bindings(modules).size,heads.length+cuts.length);
});

test("only staged startup can use 13 workers and remains CPU and memory limited",()=>{
  const machine = {staged:true,background:false,threads:16,freeBytes:32 * 2 ** 30};
  assert.equal(firstLaunchWorkers(machine),13);
  assert.equal(firstLaunchWorkers({...machine,background:true}),12);
  assert.equal(firstLaunchWorkers({...machine,staged:false}),12);
  assert.equal(firstLaunchWorkers({...machine,threads:8}),7);
  assert.equal(firstLaunchWorkers({...machine,freeBytes:5.9 * 2 ** 30}),5);
  assert.equal(firstLaunchWorkers({...machine,threads:1,freeBytes:0}),1);
});

test("startup promotes expensive jobs and overlaps methods within the worker budget",async ()=>{
  const jobs = Array.from({length:100},(_,i)=>({entries:[i],size:10000-i}));
  jobs[12].size = 38000;
  jobs[73].entries[0] = 0x841e55f0;
  const initial = structuredClone(jobs);
  const starts = [];
  let active = 0, peak = 0;
  const run = async name=>{
    starts.push(name);
    peak = Math.max(peak,++active);
    await new Promise(resolve=>setImmediate(resolve));
    --active;
    return name;
  };
  const result = await runStartupJobs(jobs,13,j=>run(j.entries[0]),()=>run("methods"));
  assert.deepEqual(starts.slice(0,2),[12,0x841e55f0]);
  assert.equal(starts[76],"methods");
  assert.equal(result,"methods");
  assert.equal(starts.length,101);
  assert.equal(new Set(starts).size,101);
  assert.equal(peak,13);
  assert.equal(active,0);
  assert.deepEqual(jobs,initial);
});

test("a single lane compiles methods once and propagates failure before linking",async ()=>{
  const jobs = [{entries:[1],size:42}];
  let calls = 0;
  await assert.rejects(runStartupJobs(jobs,1,async()=>{++calls;},async()=>{
    ++calls;
    throw Error("Player method compilation failed");
  }),/Player method compilation failed/);
  assert.equal(calls,2);
});

test("extra transition modules precede cold work without changing binding indices",()=>{
  const modules = [{id:0,entries:[1]},{id:1,tier:1,entries:[2]},
    {id:2,tier:6,entries:[3]},{id:3,tier:6,entries:[4,0x82b4f768]}];
  bindings(modules);
  const before = structuredClone(modules);
  assert.deepEqual(backgroundOrder(modules).map(m=>m.id),[3,1,2]);
  assert.deepEqual(modules,before);
});

test("unseen battle branches rank by distinct targets, with a stable cold order",()=>{
  const modules = [[0],[1],[2,3],[4,5],[6,7],[8]].map((entries,id)=>({id,entries,tier:id < 2 ? 1 : 6}));
  const order = backgroundOrder(modules,new Set([6,7,4,5,8]));
  assert.deepEqual(order.map(m=>m.id),[1,3,4,5,2]);
});

test("saved-game title modules follow the prologue in first-use order, even after battle ranking",()=>{
  const modules = [[0],[1],[2],[3],[4,5,6],[0x8361e18c],[0x70fe4868],
    [7,0x83e52ff8],[0x8412d3ac],[0x82b4f768]].map((entries,id)=>({
    id,entries,tier:[0,1,4,5][id] ?? 6,
  }));
  const before = structuredClone(modules);
  for (const calls of [new Set(),new Set([4,5,6,0x70fe4868])]) {
    const order = backgroundOrder(modules,calls);
    assert.deepEqual(order.map(m=>m.id),[9,1,8,7,6,2,3,5,4]);
  }
  assert.deepEqual(modules,before);
});

test("the entire Global profile partitions exactly once at stock optimization levels",()=>{
  assert.equal(tiers.length,607729);
  const heads = (n,pc)=>Array.from({length:n},(_,i)=>pc+4*i);
  const unity = heads(71252,0x70000000);
  const il2cpp = heads(tiers.length-unity.length,0x80000000);
  const libraries = [{name:"unity",heads:unity},{name:"il2cpp",heads:il2cpp}];
  const wrapped = il2cpp.at(-1);
  const modules = partition(libraries,tiers,["--wrap=sub_"+wrapped.toString(16)]);
  const positions = bindings(modules);
  assert.equal(positions.size,tiers.length+cuts.length);
  assert.ok(modules[0].entries.includes(wrapped));
  const startup = new Set(modules[0].entries);
  for (const [i,tier] of tiers.entries()) {
    if (tier === 0 || tier === 2 || tier === 3) {
      assert.ok(startup.has(i < unity.length ? unity[i] : il2cpp[i-unity.length]));
    }
  }
  assert.deepEqual(modules.slice(0,5).map(m=>m.tier),[0,1,4,5,6]);
  assert.deepEqual(modules[0].entries.slice(-cuts.length),cuts);
  let total = 0;
  for (const m of modules) {
    assert.deepEqual(m.jobs.flatMap(j=>j.entries),m.entries);
    if (m.tier === 6) assert.ok(m.entries.length<=512);
    for (const job of m.jobs) {
      assert.ok(job.entries.length<=128);
      for (const pc of job.entries) {
        const o2 = job.lib.name==="unity" && [6,301,523].includes((pc-0x70000000)>>9);
        assert.equal(job.level,o2?"-O2":"-O1");
        ++total;
      }
    }
  }
  assert.equal(total,positions.size);
  assert.throws(()=>partition(libraries,tiers.subarray(0,100),[]),/Invalid profile/);
});

test("Windows slots preserve wrapped symbols and forward unresolved calls to their own thunk",()=>{
  const modules = [{id:0, entries:[0x70000000]}, {id:1, entries:[0x80000000,0x80000004]},
    {id:2, entries:[0x80000008]}];
  const positions = bindings(modules);
  const main = directory(generation,modules);
  assert.equal(main.readUInt16LE(0),0x8664);
  const data = main.readUInt32LE(80);
  assert.equal(main.readBigUInt64LE(data),BigInt("0x"+generation));
  const first = modules[1].first;
  assert.equal(main.readUInt32LE(data+12),first);
  assert.equal(main.readUInt32LE(102),first);
  assert.equal(main.readUInt32LE(114),first+1);
  assert.equal(main.readUInt32LE(108),16+16*first);
  const glue = imports(generation,modules[1],positions,new Set(positions.keys()));
  const header = glue.readUInt32LE(80);
  const end = header+glue.readUInt32LE(76);
  assert.equal(glue.readUInt32LE(header+12),first);
  assert.equal(glue.readUInt32LE(end-24),first-1);
  assert.equal(glue.readUInt32LE(end-8),first+2);
  assert.ok(glue.includes("__imp___bunker_exec_tls_offset"));
  assert.ok(!glue.includes("__imp___bunker_guest_poll_requested"));
  assert.throws(()=>imports(generation,modules[1],positions,[0x90000000]),/Unknown guest reference/);
});

test("large COFF sections carry a relocation overflow record",()=>{
  const entries = Array.from({length:70000},(_,i)=>0x80000000+4*i);
  const obj = directory(generation,[{id:0,entries:[]},{id:1,entries}]);
  for (const offset of [20,60]) {
    assert.equal(obj.readUInt16LE(offset+32),65535);
    assert.ok(obj.readUInt32LE(offset+36)&0x1000000);
    assert.ok(obj.readUInt32LE(obj.readUInt32LE(offset+24))>=70001);
  }
});
