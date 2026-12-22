// Launched by the Windows installer after it verifies and stages the package.
// Only the completed object cache survives an interrupted installation.
import os from "node:os";
import fs from "node:fs";
import path from "node:path";
import {compileWindows} from "./compile.mjs";
import {firstLaunchWorkers} from "./worker-pool.mjs";

const compiler = path.dirname(import.meta.dirname);
const stage = path.resolve(compiler, "../..");
const staged = process.argv[2] !== "--all" && fs.existsSync(path.join(import.meta.dirname, "profile-global.json"));
const background = process.argv[2] === "--background";
const workers = firstLaunchWorkers({
  staged, background, threads:os.availableParallelism(), freeBytes:os.freemem(),
});

// The launcher holds the write end for the lifetime of the install lock.
process.stdin.on("end", () => process.exit(1)).resume();

const libraries = {unity:{label:"Unity", weight:24}, il2cpp:{label:"IL2CPP", weight:51}};
function progress({name, round, completed, count}) {
  if (name === "startup") return console.log("progress", 9 + Math.floor(75 * completed / count),
    "Compiling startup code", completed + "/" + count);
  if (name === "methods") return console.log(staged ? "progress 85 Preparing runtime for linking" : "progress 85 Compiling player methods");
  if (name === "link") return console.log("progress 86 Linking the Windows runtime");
  const current = libraries[name];
  current.fraction = round ? 1 : completed / count;
  current.status = current.label + " " + completed + "/" + count;
  const all = Object.values(libraries);
  const percent = 9 + Math.floor(all.reduce((sum,l) => sum + l.weight * (l.fraction || 0), 0));
  console.log("progress", percent, "Compiling " + all.map(l => l.status).filter(Boolean).join(" · "));
}

try {
  if (background) os.setPriority(0, os.constants.priority.PRIORITY_BELOW_NORMAL);
  console.log("Starting local compilation with", workers, "available workers");
  const hash = await compileWindows({
    kit:path.join(compiler, "web"), toolsDir:path.join(compiler, "tools"),
    apk:path.join(stage, "data/game-sound.apk"), master:path.join(stage, "data/original-master.bin.e"),
    // The initial compiler runs under .install-*, the background driver runs
    // from the published installation. Both use its private shard cache.
    work:stage, shards:path.resolve(stage, background ? ".shards" : "../.shards"),
    output:path.join(stage, "game/GuestRuntime.dll"),
    runtimeOnly:true, workers, progress, staged, background,
  });
  if (!background) console.log("GuestRuntime.dll SHA-256", hash);
} finally {
  process.stdin.destroy();
}
