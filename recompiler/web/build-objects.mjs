import {openApk,patchedMember} from "./apk.mjs";
import {openBuildCache,compileLibrary} from "./compile-library.mjs";

const base=new URL("./",import.meta.url);
async function resource(name){
  const response=await fetch(new URL(name,base));
  if(!response.ok)throw Error("Cannot load "+name+" (HTTP "+response.status+")");
  return response;
}
async function hash(blob){
  const digest=await crypto.subtle.digest("SHA-256",await blob.arrayBuffer());
  return Array.from(new Uint8Array(digest),b=>b.toString(16).padStart(2,"0")).join("");
}

// Pinned independently of file names and of the downloaded game plan. The
// native compiler uses the same checks. See game/regions.json.
export const profiles = {
  global: {
    label:"Global", masterName:"20240404193219.bin.e",
    apkSHA256:"9ded0797ee607b6892b531ba3a02f4c4510774f5fe098ccada78ccff881c9209",
    masterSHA256:"60555788242de9a0580b0d86f6d109d67bd9cabd16d7bcda9b9a99745f270778",
    patchedMasterSHA256:"cbcb598c784bda2ef3f22d1f02f19d29738547bf38622db9fae39162ea358cbd",
    masterTablesSHA256:"41fb80116754356b53871f3b9ccb6485d2dd10d2d601935d3b898fb83d358e01"
  },
  jp: {
    label:"Japanese", masterName:"20240405123139.bin.e",
    apkSHA256:"25b6326c610290dd1f581fc3b41e60efb1126172aae45804d5345caa0b653609",
    masterSHA256:"13730fb40bafaeace7a4eedb3dc9029200bac3ccdc334035bb6d2aebc2209b69",
    patchedMasterSHA256:"9ad56f6d19217c0d8ea2fc3213429aa6b0dc20b06eaf292c42118b7448d81e44",
    masterTablesSHA256:"b73b6647d850624c3d27d6b48380b5965222aca6679f990815f4d6f43d8a4090"
  }
};

export function verifyDigests(apk,master,plan) {
  const region=plan.region ?? "global", profile=profiles[region];
  if(!Object.hasOwn(profiles,region) || plan.apkSHA256!==profile.apkSHA256 ||
     (region==="jp" && plan.masterSHA256!==profile.masterSHA256))
    throw Error("The game plan is for an unsupported release.");
  if(apk!==profile.apkSHA256)throw Error("This runtime needs the original "+profile.label+" 3.7.1 ARM64 APK.");
  if(master!==profile.masterSHA256)throw Error(profile.label+" APK detected. Choose the original "+profile.masterName+".");
  return profile;
}

export async function verifyOriginalInputs(apk,master,plan){
  return verifyDigests(await hash(apk),await hash(master),plan);
}

export async function buildObjects({apk,master,log,progress,workers}){
  const plan=await (await resource("game-plan.json")).json();
  await verifyOriginalInputs(apk,master,plan);
  const read=await openApk(apk), metadata=await patchedMember(read,plan.metadata);
  const semantics=await (await resource("aarch64.bc")).blob();
  const versions=[await hash(semantics),await hash(new Blob([JSON.stringify(plan)]))];
  for(const name of ["lift.wasm","poll.wasm","coff.wasm","toolchain.mjs","translate.mjs","shard-worker.mjs","compile-library.mjs"]){
    versions.push(await hash(await (await resource(name)).blob()));
  }
  const heads=new Map();
  for(const lib of plan.libraries){
    const file=await (await resource(lib.heads)).blob();
    versions.push(await hash(file));
    heads.set(lib.name,(await file.text()).trim().split(/\s+/).map(Number));
  }
  const generation=await hash(new Blob(versions)), cache=await openBuildCache(generation);
  const groups=[];
  try{
    for(const lib of plan.libraries){
      if(log)log("Compiling "+lib.name+" for Windows…");
      const elf=await patchedMember(read,lib);
      const objects=await compileLibrary({name:lib.name,elf,bias:lib.bias,patches:plan.patches,
        heads:heads.get(lib.name),semantics,cache,workers,progress});
      groups.push({name:lib.name,objects});
    }
    return {generation,groups,metadata};
  }finally{cache.close()}
}
