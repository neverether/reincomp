import assert from "node:assert/strict";
import {setTimeout as sleep} from "node:timers/promises";
import {WorkerPool, schedule} from "../worker-pool.mjs";
import {compileLibrary} from "../compile.mjs";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";

for (const [name, count, first] of [["unity",557,259],["il2cpp",4192,1146]]) {
  for (const workers of [1,2,3,8,12]) {
    const take = schedule(name, count, workers);
    assert.equal(take(0), first);
    const seen = new Set([first]);
    for (let i=1; i<count; ++i) {
      const n = take(i % workers);
      assert.ok(n >= 0 && n < count && !seen.has(n));
      seen.add(n);
    }
    assert.equal(seen.size, count);
    assert.ok(take(0) >= count);
  }
}

const pool = new WorkerPool({}, 4, "global", () => {});
try {
  let active = 0, large = 0, peak = 0, largePeak = 0;
  const jobs = Array.from({length:24}, (_, i) => pool.submit(i < 8, async () => {
    peak = Math.max(peak, ++active);
    if (i < 8) largePeak = Math.max(largePeak, ++large);
    await sleep(2);
    --active;
    if (i < 8) --large;
    return i;
  }));
  assert.deepEqual(await Promise.all(jobs), Array.from({length:24}, (_,i) => i));
  assert.equal(peak,4);
  assert.equal(largePeak,2);
  await assert.rejects(pool.submit(false, async () => { throw Error("job failure"); }), /job failure/);
  assert.equal(await pool.submit(false, async () => 42),42);
} finally {
  pool.close();
}
await assert.rejects(pool.submit(false, async () => 0), /stopped/);

// Scheduling changes only the start order, including a partial last group.
const scratch = fs.mkdtempSync(path.join(os.tmpdir(), "first-launch-order-"));
try {
  const heads = Array.from({length:260*128-1}, (_, i) => 4*(i+1));
  const cache = {
    revisions:new Map(),
    async get(key) {
      const start = Number(key.slice(-5))*128;
      return {targets:heads.slice(start,start+128).map(n => "defined " + n.toString(16)).join("\n")};
    },
  };
  const args = {name:"unity", heads, image:scratch, address:0, valid:() => true, semanticsDir:scratch,
    cache, workers:4, scratch};
  const plain = await compileLibrary(args), done = [];
  const parallel = await compileLibrary({...args, prioritize:true, progress:s=>done.push(s.index)});
  assert.equal(done[0],259);
  assert.deepEqual(parallel,plain);
} finally {
  fs.rmSync(scratch,{recursive:true,force:true});
}
console.log("First-launch scheduling, worker limits and link order passed");
