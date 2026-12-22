// Locally reproduce the website's first-launch download without a browser.
import fs from "node:fs";
import path from "node:path";
import {Readable} from "node:stream";
import {pipeline} from "node:stream/promises";
import {pathToFileURL} from "node:url";
import {installFileFetch, patchMaster, fileSHA256} from "../recompiler/native/compile.mjs";

const [kitPath, apkPath, masterPath, output] = process.argv.slice(2).map(p => path.resolve(p));
installFileFetch();
const {firstLaunchPlayer} = await import(pathToFileURL(path.join(kitPath, "compiler.mjs")));
const kit = JSON.parse(await fs.promises.readFile(path.join(kitPath, "kit.json"), "utf8"));
if (!kit.firstLaunchCompiler) throw Error("The kit has no offline compiler");
const player = await firstLaunchPlayer({
  kit, apk:await fs.openAsBlob(apkPath), master:await fs.openAsBlob(masterPath), log:console.log,
  patch:async (_, region) => new Blob([await patchMaster(kitPath, masterPath, region)]),
});
await pipeline(Readable.fromWeb(player.stream()), fs.createWriteStream(output, {flags:"wx"}));
console.log("First-launch EXE SHA-256", await fileSHA256(output));
