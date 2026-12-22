import assert from "node:assert/strict";
import test from "node:test";
import {compileWindows} from "../compiler.mjs";

test("a damaged prepared runtime never switches to a first-launch build", async t => {
  const requested = [];
  t.mock.method(globalThis, "fetch", async url => {
    requested.push(url.pathname.split("/").slice(-2).join("/"));
    return new Response("damaged manifest");
  });
  await assert.rejects(compileWindows({preparedRuntime:"0".repeat(64), firstLaunch:true}),
    /Damaged browser kit file runtime\/runtime.json/);
  assert.deepEqual(requested, ["runtime/runtime.json"]);
});

test("the offline compiler requires an explicit site selection", async t => {
  t.mock.method(globalThis, "fetch", async url => {
    assert.ok(url.pathname.endsWith("/kit.json"));
    return Response.json({firstLaunchCompiler:{parts:["compiler.part01"]}});
  });
  await assert.rejects(compileWindows({}), /prepared Windows runtime is missing/);
});
