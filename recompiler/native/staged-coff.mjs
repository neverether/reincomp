// Windows x64 COFF glue for staged-loader.c. All code is linked by the
// bundled ld. Only writable data slots change while the player is running.
const REL32 = 4, ADDR64 = 1;
const symbol = pc => "sub_" + pc.toString(16);
const dataImports = ["__bunker_poll_tls_offset", "__bunker_exec_tls_offset",
  "__bunker_guest_override_filter"];
const host = [...dataImports, "__bunker_guest_poll_requested", "__bunker_guest_poll_slow", "__bunker_guest_call",
  "__bunker_guest_call_finish", "__bunker_guest_transfer_pending", "___chkstk_ms",
  "fmaf","sqrt","sqrtf","NativeStopWorldForLiveness",
  ...["write_memory_8","write_memory_16","write_memory_32","write_memory_64","write_memory_f32",
    "write_memory_f64","jump","error","atomic_begin","atomic_end","aarch64_load_exclusive",
    "aarch64_store_exclusive","aarch64_load_exclusive_pair","aarch64_store_exclusive_pair",
    "aarch64_clear_exclusive","barrier_load_store","barrier_store_store","sync_hyper_call"].map(s=>"__remill_"+s)];

// Two sections, no optional header or auxiliary symbols. The main directory
// exceeds the 16-bit relocation count, so use COFF's overflow record.
function object(textSize, dataSize, symbols, textRefs, dataRefs) {
  const records = n => n + Number(n >= 65535);
  const table = 100 + textSize + dataSize + 10 * (records(textRefs) + records(dataRefs));
  const strings = table + 18 * symbols;
  const buf = Buffer.alloc(strings + 4 + 13 * symbols + 8192);
  buf.writeUInt16LE(0x8664);
  buf.writeUInt16LE(2, 2);
  buf.writeUInt32LE(table, 8);
  buf.writeUInt32LE(symbols, 12);
  let offset = 100, count = 0, length = 4;
  function section(p, name, size, refs, flags) {
    buf.write(name, p);
    buf.writeUInt32LE(size, p+16);
    buf.writeUInt32LE(offset, p+20);
    const bytes = buf.subarray(offset, offset + size);
    offset += size;
    if (refs) buf.writeUInt32LE(offset, p+24);
    buf.writeUInt16LE(Math.min(refs, 65535), p+32);
    buf.writeUInt32LE(flags + (refs >= 65535 ? 0x1000000 : 0), p+36);
    let pos = offset;
    offset += 10 * records(refs);
    if (refs >= 65535) { buf.writeUInt32LE(refs+1,pos); pos += 10; }
    return {bytes, reloc(at, index, kind) {
      buf.writeUInt32LE(at,pos); buf.writeUInt32LE(index,pos+4); buf.writeUInt16LE(kind,pos+8);
      pos += 10; --refs;
    }, remaining:()=>refs};
  }
  const text = section(20,".text",textSize,textRefs,0x60500020);
  const data = section(60,".data",dataSize,dataRefs,0xc0500040);
  return {text,data,add(name, section=0, value=0) {
    const p = table + 18 * count;
    if (name.length <= 8) buf.write(name,p);
    else {
      buf.writeUInt32LE(length,p+4);
      buf.write(name,strings+length);
      length += name.length + 1;
    }
    buf.writeUInt32LE(value,p+8);
    buf.writeUInt16LE(section,p+12);
    if (section === 1) buf.writeUInt16LE(32,p+14);
    buf[p+16] = 2;
    return count++;
  }, finish() {
    if (count !== symbols || text.remaining() || data.remaining() || strings+length > buf.length)
      throw Error("Invalid module object layout");
    buf.writeUInt32LE(length,strings);
    return buf.subarray(0,strings+length);
  }};
}

export function directory(generation, modules) {
  const first = host.length + modules[0].entries.length;
  const count = modules.reduce((n,m)=>n+m.entries.length,host.length);
  const obj = object(12*(count-first),16+16*count,count+3,count-first,count);
  const {text,data} = obj;
  const dir = obj.add("staged_directory",2), lookup = obj.add("staged_lookup");
  obj.add("staged_thunks",1);
  data.bytes.writeBigUInt64LE(BigInt("0x"+generation));
  data.bytes.writeUInt32LE(count,8);
  data.bytes.writeUInt32LE(first,12);
  let next = 0;
  for (const name of host) data.reloc(16+16*next++,obj.add(name),ADDR64);
  for (const {id,entries} of modules) for (const pc of entries) {
    const i = next++, p = 16 + 16*i;
    data.bytes.writeUInt32LE(id,p+8);
    data.bytes.writeUInt32LE(pc,p+12);
    if (!id) {
      // References from this separate object honor the original --wrap rules.
      data.reloc(p,obj.add(symbol(pc)),ADDR64);
      continue;
    }
    data.reloc(p,lookup,ADDR64);
    const q = 12*(i-first);
    obj.add(symbol(pc),1,q);
    text.bytes.writeUInt16LE(0xb941,q); // mov r9d, index
    text.bytes.writeUInt32LE(i,q+2);
    text.bytes.writeUInt16LE(0x25ff,q+6); // jmp [rip+directory slot]
    text.bytes.writeUInt32LE(p,q+8);
    text.reloc(q+8,dir,REL32);
  }
  return obj.finish();
}

export function bindings(modules) {
  const positions = new Map();
  let index = host.length;
  for (const m of modules) {
    m.first = index;
    for (const pc of m.entries) positions.set(pc,index++);
  }
  return positions;
}

export function imports(generation, module, positions, external) {
  const {entries,id,first} = module;
  const needed = [...external].filter(pc => {
    if (!positions.has(pc)) throw Error("Unknown guest reference " + symbol(pc));
    const index = positions.get(pc);
    return index < first || index >= first+entries.length;
  });
  const n = host.length + needed.length, jumps = n-dataImports.length;
  const start = 24+8*entries.length;
  const obj = object(6*jumps,start+16*n,1+entries.length+n,jumps,entries.length);
  const {text,data} = obj;
  const base = obj.add("staged_module",2);
  data.bytes.writeBigUInt64LE(BigInt("0x"+generation));
  [id,first,entries.length,n].forEach((value,i)=>data.bytes.writeUInt32LE(value,8+4*i));
  entries.forEach((pc,i)=>data.reloc(24+8*i,obj.add(symbol(pc)),ADDR64));
  for (let i=0; i<n; ++i) {
    const pc = needed[i-host.length], p = start+16*i;
    data.bytes.writeUInt32LE(i < host.length ? i : positions.get(pc),p+8);
    if (i < dataImports.length) obj.add("__imp_"+host[i],2,p);
    else {
      const q = 6*(i-dataImports.length);
      obj.add(host[i] ?? symbol(pc),1,q);
      text.bytes.writeUInt16LE(0x25ff,q);
      text.bytes.writeUInt32LE(p,q+2);
      text.reloc(q+2,base,REL32);
    }
  }
  return obj.finish();
}
