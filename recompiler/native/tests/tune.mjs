// The second compile of the busiest shards, without LLVM: what
// block-profile.py measures reaches tune.cpp unchanged, only shards with
// measured code are compiled again, and only once.
//   node recompiler/native/tests/tune.mjs
import assert from "node:assert/strict";
import {execFileSync} from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import {ShardCache} from "../compile.mjs";
import {canTune, decodeProfile, summarize, tuneShards} from "../tune.mjs";

const native = path.resolve(import.meta.dirname, "..");
const scratch = fs.mkdtempSync(path.join(os.tmpdir(), "native-tune-"));
const file = name => path.join(scratch, name);
const python = process.platform === "win32" ? "python" : "python3";
try {
  // Two shards with three functions. The game's start is in the first
  // snapshot already, two scenes follow.
  const layout = {"il2cpp-00007":[["sub_80000040", 2], ["sub_80000100", 3]], "unity-00000":[["sub_70001000", 4]]};
  const snapshot = (name, counts) => {
    const index = Buffer.from(JSON.stringify({il2cpp_00007:0, unity_00000:40})), size = Buffer.alloc(8);
    size.writeBigUInt64LE(BigInt(index.length));
    fs.writeFileSync(file(name), Buffer.concat([size, index, Buffer.from(new BigUint64Array(counts.flat().map(BigInt)).buffer)]));
    return file(name);
  };
  fs.mkdirSync(file("blocks"));
  for (const [shard, functions] of Object.entries(layout))
    fs.writeFileSync(file("blocks/" + shard + ".blocks"), functions.map(f => f.join(" ") + "\n").join(""));
  fs.writeFileSync(file("game.apk"), "an apk");
  execFileSync(python, [path.join(native, "block-profile.py"), "make", file("blocks"), file("game.apk"), file("profile.json"),
    snapshot("menu-1", [[0, 0], [5, 0, 0], [0, 0, 0, 0]]), snapshot("menu-2", [[1000, 0], [5, 0, 0], [0, 0, 0, 0]]),
    snapshot("fight-1", [[1000, 0], [5, 0, 0], [0, 0, 0, 0]]), snapshot("fight-2", [[1000, 0], [5, 0, 0], [100, 4000, 0, 4000]])]);
  const profile = decodeProfile(JSON.parse(fs.readFileSync(file("profile.json"), "utf8")));
  assert.deepEqual([...profile.keys()], [0x70001000, 0x80000040, 0x80000100]);
  const [fight, menu, start] = [...profile.values()];
  // Each scene weighs the same however often its code ran, the start 2% of one. Counts are rounded to quarter powers of two.
  const near = (count, expected) => assert.ok(expected ? Math.abs(Math.log2(count / expected)) <= 0.13 : count === 0, count + " is not " + expected);
  [[menu, [1, 0]], [fight, [100 / 8100, 4000 / 8100, 0, 4000 / 8100]], [start, [0.02, 0, 0]]].forEach(([counts, shares]) => {
    assert.equal(counts.length, shares.length);
    counts.forEach((count, i) => near(count, shares[i] * 2 ** 34));
  });

  // The animation group's own version of a function counts, not the shard's, which never runs.
  fs.writeFileSync(file("blocks/animation.blocks"), "sub_80000100_spring 1\n");
  const animated = counts => {
    const index = Buffer.from(JSON.stringify({il2cpp_00007:0, unity_00000:40, animation:72})), size = Buffer.alloc(8);
    size.writeBigUInt64LE(BigInt(index.length));
    fs.writeFileSync(file("animated-" + counts), Buffer.concat([size, index, Buffer.from(new BigUint64Array([...Array(9).fill(0n), BigInt(counts)]).buffer)]));
    return file("animated-" + counts);
  };
  execFileSync(python, [path.join(native, "block-profile.py"), "make", file("blocks"), file("game.apk"), file("animated.json"), animated(1), animated(500)]);
  assert.deepEqual([...decodeProfile(JSON.parse(fs.readFileSync(file("animated.json"), "utf8")))].map(([pc, counts]) => [pc, counts.length]), [[0x80000100, 1]]);

  // LLVM's summary, and the functions that make up 99% of all runs.
  const small = summarize(new Map([[16, [600, 300, 0]], [32, [90, 5]], [48, [5]]]));
  assert.ok(small.text.startsWith("summary 1000 600 6 3\ncutoff 10000 600 1\n"));
  assert.ok(small.text.includes("\ncutoff 600000 600 1\ncutoff 700000 300 2\n"));
  assert.ok(small.text.endsWith("\ncutoff 999999 5 5\n"));
  assert.deepEqual([...small.hot], [16, 32]);

  // The profile in the repository.
  assert.ok(canTune({hasTuner:true}, "global") && !canTune({hasTuner:false}, "global"));
  const global = decodeProfile(JSON.parse(fs.readFileSync(path.join(native, "block-profile-global.json"), "utf8")));
  const busy = summarize(global).hot;
  assert.ok(global.size > 5000 && busy.size > 500 && busy.size < global.size / 2);

  // Four shards, of which two hold measured code.
  const [hot] = busy, [mild] = [...global.keys()].filter(pc => !busy.has(pc));
  const shards = [], cacheDir = file("cache");
  const cache = new ShardCache(cacheDir);
  for (const [i, pc] of [hot, 0x10, mild, 0x20].entries()) {
    const key = "unity-0000" + i;
    fs.writeFileSync(file("object"), "ordinary " + key);
    await cache.put(key, file("object"), "defined " + pc.toString(16) + "\nextern 70001000");
    shards.push({key, entries:[pc], image:"image", address:0x70000000, heads:"heads", orderSlots:i === 2});
  }
  let seen, fails, logged;
  const tools = {
    hasTuner:true,
    program:name => file(name),
    async lift(job, lifted) { seen.push("lift"); fs.writeFileSync(lifted, fs.readFileSync(job.entries)); },
    async poll(job, lifted, instrumented) {
      assert.ok(job.pollFlags.includes("--inline-stores") && "orderSlots" in job);
      fs.copyFileSync(lifted, instrumented);
    },
    async tune(args, work) {
      const options = Object.fromEntries(args.filter(a => a.startsWith("--")).map(a => a.slice(2).split("=")));
      const paths = args.filter(a => !a.startsWith("--"));
      if (options.solve) {
        // Every report is there, and in the second round every shard's returns too.
        const kinds = fs.readdirSync(paths[0]).map(name => path.extname(name)).filter(e => e !== ".bc");
        seen.push("solve " + kinds.length);
        fs.writeFileSync(options.solve, "program " + kinds.length);
        return "solved";
      }
      if (options.report || options.returns) {
        if (options.returns) assert.equal(fs.readFileSync(options.program, "utf8"), "program 4");
        assert.ok(options["no-return"]);
        fs.writeFileSync(options.report ?? options.returns, "f");
        return "";
      }
      if (fails) throw Error("no such block");
      assert.equal(fs.readFileSync(options.program, "utf8"), "program 8");
      const entry = fs.readFileSync(paths[0], "utf8").trim().replace(/^0x/, "");
      if (options.count) fs.writeFileSync(options.count, "sub_" + entry + " 1\n");
      else {
        const text = fs.readFileSync(options.profile, "utf8");
        assert.match(text, /^summary \d+ \d+ \d+ \d+\ncutoff 10000 /);
        const [, , isHot, size, ...counts] = text.match(new RegExp("^block sub_" + entry + " .*$", "m"))[0].split(" ");
        assert.equal(text.match(/^block/gm).length, 1);
        assert.equal(isHot, entry === hot.toString(16) ? "1" : "0");
        assert.deepEqual(counts.map(Number), global.get(parseInt(entry.replace("_spring", ""), 16)));
        assert.equal(Number(size), counts.length);
      }
      seen.push((options.count ? "count " : "tune ") + entry);
      fs.writeFileSync(paths[1], "tuned " + entry);
      return "Profile: 0 functions used, " + (entry === mild.toString(16) ? 2 : 0) + " no longer fit";
    },
  };
  const tune = options => {
    seen = [], logged = [];
    fs.mkdirSync(file("work"), {recursive:true});
    return tuneShards({tools, cache, shards, semanticsDir:scratch, workers:2, scratch:file("work"), region:"global", log:line => logged.push(line), ...options});
  };
  const read = async (from, key) => { const entry = await from.get(key); return entry && fs.readFileSync(entry.object, "utf8"); };
  fs.writeFileSync(file("tune"), "one tuner");
  const first = await tune();
  // Lifted once to learn about the program, then again where it is worth it.
  assert.deepEqual(seen.filter(s => s === "lift").length, 4 + 2);
  assert.deepEqual(seen.filter(s => s.startsWith("solve")), ["solve 4", "solve 8"]);
  assert.deepEqual(seen.filter(s => s.startsWith("tune")).sort(), [hot, mild].map(pc => "tune " + pc.toString(16)).sort());
  assert.equal(await read(first, "unity-00000"), "tuned " + hot.toString(16));
  assert.ok(!await first.get("unity-00001"));
  assert.equal(await read(cache, "unity-00000"), "ordinary unity-00000", "the first compile stays");
  assert.equal((await first.get("unity-00002")).targets, (await cache.get("unity-00002")).targets);
  assert.equal(logged.filter(line => line.startsWith("2 functions differ from the measured ones")).length, 1);
  // Nothing twice, and nothing old for another tuner.
  await tune();
  assert.deepEqual(seen, []);
  fs.writeFileSync(file("tune"), "another tuner");
  await tune();
  assert.equal(seen.length, 4 + 2 + 2 + 2);
  // The animation group is compiled separately, with its counts. The shards' versions of it never run and stay as they were.
  fs.writeFileSync(file("tune"), "one more tuner");
  const separate = await tune({animation:[mild, 0x30]});
  assert.ok(await separate.get("unity-00000") && !await separate.get("unity-00002"));
  assert.ok(separate.animation.flags.includes("--inline-stores"));
  const own = mild.toString(16) + "_spring";
  assert.equal(await (await separate.animation.compile(own)).text(), "tuned " + own);
  assert.equal(seen.at(-1), "tune " + own);
  // Counting takes every shard, and the group, and lists their counters.
  const counting = await tune({countBlocks:file("lists")});
  assert.equal(seen.filter(s => s.startsWith("count")).length, 4);
  assert.deepEqual(fs.readdirSync(file("lists")).sort(), shards.map(s => s.key + ".blocks"));
  assert.equal(fs.readFileSync(file("lists/unity-00001.blocks"), "utf8"), "sub_10 1\n");
  assert.equal(await read(counting, "unity-00001"), "tuned 10");
  await counting.animation.compile(own);
  assert.equal(fs.readFileSync(file("lists/animation.blocks"), "utf8"), "sub_" + own + " 1\n");
  assert.equal(await read(await tune(), "unity-00000"), "tuned " + hot.toString(16));
  // A failure names the shard and leaves nothing behind.
  fs.writeFileSync(file("tune"), "a broken tuner");
  fails = true;
  await assert.rejects(tune(), /^Error: Tuning unity-0000[02]: no such block$/);
  fails = false;
  await tune();
  assert.equal(seen.filter(s => s.startsWith("tune")).length, 2);
} finally {
  fs.rmSync(scratch, {recursive:true, force:true});
}
console.log("tuned shards: the measured ones, once");
