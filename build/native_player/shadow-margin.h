#pragma once
// The main light's shadow margin on an enlarged shadow map (scene-shadows.h
// marginTile). ShadowUtils.GetShadowBias(ref VisibleLight, int, ref ShadowData,
// Matrix4x4, float resolution) at 4006064 turns the light's bias into a
// distance of so many texels; it gets the size the scene was made for.
// Include where State, GAME_PC and the guest hooks are known. The Windows
// player keeps the shadow state in GameAssembly.dll, so install takes where
// to find it.
#include <cstdint>
#include <cstring>
#include "scene-shadows.h"

namespace shadow_margin {
extern "C" Memory *GAME_SUB(84006064)(State &, addr_t, Memory *);
constexpr addr_t kLightType=0, kDirectional=1;  // VisibleLight.lightType
constexpr addr_t kMainMap=4;                    // ShadowData.mainLightShadowmapWidth

using Shadows=const scene_shadows::ShaderState *(*)();
inline Shadows &shadows() { static Shadows find=nullptr; return find; }

inline Memory *bias(State &s, addr_t pc, Memory *memory) {
    const addr_t light=s.gpr.x0.qword, data=s.gpr.x2.qword;
    static const scene_shadows::ShaderState *state=nullptr;
    if (!state && shadows()) state=shadows()();
    int32_t type=-1, map=0;
    if (state && light && data && state->enlarged.load(std::memory_order_relaxed)) {
        recomp::ReadGuestMemory(&type,light+kLightType,sizeof type);
        recomp::ReadGuestMemory(&map,data+kMainMap,sizeof map);
    }
    if (type==kDirectional) {  // only the main light draws into the enlarged map
        float tile=0;
        std::memcpy(&tile,&s.simd.v[0],sizeof tile);
        tile=state->marginTile(tile,map);
        std::memcpy(&s.simd.v[0],&tile,sizeof tile);
    }
    return GAME_SUB(84006064)(s,pc,memory);
}

inline void install(Shadows find) { shadows()=find; recomp::AddGuestDirectEntry(GAME_PC(84006064),bias); }
}
