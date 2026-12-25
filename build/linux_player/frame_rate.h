#pragma once
// The game's render interval above its 30 FPS, on Linux as on Windows.
//
// The game's performance presets set OnDemandRendering.renderFrameInterval to
// Application.targetFrameRate / Config.UnSavePowerTargetRenderFrameRate (30),
// so with Display at 60 Unity ran two updates for every frame it drew and at
// 144 four: the Linux player drew about 30 frames a second at any setting
// while paying for every update (a Steam Deck at 144 reached about 25). The
// Windows player repairs both statics each frame (runtime-host.cpp
// NativeRenderInterval); game_frame_rate.h's ApplyData does the work for both.
// Low and power saving have their own 10 FPS divisor, so 30 needs it as well.
// Pass the previous target too, in case the game applied one of them just
// before a live change of the Display cap.
// The game's own rate ("game", 0) is left to the game.
//
// Story text and the characters that follow the player are paced as on
// Windows: game_assembly.cpp installs AddPaceOverrides, and display_settings.cpp
// keeps the rate they follow.
#include "../../host/game_frame_rate.h"

namespace linux_frame_rate {
inline void apply(int fps,int previous=0) {
    static bunker::windows::frame_rate::RenderRate owned;
    bunker::windows::frame_rate::ApplyData(fps,true,&owned,previous);
}
}
