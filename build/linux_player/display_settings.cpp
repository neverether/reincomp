// Bunker's Display settings on Linux.
//
// The launcher writes them to the file named by REINCOMP_DISPLAY_FILE before
// the game starts and again on every save of the Display page (by rename), as
// key=value lines: width, height, mode (windowed, borderless, exclusive), fps
// (a number, for which the game's render interval is repaired, see
// frame_rate.h, or "game"), texture_skip, effects_off, idle, supersample (the percent of
// the window the scene is drawn at), 3D shadows and scene color. The window's first
// size comes from Unity's own arguments; this applies the rest and any change
// while the game runs, frame_stats (the corner of Bunker's frame rate
// overlay, 0 for off) and vsync (1 when every frame waits for the screen). Effects and idle pacing are not applied here: on
// Windows they come from Bunker's native modules, which this player lacks.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <sys/stat.h>
#include <thread>

#include "frame_rate.h"
#include "../../host/desktop_pacing.h"
#include "../../host/load_gc.h"
#include "hdr_linux.h"
#include "../native_player/scene-shadows.h"
#ifdef REINCOMP_FRAME_STATS
extern "C" {
#include "frame_stats.h"
}
#include "../native_player/frame-picture.h"
void *linuxBunkerResolve(const char *name);
int linuxPictureStats(int *size,char *name,int length); // upscaler.cpp
#endif

namespace {
using P = void *;
extern "C" {
P il2cpp_resolve_icall(const char *);
const char16_t *il2cpp_string_chars(P);
int32_t il2cpp_string_length(P);
P il2cpp_domain_get();
P *il2cpp_domain_get_assemblies(P, size_t *);
P il2cpp_assembly_get_image(P);
P il2cpp_class_from_name(P, const char *, const char *);
P il2cpp_class_get_parent(P);
P il2cpp_class_get_field_from_name(P, const char *);
void il2cpp_field_static_get_value(P, void *);
P il2cpp_class_get_method_from_name(P, const char *, int);
P il2cpp_runtime_invoke(P, P, P *, P *);
bool il2cpp_gc_is_disabled();
bool il2cpp_gc_is_incremental();
int64_t il2cpp_gc_get_used_size();
int64_t il2cpp_gc_get_heap_size();
void il2cpp_gc_collect(int);
}
template<class F> F engine(const char *name) { return reinterpret_cast<F>(il2cpp_resolve_icall(name)); }

struct Settings {
    int width=0,height=0,mode=3,fps=0,textureSkip=0,supersample=0,frameStats=0;
    scene_shadows::Settings shadows;
    hdr::Levels levels;
    bool valid=false;
    bool vsync=false;  // every frame waits for the screen
    bool hdr=false;
    long long upscale=-1; // fsr31::live::Config packed, or -1 from a launcher that does not write it
};
Settings read(const char *path) {
    std::ifstream file(path);
    std::map<std::string,std::string> values;
    for (std::string line; std::getline(file,line);) {
        auto split=line.find('=');
        if (split!=line.npos) values[line.substr(0,split)]=line.substr(split+1);
    }
    Settings s;
    auto number=[&](const char *key,int low,int high){
        auto it=values.find(key);
        return it==values.end() ? low : std::clamp(std::atoi(it->second.c_str()),low,high);
    };
    if (!values.count("mode") || !values.count("fps")) return s;
    s.width=number("width",0,16384); s.height=number("height",0,16384);
    // UnityEngine.FullScreenMode: exclusive 0, borderless window 1, windowed 3.
    s.mode=values["mode"]=="exclusive" ? 0 : values["mode"]=="borderless" ? 1 : 3;
    s.fps=values["fps"]=="game" ? 0 : number("fps",1,1000);
    s.textureSkip=number("texture_skip",0,2);
    s.supersample=number("supersample",0,200);
    s.frameStats=number("frame_stats",0,4);
    s.vsync=number("vsync",0,1)!=0;
    s.hdr=number("hdr",0,1)!=0;
    if (values.count("upscale")) s.upscale=number("upscale",0,(1<<14)-1);
    s.shadows.map=number("shadow_map",0,4096);
    if (values.count("shadow_strength")) s.shadows.strength=number("shadow_strength",0,150);
    s.shadows.detail=number("shadow_detail",0,100);
    if (!s.shadows.valid()) s.shadows={};
    s.levels.read(values["profile"].c_str());
    s.valid=true;
    return s;
}

void applyShadows(scene_shadows::Settings shadows) {
    static const auto active=engine<void(*)(int *)>("UnityEngine.SceneManagement.SceneManager::GetActiveScene_Injected");
    static const auto name=engine<P(*)(int)>("UnityEngine.SceneManagement.Scene::GetNameInternal");
    if (!active || !name) return;
    if (hdr::available) {
        static const auto key=engine<uint8_t(*)(int)>("UnityEngine.Input::GetKeyDownInt");
        if (key && key(290)) hdr::bypass=!hdr::bypass.load(); // F9
        static const bool ready=[] {
            size_t count=0;
            auto assemblies=il2cpp_domain_get_assemblies(il2cpp_domain_get(),&count);
            for (size_t i=0;assemblies && i<count;++i) {
                auto type=il2cpp_class_from_name(il2cpp_assembly_get_image(assemblies[i]),
                                                "UnityEngine.Rendering","RenderPipelineManager");
                if (!type) continue;
                hdr::issue=engine<hdr::Issue>("UnityEngine.GL::GLIssuePluginEvent");
                hdr::record=engine<hdr::Record>("UnityEngine.Rendering.CommandBuffer::IssuePluginEventInternal");
                hdr::pipeline=il2cpp_class_get_method_from_name(type,"DoRenderLoop_Internal",-1);
                break;
            }
            return hdr::pipeline!=nullptr;
        }();
        (void)ready;
    }
    static int last=-1;
    static bool world=false;
    int handle=-1;
    active(&handle);
    if (handle!=last) {
        auto scene=name(handle);
        world=scene && scene_shadows::isWorld(il2cpp_string_chars(scene),il2cpp_string_length(scene));
        if (hdr::available)
            hdr::menu=!scene || std::u16string_view(il2cpp_string_chars(scene),il2cpp_string_length(scene))==u"default";
        last=handle;
    }
    shadows.colors=hdr::sceneColors();
    scene_shadows::update(shadows,handle,world,il2cpp_resolve_icall);
}

// Field actors advance by one physics step per frame. Above the game's
// 30 FPS cap, use the actual frame duration, as in Bunker's mobile players.
void applyFieldStep(int fps) {
    static float original=0;
    if (fps<=30 && original==0) return;
    static const auto delta=engine<float(*)()>("UnityEngine.Time::get_unscaledDeltaTime");
    static const auto fixed=engine<float(*)()>("UnityEngine.Time::get_fixedDeltaTime");
    static const auto setFixed=engine<void(*)(float)>("UnityEngine.Time::set_fixedDeltaTime");
    if (!delta || !fixed || !setFixed) return;
    if (fps<=30) {
        setFixed(original);
        original=0;
        return;
    }
    const float elapsed=delta();
    if (!std::isfinite(elapsed) || elapsed<=0) return;
    const float previous=fixed();
    if (!original) original=previous;
    const float step=std::clamp(elapsed,1.f/1000,1.f/30);
    if (previous!=step) setFixed(step);
}

// Story text and the characters that follow the player are paced by hooks
// (game_frame_rate.h AddPaceOverrides) that look at the Display rate when they
// run, so an edit applies while playing. They ask Unity for the frame's time.
void followDisplayRate(int fps) {
    namespace rate=bunker::windows::frame_rate;
    static const auto scaled=engine<float(*)()>("UnityEngine.Time::get_deltaTime");
    static const auto unscaled=engine<float(*)()>("UnityEngine.Time::get_unscaledDeltaTime");
    static const bool ready=[]{
        if (!scaled || !unscaled) return false;
        rate::FrameTime()=[](bool game){ return game?scaled():unscaled(); };
        return true;
    }();
    rate::Rate()=ready?fps:0;
}
}

// The saved BGM, sound effect and voice volumes. AudioManager.Awake applies
// them before Unity's AudioMixer takes changes, so the game started at the
// standard levels while Settings showed the saved ones. Android applies them
// again on every OnApplicationPause; this player never pauses. Apply them
// again as Settings' Confirm does: a couple of frames after the AudioManager
// exists, long before the title music, then at a few later points in case the
// mixer was still loading. Each pass sets the same levels.
static void applySavedVolume() {
    using Clock=std::chrono::steady_clock;
    static int passes=0,frames=0;
    static Clock::time_point seen{};
    if (passes>=4) return;
    static P manager=[]{
        size_t count=0;
        P *assemblies=il2cpp_domain_get_assemblies(il2cpp_domain_get(),&count);
        for (size_t i=0;i<count;++i)
            if (P found=il2cpp_class_from_name(il2cpp_assembly_get_image(assemblies[i]),"Dark.Audio","AudioManager")) return found;
        return P{};
    }();
    static P field=[]{
        P parent=manager?il2cpp_class_get_parent(manager):nullptr;  // MonoBehaviourSingleton<AudioManager>
        return parent?il2cpp_class_get_field_from_name(parent,"_instance"):P{};
    }();
    static P apply=manager?il2cpp_class_get_method_from_name(manager,"ApplyVolumeSettings",0):nullptr;
    if (!field || !apply) { passes=4; return; }
    P instance=nullptr;
    il2cpp_field_static_get_value(field,&instance);
    if (!instance) return;  // not created yet: look again next frame
    const auto now=Clock::now();
    if (seen==Clock::time_point{}) seen=now;
    ++frames;
    const bool due[]={frames>=3,frames>=15,now>=seen+std::chrono::seconds(1),now>=seen+std::chrono::seconds(3)};
    if (!due[passes]) return;
    ++passes;
    P error=nullptr;
    il2cpp_runtime_invoke(apply,instance,nullptr,&error);
    std::fprintf(stderr,"Audio: saved volume settings %s, pass %d\n",error?"could not be applied":"applied",passes);
}

// Display > Frame rate overlay (Bunker's frame_stats.c): the phones feed it from EventSystem.Update.
static void frameStats(int corner) {
#ifdef REINCOMP_FRAME_STATS
    static const bool ready=frame_stats_init(linuxBunkerResolve,[](const char *line){ std::fprintf(stderr,"%s\n",line); })==0;
    if (!ready) return;
    frame_stats_picture([](FrameStatsPicture *picture){
        frame_picture::fill(*picture,linuxPictureStats);
        if (hdr::presenting.load()) frame_picture::markHdr(*picture);
    });
    frame_stats_show(corner);
    frame_stats_frame();
#else
    (void)corner;
#endif
}

void setLinuxSupersample(int percent);
void setLinuxUpscale(unsigned long long settings); // upscaler.cpp

// The managed heap is initialized before the first Unity frame. Later
// changes to Display still apply live without restarting the collector.
int linuxLaunchFps() {
    const char *path=std::getenv("REINCOMP_DISPLAY_FILE");
    return path && *path ? read(path).fps : 0;
}

// Unity's main thread, once a frame.
void applyLinuxDisplay() {
    applySavedVolume();
    static const char *path=std::getenv("REINCOMP_DISPLAY_FILE");
    if (!path || !*path) return;
    using Clock=std::chrono::steady_clock;
    static Settings current;
    static Clock::time_point checked{};
    static timespec modified{};
    static bool first=true;
    static int displaySync=0;
    static double heldLimit=0;
    static const auto desktop=engine<desktop_pacing::Resolution>("UnityEngine.Screen::get_currentResolution_Injected");
    static const auto target=engine<int(*)()>("UnityEngine.Application::get_targetFrameRate");
    static const auto setTarget=engine<void(*)(int)>("UnityEngine.Application::set_targetFrameRate");
    static const auto vsync=engine<int(*)()>("UnityEngine.QualitySettings::get_vSyncCount");
    static const auto setVsync=engine<void(*)(int)>("UnityEngine.QualitySettings::set_vSyncCount");
    const auto now=Clock::now();
    if (now-checked>=std::chrono::milliseconds(500)) {
        checked=now;
        struct stat info{};
        if (!stat(path,&info) && (first || info.st_mtim.tv_sec!=modified.tv_sec || info.st_mtim.tv_nsec!=modified.tv_nsec || !current.valid)) {
            modified=info.st_mtim;
            const auto next=read(path);
            if (next.valid) {
                static const auto setLimit=engine<void(*)(int)>("UnityEngine.QualitySettings::set_masterTextureLimit");
                if (setLimit && (first || next.textureSkip!=current.textureSkip)) setLimit(next.textureSkip);
                setLinuxSupersample(next.supersample);
                // The launcher's arguments sized the first window; only a change is applied here.
                if (!first && current.valid && (next.width!=current.width || next.height!=current.height || next.mode!=current.mode)) {
                    static const auto setSize=engine<void(*)(int,int,int,int)>("UnityEngine.Screen::SetResolution");
                    int width=next.width,height=next.height;
                    if ((!width || !height) && desktop) { int size[3]{}; desktop(size); width=size[0]; height=size[1]; }
                    if (setSize && width>0 && height>0) setSize(width,height,next.mode,0);
                }
                hdr::updateLevels(next.levels);
                // The start's HDR and upscaler came with the environment; a save changes them here.
                if (!first && current.valid) {
                    if (hdr::available && next.hdr!=current.hdr) hdr::show(next.hdr);
                    if (next.upscale>=0 && next.upscale!=current.upscale) setLinuxUpscale(next.upscale);
                }
                current=next; first=false;
            }
        }
        if(current.valid) {
            displaySync=desktop_pacing::sync(current.fps,desktop,current.vsync);
            heldLimit=desktop_pacing::ownLimit(current.fps,desktop_pacing::refreshRate(desktop),current.vsync);
            desktop_pacing::rate=current.fps;
        }
    }
    // The game sets its own rate as scenes change, so the chosen one is kept each frame.
    if (current.valid && current.fps && target && setTarget) {
        if (vsync && setVsync && vsync()!=displaySync) setVsync(displaySync);
        const int previous=target();
        if (previous!=current.fps) setTarget(current.fps);
        linux_frame_rate::apply(current.fps,previous);
    }
    static const load_gc::Api gc{il2cpp_gc_is_disabled,il2cpp_gc_is_incremental,
        il2cpp_gc_get_used_size,il2cpp_gc_get_heap_size,il2cpp_gc_collect};
    load_gc::policy.frame(current.valid?current.fps:0,bunker::windows::frame_rate::ReducedGraphics,gc);
    followDisplayRate(current.valid?current.fps:0);
    if (current.valid) {
        applyFieldStep(current.fps);
        applyShadows(current.shadows);
        // F11 shows and hides the overlay until the game closes or Display is saved: in the corner Display
        // chose, or the last one shown, or the top left.
        static int saved=-1,shown=0,last=0;
        if (current.frameStats!=saved) saved=shown=current.frameStats;
        if (shown) last=shown;
        static const auto keyDown=engine<uint8_t(*)(int)>("UnityEngine.Input::GetKeyDownInt");
        if (keyDown && keyDown(292)) shown=shown ? 0 : last ? last : 1;  // F11
        frameStats(shown);
    }
    static desktop_pacing::Limit limit;
    desktop_pacing::hold(limit,heldLimit,[](double ms) { std::this_thread::sleep_for(std::chrono::duration<double,std::milli>(ms)); });
}
