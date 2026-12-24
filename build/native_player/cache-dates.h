#pragma once
#include "../../game/guest.h"
#include "../../host/filesystem.h"
#include "../../runtime/runtime.h"
#include <cstdint>
#include <string>
#include <windows.h>

// Octo keeps the date of last use of each downloaded file in a .meta file of eight bytes, and reads
// or rewrites thousands of them while the game starts. Here every file counts as used now: no date is
// read, and only a file that has no .meta yet gets one. The dates decide what goes first when the
// cache is full; that is now what this session has not used, because Octo moves a used file to the
// end of its list.
extern "C" Memory *GAME_SUB(83d9ddb8)(State &,addr_t,Memory *);
namespace cache_dates {
// Storage.UpdateMeta(path, force) and Storage.UpdateDate(path): the date is at +0x18, a DateTime of local kind.
static Memory *now(State &s,addr_t,Memory *memory) {
    FILETIME utc,local;
    GetSystemTimeAsFileTime(&utc);
    FileTimeToLocalFileTime(&utc,&local);
    const uint64_t ticks=(uint64_t(local.dwHighDateTime)<<32|local.dwLowDateTime)+UINT64_C(504911232000000000); // since year 1
    *reinterpret_cast<uint64_t *>(s.gpr.x0.qword+0x18)=ticks|UINT64_C(1)<<63;
    s.gpr.pc.qword=s.gpr.x30.qword;
    return memory;
}
// Is there a date at this path already? A C# string has its length at +0x10 and UTF-16 text at +0x14.
static bool written(uint64_t path) {
    if (!path||!playerFiles) return false;
    const auto length=*reinterpret_cast<const int32_t *>(path+0x10);
    const auto text=reinterpret_cast<const char16_t *>(path+0x14);
    std::string name;
    for (int32_t i=0;i<length;++i) {
        if (!text[i]||text[i]>0x7e) return false;
        name.push_back(char(text[i]));
    }
    bunker::windows::AndroidStat file;
    return !playerFiles->Stat(name.c_str(),&file)&&file.size==8;
}
// The queued Storage.WriteMeta(path): a closure with the storage at +0x10 and the path at +0x18.
// UpdateMeta reaches UpdateDate by a plain branch, which no hook sees, so the write is dropped here.
static Memory *write(State &s,addr_t,Memory *memory) {
    const auto closure=s.gpr.x0.qword;
    const auto storage=*reinterpret_cast<const uint64_t *>(closure+0x10),path=*reinterpret_cast<const uint64_t *>(closure+0x18);
    if (storage&&!written(path)) {
        s.gpr.x0.qword=storage;s.gpr.x1.qword=path;s.gpr.pc.qword=GAME_PC(83d9ddb8);
        return GAME_SUB(83d9ddb8)(s,GAME_PC(83d9ddb8),memory);
    }
    s.gpr.pc.qword=s.gpr.x30.qword;
    return memory;
}
static void install() {
    recomp::AddGuestDirectEntry(GAME_PC(83d9d9b8),now);
    recomp::AddGuestDirectEntry(GAME_PC(83d9bf1c),now);
    recomp::AddGuestDirectEntry(GAME_PC(83d9e0b4),write);
}
}
