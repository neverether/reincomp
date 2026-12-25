// A second, faster compile of the shards the game spends its time in, for the
// release's native build. tune.cpp does the work and explains it. This file
// gives it what it needs: how the whole program uses the registers, and how
// often each block ran when the game was measured (block-profile.py).
//
// The shards of the first compile stay as they are and are linked wherever no
// tuned one replaces them, so the browser build, --check and a first launch
// are not affected.
import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import {inflateSync} from "node:zlib";
import {fileSHA256, POLL_FLAGS, ShardCache} from "./compile.mjs";

export const TUNE_POLL_FLAGS = [...POLL_FLAGS, "--inline-stores"];

// What the program summary cannot find out itself. Code after a call to the
// null-reference throws never runs, so it reads nothing. The register dump
// stores every register it finds; none of them has to be right for it.
const KNOWN = {
  global:{noReturn:[0x825c6fd4, 0x825c7110], unread:[0x7041b640]},
};

const sha256 = text => crypto.createHash("sha256").update(text).digest("hex");
const hex = pc => pc.toString(16);
const profileFile = region => path.join(import.meta.dirname, "block-profile-" + region + ".json");

export function canTune(tools, region, countBlocks) {
  return tools.hasTuner && region in KNOWN && (!!countBlocks || fs.existsSync(profileFile(region)));
}

async function each(items, workers, task) {
  let next = 0, failed = false;
  await Promise.all(Array.from({length:Math.min(workers, items.length)}, async () => {
    while (!failed && next < items.length) {
      try {
        await task(items[next++]);
      } catch (error) {
        failed = true;
        throw error;
      }
    }
  }));
}

// The profile: for each function its address, how many blocks it has once
// critical edges are split, and each block's count in quarter powers of two
// (0: never ran). LLVM needs their proportions, not their last digits.
export function decodeProfile({functions, counts}) {
  const words = inflateSync(Buffer.from(functions, "base64")), codes = inflateSync(Buffer.from(counts, "base64"));
  const result = new Map();
  let pc = 0, at = 0, block = 0;
  const number = () => {
    let value = 0, scale = 1;
    for (;; scale *= 128) {
      const byte = words[at++];
      value += (byte & 127) * scale;
      if (byte < 128) return value;
    }
  };
  while (at < words.length) {
    pc += number() * 4;
    const size = number();
    if (block + size > codes.length) throw Error("Invalid block profile");
    result.set(pc, Array.from(codes.subarray(block, block += size), code => code ? Math.round(2 ** ((code - 1) / 4)) : 0));
  }
  if (block !== codes.length) throw Error("Invalid block profile");
  return result;
}

// LLVM's profile summary: how few of the most frequent blocks make up each
// share of all runs. And the functions that make up nearly all of them, which
// go side by side into one section.
const SHARES = [10000, 100000, 200000, 300000, 400000, 500000, 600000, 700000, 800000, 900000, 950000, 990000, 999000, 999900, 999990, 999999];
const HOT_SHARE = 0.993;

export function summarize(profile) {
  const counts = [...profile.values()].flat().sort((a, b) => b - a);
  const total = counts.reduce((sum, count) => sum + count, 0);
  const lines = ["summary " + [total, counts[0], counts.length, profile.size].join(" ")];
  let sum = 0, used = 0;
  for (const share of SHARES) {
    while (used < counts.length && sum < total * (share / 1e6)) sum += counts[used++];
    lines.push("cutoff " + [share, counts[Math.max(used, 1) - 1], used].join(" "));
  }
  const runs = [...profile].map(([pc, blocks]) => ({pc, runs:blocks.reduce((a, b) => a + b, 0)})).sort((a, b) => b.runs - a.runs || a.pc - b.pc);
  const hot = new Set();
  for (let reached = 0, i = 0; i < runs.length && reached < total * HOT_SHARE; reached += runs[i++].runs) hot.add(runs[i].pc);
  return {text:lines.join("\n") + "\n", hot};
}

// Runs `task` with a folder of the shard's own and the arguments NativeTools.lift and poll take.
async function withShard(shard, semanticsDir, scratch, task) {
  const work = await fs.promises.mkdtemp(path.join(scratch, shard.key + "-"));
  try {
    const entries = path.join(work, "entries");
    await fs.promises.writeFile(entries, shard.entries.map(n => "0x" + hex(n) + "\n").join(""));
    return await task({image:shard.image, address:shard.address, heads:shard.heads, orderSlots:shard.orderSlots,
      entries, semanticsDir, pollFlags:TUNE_POLL_FLAGS, work});
  } catch (error) {
    throw new Error("Tuning " + shard.key + ": " + error.message, {cause:error});
  } finally {
    await fs.promises.rm(work, {recursive:true, force:true});
  }
}

// The register use of the whole program, from two rounds over every shard:
// what each function reads at its start, and with that, what callers read
// after a call. Made once for each cache generation and kept in its folder.
async function programSummary({tools, cache, shards, semanticsDir, workers, scratch, region, log}) {
  const noReturn = KNOWN[region].noReturn.map(pc => "--no-return=" + hex(pc));
  const unread = KNOWN[region].unread.map(pc => "--unread=" + hex(pc));
  const name = sha256([await fileSHA256(tools.program("tune")), ...TUNE_POLL_FLAGS, ...noReturn, ...unread].join("\n"));
  const file = path.join(cache.dir, "program-" + name);
  if (fs.existsSync(file)) return file;
  const work = path.join(scratch, "program");
  await fs.promises.mkdir(work, {recursive:true});
  const first = path.join(scratch, "program-entries"), second = path.join(scratch, "program-returns");
  log("Reading how the whole game uses the registers…");
  let done = 0;
  const step = () => { if (++done % 500 === 0 || done === shards.length) log("registers · " + done + " / " + shards.length); };
  await each(shards, workers, shard => withShard(shard, semanticsDir, scratch, async job => {
    const lifted = path.join(work, shard.key + ".bc"), instrumented = path.join(job.work, "instrumented.ll");
    await tools.lift(job, lifted);
    await tools.poll(job, lifted, instrumented);
    await tools.tune(["--report=" + path.join(work, shard.key + ".report"), ...noReturn, instrumented], job.work);
    step();
  }));
  log(await tools.tune(["--solve=" + first, ...unread, work], work));
  await each(shards, workers, shard => withShard(shard, semanticsDir, scratch, async job => {
    const lifted = path.join(work, shard.key + ".bc"), instrumented = path.join(job.work, "instrumented.ll");
    await tools.poll(job, lifted, instrumented);
    await tools.tune(["--returns=" + path.join(work, shard.key + ".returns"), "--program=" + first, ...noReturn, instrumented], job.work);
    await fs.promises.rm(lifted);
  }));
  log(await tools.tune(["--solve=" + second, ...unread, work], work));
  await fs.promises.copyFile(second, file + ".partial");
  await fs.promises.rename(file + ".partial", file);
  await fs.promises.rm(work, {recursive:true});
  return file;
}

// Compiles the shards that hold a function of the profile. Returns their
// cache: get(key) finds nothing for a shard that was not tuned. The cache also
// carries `animation`, which does the same for the animation group:
// player-methods.mjs compiles those functions separately, and the shards' own
// versions of them never run. With countBlocks, a folder, everything counts
// how often its blocks run instead, and the folder gets a list of each
// object's counters for block-profile.py.
export async function tuneShards({tools, cache, shards, animation = [], semanticsDir, workers, scratch, region, log, countBlocks}) {
  const program = await programSummary({tools, cache, shards, semanticsDir, workers, scratch, region, log});
  const profile = countBlocks ? null : decodeProfile(JSON.parse(await fs.promises.readFile(profileFile(region), "utf8")));
  const summary = profile && summarize(profile);
  const parts = [await fileSHA256(tools.program("tune")), await fileSHA256(program), ...TUNE_POLL_FLAGS,
    profile ? await fileSHA256(profileFile(region)) + "\n" + summary.text + summary.hot.size : "counting blocks"];
  const tuned = new ShardCache(path.join(cache.dir, (countBlocks ? "counting-" : "tuned-") + sha256(parts.join("\n"))));
  tuned.revisions = cache.revisions;
  const counts = (functions, suffix = "") => summary.text + functions.map(pc => {
    const blocks = profile.get(pc);
    return ["block", "sub_" + hex(pc) + suffix, summary.hot.has(pc) ? 1 : 0, blocks.length, ...blocks].join(" ") + "\n";
  }).join("");
  const separate = new Set(animation), chosen = [];
  for (const shard of shards) {
    const {targets} = await cache.get(shard.key);
    const measured = profile && [...targets.matchAll(/^defined ([a-f0-9]+)$/gm)].map(m => parseInt(m[1], 16)).filter(pc => profile.has(pc) && !separate.has(pc));
    if (countBlocks || measured.length) chosen.push({shard, targets, measured});
  }
  log((countBlocks ? "Adding block counters to " : "Tuning ") + chosen.length + " shards for speed…");
  let done = 0, changed = 0;
  // Returns how many functions are no longer the measured ones.
  const compile = async (options, input, output, work) =>
    Number(/(\d+) no longer fit/.exec(await tools.tune(["--program=" + program, options, input, output], work))?.[1] ?? 0);
  const warn = functions => functions && log(functions + " functions differ from the measured ones and were compiled without counts: see block-profile.py");
  await each(chosen, workers, async ({shard, targets, measured}) => {
    if (!await tuned.get(shard.key, true)) await withShard(shard, semanticsDir, scratch, async job => {
      const lifted = path.join(job.work, "lifted.bc"), instrumented = path.join(job.work, "instrumented.ll");
      const object = path.join(job.work, "shard.o"), measurements = path.join(job.work, "profile");
      await tools.lift(job, lifted);
      await tools.poll(job, lifted, instrumented);
      if (profile) await fs.promises.writeFile(measurements, counts(measured));
      changed += await compile(profile ? "--profile=" + measurements : "--count=" + path.join(tuned.dir, shard.key + ".blocks"), instrumented, object, job.work);
      await tuned.put(shard.key, object, targets);
    });
    if (++done % 100 === 0 || done === chosen.length) log("tuned · " + done + " / " + chosen.length);
  });
  log((countBlocks ? "Counting" : "Tuned") + " shards: " + tuned.reused + " reused, " + tuned.compiled + " compiled");
  warn(changed);
  if (countBlocks) {
    await fs.promises.mkdir(countBlocks, {recursive:true});
    for (const {shard} of chosen) await fs.promises.copyFile(path.join(tuned.dir, shard.key + ".blocks"), path.join(countBlocks, shard.key + ".blocks"));
  }
  tuned.animation = {flags:TUNE_POLL_FLAGS, async compile(ir) {
    const work = await fs.promises.mkdtemp(path.join(scratch, "animation-"));
    try {
      const instrumented = path.join(work, "group.ll"), object = path.join(work, "group.o"), measurements = path.join(work, "profile");
      await fs.promises.writeFile(instrumented, ir);
      if (profile) await fs.promises.writeFile(measurements, counts(animation.filter(pc => profile.has(pc)), "_spring"));
      warn(await compile(profile ? "--profile=" + measurements : "--count=" + path.join(countBlocks, "animation.blocks"), instrumented, object, work));
      return new Blob([await fs.promises.readFile(object)]);
    } finally {
      await fs.promises.rm(work, {recursive:true, force:true});
    }
  }};
  return tuned;
}
