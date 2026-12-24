import {applyPatches} from "./translate.mjs";

const base = 0x80000000;
const flags = ["--speed","--inline-poll=teb","--direct-calls"];
const livenessLoop = "1700f0d208f97f92150540f9b5f67e92350100b4b612c0da1f2003d5807a76f8e10313aaa5000094e826d69ab502288a35ffffb5ff031feb";

// What the animation group asks the engine for, answered by the host directly
// (build/native_player/springs.h).
const answers = {
  global:{
    TransformPosition:0x84d7facc, TransformRotation:0x84d7fdac, TransformLocalRotation:0x84d7ff24, TransformTurn:0x84d80014,
    TransformPoint:0x84d818e0, TransformDirection:0x84d80d84, TransformPointBack:0x84d819a8, TransformDirectionBack:0x84d81690,
    QuaternionBetween:0x849a6200, QuaternionInverse:0x849a6308, QuaternionMix:0x849a664c
  },
  jp:{
    TransformPosition:0x84cae520, TransformRotation:0x84cae800, TransformLocalRotation:0x84cae978, TransformTurn:0x84caea68,
    TransformPoint:0x84cb0334, TransformDirection:0x84caf7d8, TransformPointBack:0x84cb03fc, TransformDirectionBack:0x84cb00e4,
    QuaternionBetween:0x849002d8, QuaternionInverse:0x849003e0, QuaternionMix:0x84900724
  }
};

// Let a host function answer a method, where the method has just passed its
// entry poll. It returns false for a call that needs the original.
function askHost(ir, pc, name) {
  const entry = new RegExp("^define ptr @sub_"+pc.toString(16)+"\\([^\\n]+\\n(?:(?!^\\}).)*?^poll\\.continue:[^\\n]*\\n","ms");
  if (!entry.test(ir)) throw Error("Cannot locate the entry poll of sub_"+pc.toString(16));
  return ir.replace(entry, match=>match+"  %host.answered = call zeroext i1 @"+name+"(ptr %state)\n  br i1 %host.answered, label %host.done, label %host.original\nhost.done:\n  ret ptr %memory\nhost.original:\n")+"\ndeclare zeroext i1 @"+name+"(ptr)\n";
}

// Translate the desktop overrides from the supplied APK using the same
// boundaries, ARM64 edits and renamed LLVM definitions as compile_player.py.
// The native release build gives `tuned`, which compiles the animation group
// for speed (native/tune.mjs).
export async function playerMethods(tools, original, patched, heads, springHeads, semantics, region="global", tuned=null) {
  const files = {}, numbers = (await heads.text()).trim().split(/\s+/).map(Number);
  const [follow,followEnd,skip,scroll,scrollEnd,snap,walk,walkEnd,loop,mark]={
    global:[0x830cfc3c,0x830d0010,0x830cfe74, 0x830df4e8,0x830df69c,0x830df5a0, 0x8257d5ac,0x8257dfa4,0x8257d730,0x8257d9e8],
    jp:    [0x83021924,0x83021cf8,0x83021b5c, 0x82ccaf18,0x82ccb0cc,0x82ccafd0, 0x82526e5c,0x82527854,0x82526fe0,0x82527298]
  }[region];
  const walks = numbers.filter(n => n>=walk && n<walkEnd);
  async function compile(name, image, address, entries, rename, editIR = ir=>ir, faster = null) {
    const names = new Map(entries.map(n=>["sub_"+n.toString(16), rename(n)]));
    const lift = await tools.run("lift",["--arch","aarch64","--os","linux","--semantics_dir","/src",
      "--bytes_file","/src/image","--address",String(address),"--entry_addresses_file","/src/entries",
      "--trace_heads_file","/src/heads","--guest_call_transfer=true","--bc_out","/out/lifted.bc"],
      {image, entries:new Blob([entries.map(n=>"0x"+n.toString(16)+"\n").join("")]),heads,"aarch64.bc":semantics},["lifted.bc"]);
    const poll = await tools.run("poll",[...faster?.flags ?? flags,"/src/lifted.bc","/out/group.ll"],lift,["group.ll"]);
    let ir = await poll["group.ll"].text();
    const defs = [...ir.matchAll(/^define ptr @(sub_[a-f\d]+)\(/gm)].map(m=>m[1]);
    if (defs.length!==names.size || defs.some(n=>!names.has(n))) throw Error("Unexpected "+name+" entry points");
    ir=editIR(ir).replace(/@(sub_[a-f\d]+)\b/g,(whole,symbol)=>names.has(symbol)?"@"+names.get(symbol):whole);
    files[name] = faster ? await faster.compile(ir) :
      (await tools.run("coff",["-O2","/src/group.ll","/out/group.o"],{"group.ll":new Blob([ir])},["group.o"]))["group.o"];
  }
  const slice=(start,end)=>original.slice(start-base,end-base);
  await compile("follow-path.o",applyPatches(slice(follow,followEnd),[{offset:skip-follow,bytes:"4f000014"}]),
    follow,[follow],()=>"StartFollowPathRelease");
  await compile("snap-scroll.o",applyPatches(slice(scroll,scrollEnd),[{offset:snap-scroll,bytes:"00102e1e"}]),
    scroll,[scroll],()=>"UpdateSnapPositionBunker");
  await compile("walk.o",applyPatches(slice(walk,walkEnd),[{offset:loop-walk,bytes:livenessLoop}]),
    walk,walks,n=>"sub_"+n.toString(16)+"_liveness",ir=>askHost(ir,mark,"MarkLivenessInPlace"));
  await compile("spring.o",patched,base,springHeads,n=>"sub_"+n.toString(16)+"_spring", ir=>
    Object.entries(answers[region]).reduce((text,[name,pc])=>askHost(text,pc,"Native"+name),ir).replace(/^(define ptr @sub_[a-f\d]+\([^\n]*\)) \{(.*?)\n\}/gms,(_,header,body)=>{
      if (region === "jp") body = orderSpringSlots(body);
      const inline = body.split("\n").length<=650 && !/(?:call|invoke).*@(?:sub_|__bunker_guest_call\()/.test(body);
      return header+(inline?" alwaysinline":"")+" {"+body+"\n}";
    }), tuned);
  return files;
}

// The native and WebAssembly lifters can number identical entry-block scratch
// slots in different orders. Assign them in order of first use in each method.
// Preserve the declarations, named slots and all other local values.
export function orderSpringSlots(body) {
  const entry = body.match(/^(?:\n  %[\w.]+ = alloca [^\n]+)+/)?.[0];
  if (!entry) return body;
  const slots = [...entry.matchAll(/^  (%\d+) = alloca \[16 x i8\], align 16$/gm)].map(m => m[1]);
  if (slots.length < 2) return body;
  const names = new Map(slots.map(slot => [slot, null]));
  let next = 0;
  return entry + body.slice(entry.length).replace(/%\d+(?![-\w.$])/g, slot => {
    if (!names.has(slot)) return slot;
    if (names.get(slot) === null) names.set(slot, slots[next++]);
    return names.get(slot);
  });
}
