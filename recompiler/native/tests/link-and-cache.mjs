// The native link passes its arguments in a response file, which must read
// back as the same arguments GNU ld would have had on its command line; and
// the shard cache keeps the key that caches made before this file had.
//   node recompiler/native/tests/link-and-cache.mjs
import assert from "node:assert/strict";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import {DiskFile, NativeTools, responseFile} from "../tools.mjs";
import {generations, shardCache} from "../compile.mjs";

// libiberty's buildargv (argv.c), which GNU ld's expandargv applies to @file.
function buildargv(input) {
  const args = [], space = c => " \t\n\r\f\v".includes(c);
  let i = 0;
  const skip = () => { while (i < input.length && space(input[i])) ++i; };
  do {
    skip();
    if (i < input.length) {
      let arg = "", squote = false, dquote = false, bsquote = false;
      for (; i < input.length; ++i) {
        const c = input[i];
        if (space(c) && !squote && !dquote && !bsquote) break;
        if (bsquote) { bsquote = false; if (c !== "\n") arg += c; }
        else if (c === "\\" && !squote && (!dquote || "$`\"\\\n".includes(input[i + 1] ?? ""))) bsquote = true;
        else if (squote) { if (c === "'") squote = false; else arg += c; }
        else if (dquote) { if (c === '"') dquote = false; else arg += c; }
        else if (c === "'") squote = true;
        else if (c === '"') dquote = true;
        else arg += c;
      }
      args.push(arg);
    }
    skip();
  } while (i < input.length);
  return args;
}

const args = ["-o", "GuestRuntime.dll", "-m", "i386pep", "--image-base", "0x240000000",
  "C:\\reincomp releases\\0.6.3\\work\\native\\shards\\0123\\unity-00478.o", "D:\\site\\windows\\link\\libstdc++.a",
  "--defsym=__wrap_sub_8359e0d4=sub_8359e0d4_spring", "it's \"quoted\" $HOME `x`", "tab\there", "\\\\server\\share\\x.o"];
assert.deepEqual(buildargv(responseFile(args)), args);
for (let n = 0; n < 4700; ++n) args.push("C:\\w\\shards\\il2cpp-" + String(n).padStart(5, "0") + ".o");
assert.deepEqual(buildargv(responseFile(args)), args);

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), "native-link-"));
try {
  // A stand-in ld that records its command line and the response file it got.
  const tools = path.join(tmp, "tools");
  fs.mkdirSync(tools);
  for (const name of ["lift", "poll", "coff"]) fs.writeFileSync(path.join(tools, name), name);
  if (process.platform !== "win32") {
    fs.writeFileSync(path.join(tools, "ld"), `#!/bin/sh\nprintf '%s\\n' "$@" > "${tmp}/argv"\ncat "\${1#@}" > "${tmp}/rsp"\n: > GuestRuntime.dll\n`, {mode:0o755});
    const objects = {};
    for (let n = 0; n < 4700; ++n) {
      const file = path.join(tmp, "o", "unity-" + String(n).padStart(5, "0") + ".o");
      fs.mkdirSync(path.dirname(file), {recursive:true});
      fs.writeFileSync(file, "");
      objects[path.basename(file)] = new DiskFile(file);
    }
    const linkArgs = ["-m", "i386pep", ...Object.keys(objects).map(name => "/src/" + name)];
    const out = path.join(tmp, "link", "GuestRuntime.dll");
    fs.mkdirSync(path.dirname(out));
    await new NativeTools(tools, tmp).link(objects, linkArgs, out);
    const argv = fs.readFileSync(path.join(tmp, "argv"), "utf8").trim().split("\n");
    assert.equal(argv.length, 1);
    assert.match(argv[0], /^@.*GuestRuntime\.dll\.rsp$/);
    assert.deepEqual(buildargv(fs.readFileSync(path.join(tmp, "rsp"), "utf8")),
      ["-o", "GuestRuntime.dll", "-m", "i386pep", ...Object.values(objects).map(file => file.path)]);
    assert.ok(!fs.existsSync(argv[0].slice(1)), "the response file is removed after the link");
  }

  // The cache key: recipe 1 under LF, and a CRLF checkout's cache taken over.
  const kit = path.join(tmp, "kit");
  fs.mkdirSync(kit);
  fs.writeFileSync(path.join(kit, "aarch64.bc"), "semantics");
  fs.writeFileSync(path.join(kit, "heads-unity.txt"), "0x70000548\n");
  const plan = {format:1, libraries:[{name:"unity", heads:"heads-unity.txt"}]};
  const native = {program:name => path.join(tools, name)};
  const keys = await generations(kit, plan, native);
  assert.match(keys.current, /^[0-9a-f]{64}$/);
  assert.notEqual(keys.current, keys.crlf);
  const root = path.join(tmp, "shards");
  fs.mkdirSync(path.join(root, keys.crlf), {recursive:true});
  fs.writeFileSync(path.join(root, keys.crlf, "unity-00000.targets"), "defined 70000548\n");
  const cache = await shardCache(root, kit, plan, native);
  assert.equal((await cache.get("unity-00000")).targets, "defined 70000548\n");
  assert.deepEqual(fs.readdirSync(root), [keys.current]);

  // The first-launch cache must recover interrupted or damaged pairs.
  const local = await shardCache(path.join(tmp, "local"), kit, plan, native, () => {}, true);
  const key = "unity-00001", targets = "defined 70000548\n";
  async function commit() {
    const partial = path.join(tmp, "pending.o");
    fs.writeFileSync(partial, "compiled");
    return local.put(key, partial, targets);
  }
  const {object} = await commit();
  assert.deepEqual(await local.get(key, true), {object, targets});
  fs.writeFileSync(object, "corrupted");
  assert.equal(await local.get(key, true), undefined);
  await commit();
  fs.appendFileSync(path.join(local.dir, key + ".targets"), "extern 1\n");
  assert.equal(await local.get(key, true), undefined);
  await commit();
  fs.unlinkSync(object);
  assert.equal(await local.get(key, true), undefined);
  await commit();
  assert.deepEqual(await local.get(key, true), {object, targets});
} finally {
  fs.rmSync(tmp, {recursive:true, force:true});
}
console.log("native link: response file reads back; shard cache keeps its key");
