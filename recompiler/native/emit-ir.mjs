// Emit every game shard as instrumented LLVM IR instead of x86-64 objects, for
// a host the kit's own code generator does not target (ARM64EC: the game code
// native on Windows on ARM beside the x64 Unity player).
//
//   node recompiler/native/emit-ir.mjs KIT APK TOOLS OUT JOBS
//
// The shard plan is compile.mjs's: the same keys, entries, rounds and link
// order. Each shard is lifted and instrumented with the State-based options a
// host without the x86-64 TEB read uses (lift_all.py), and OUT keeps
// KEY.ll, KEY.targets and KEY.opt (its optimization level). OUT/order.txt
// lists the keys in link order. The player methods (navigation, springs,
// liveness) are compiled by the kit as x86-64 objects into OUT/methods: an
// ARM64EC link takes x86-64 objects too, and they run emulated. A stopped run
// resumes from the shards it finished.
import fs from "node:fs";
import {execFile} from "node:child_process";
import path from "node:path";
import {Readable} from "node:stream";
import {pipeline} from "node:stream/promises";
import {promisify} from "node:util";
import {compileLibrary, kitModules, readNumbers} from "./compile.mjs";
import {NativeTools, orderUnitySlots} from "./tools.mjs";

const POLL_FLAGS = ["--speed", "--inline-poll=state", "--direct-calls=state", "--inline-stores"];
const run = promisify(execFile);

class IRTools extends NativeTools {
  async shard({image, address, entries, heads, semanticsDir, optimization = "-O1", work, orderSlots = false}) {
    const lifted = path.join(work, "lifted.bc"), instrumented = path.join(work, "instrumented.ll");
    const options = {cwd:work, maxBuffer:1 << 26};
    await run(this.program("lift"), ["--arch", "aarch64", "--os", "linux", "--semantics_dir", semanticsDir,
      "--bytes_file", image, "--address", String(address), "--entry_addresses_file", entries,
      "--trace_heads_file", heads, "--guest_call_transfer=true", "--bc_out", lifted], options);
    await run(this.program("poll"), [...POLL_FLAGS, lifted, instrumented], options);
    let ir = await fs.promises.readFile(instrumented, "utf8");
    if (orderSlots) {
      ir = orderUnitySlots(ir);
      await fs.promises.writeFile(instrumented, ir);
    }
    // coff.cpp's trace index: each sub_ function the module defines or only declares.
    let targets = "";
    for (const m of ir.matchAll(/^(define|declare)[^\n]*@sub_([0-9a-f]+)\(/gm))
      targets += (m[1] === "define" ? "defined " : "extern ") + m[2] + "\n";
    await fs.promises.rm(lifted, {force:true});
    return {object:instrumented, targets, optimization};
  }
}

class IRCache {
  constructor(dir) { this.dir = dir; this.revisions = new Map(); this.reused = 0; this.compiled = 0; this.levels = new Map(); }
  async get(key, count = false) {
    try {
      const targets = await fs.promises.readFile(path.join(this.dir, key + ".targets"), "utf8");
      if (count) ++this.reused;
      return {object:path.join(this.dir, key + ".ll"), targets};
    } catch (error) {
      if (error.code === "ENOENT") return undefined;
      throw error;
    }
  }
  async put(key, object, targets) {
    ++this.compiled;
    await fs.promises.copyFile(object, path.join(this.dir, key + ".ll"));
    await fs.promises.writeFile(path.join(this.dir, key + ".targets"), targets);
    return this.get(key);
  }
}

async function main() {
  const [kitArg, apk, toolsDir, outArg, jobs] = process.argv.slice(2);
  const workers = Number(jobs);
  if (!kitArg || !apk || !toolsDir || !outArg || !Number.isInteger(workers) || workers < 1)
    throw Error("usage: emit-ir.mjs KIT APK TOOLS OUT JOBS");
  const kit = path.resolve(kitArg), out = path.resolve(outArg);
  const scratch = path.join(process.env.TMPDIR || "/tmp", "emit-ir-" + process.pid);
  await fs.promises.mkdir(path.join(out, "methods"), {recursive:true});
  await fs.promises.mkdir(scratch, {recursive:true});
  const k = await kitModules(kit);
  const plan = JSON.parse(await fs.promises.readFile(path.join(kit, "game-plan.json"), "utf8"));
  const tools = new IRTools(toolsDir, scratch), cache = new IRCache(out);
  const read = await k.openApk(await fs.openAsBlob(apk));
  const order = [];
  for (const lib of plan.libraries) {
    const {image, address, valid} = await k.prepareLibrary(await k.patchedMember(read, lib), lib.bias, plan.patches);
    const imageFile = path.join(scratch, lib.name + ".image");
    await pipeline(Readable.fromWeb(image.stream()), fs.createWriteStream(imageFile));
    const heads = await readNumbers(path.join(kit, lib.heads));
    const objects = await compileLibrary({name:lib.name, image:imageFile, address, valid, heads, semanticsDir:kit,
      tools, cache, workers, scratch, progress:state => {
        // As compile-library.mjs: three Global Unity groups compile at O2.
        const level = lib.name === "unity" && state.round === 0 && [6, 301, 523].includes(state.index) ? "-O2" : "-O1";
        fs.writeFileSync(path.join(out, state.object + ".opt"), level + "\n");
        if (state.completed === state.count || state.completed % 100 === 0)
          console.log(state.name + " · " + state.completed + " / " + state.count);
      }});
    order.push(...objects);
  }
  await fs.promises.writeFile(path.join(out, "order.txt"), order.join("\n") + "\n");
  console.log("Shards: " + cache.reused + " reused, " + cache.compiled + " emitted");
  const il2cpp = plan.libraries.find(l => l.name === "il2cpp");
  const methods = await k.playerMethods(new NativeTools(toolsDir, scratch), await read(il2cpp.path),
    await k.patchedMember(read, il2cpp), await fs.openAsBlob(path.join(kit, il2cpp.heads)),
    await readNumbers(path.join(kit, "spring_group.entries")), await fs.openAsBlob(path.join(kit, "aarch64.bc")), plan.region);
  for (const [name, blob] of Object.entries(methods))
    await fs.promises.writeFile(path.join(out, "methods", name), Buffer.from(await blob.arrayBuffer()));
  console.log("Player methods: " + Object.keys(methods).join(" "));
  await fs.promises.rm(scratch, {recursive:true, force:true});
}

main().catch(error => { console.error(error.stack || error.message); process.exitCode = 1; });
