package main

import (
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
)

// A normal launch in a fresh installation starts in a 1080p window (smaller on a smaller screen).
// Explicit command-line choices override the corresponding saved choice.
type displaySettings struct {
	fps, size, textureSkip                  string
	effectsOff                              int
	idle                                    bool
	windowMode                              string
	nativeResolution                        bool
	nativeSizeUnknown                       bool
	gpu                                     string // the chosen graphics card's PCI vendor and device, "" for Automatic
	upscaler                                string // "", "fsr31", "fsr4" or "dlss"
	fsrQuality, sharpness                   int
	supersample                             int // percent of the window's size the scene is drawn at (150 or 200), 0 for off
	hdr                                     bool
	hdrPeak, hdrPaper, hdrUI                int
	hdrColor, hdrHue, hdrWarmth             int
	hdrContrast, hdrMidtones                int
	shadowMap, shadowStrength, shadowDetail int
	frameStats                              int  // the corner of Bunker's frame rate overlay (frame_stats.h), 0 for off
	shadersOff                              bool // the game starts without preparing its shaders (shaders.go)
	vsync                                   bool // frames wait for the screen: no tearing, and no more than its refresh rate
	rgba32Textures                          bool // converted textures stay uncompressed (desktop_bundles.py, texture-cache.h)
	software                                bool // Mesa's llvmpipe on the CPU (renderer.go)
	startCrashes                            int  // the crashes in a row before this start (renderer.go)
}

// A graphics card as the Display page saves it (desktop_display.py): 10de:2684.
var gpuID = regexp.MustCompile("^[0-9a-f]{4}:[0-9a-f]{4}$")

// Display's Unlimited: the most the players take.
const unlimitedFPS = "1000"

// displayValues are the settings in display.conf's text. The last of two wins.
func displayValues(conf string) map[string]string {
	settings := make(map[string]string)
	for _, line := range strings.Split(conf, "\n") {
		if k, v, ok := strings.Cut(line, "="); ok {
			settings[strings.TrimSpace(k)] = strings.TrimSpace(v)
		}
	}
	return settings
}

func desktopDisplay(conf, fps, size string, mode func() (int, int, int)) displaySettings {
	deck := os.Getenv("REINCOMP_DECK")
	if deck == "" {
		deck = os.Getenv("SteamDeck")
	}
	// The display file and explicit command-line overrides still win.
	if deck == "1" {
		conf = "fps=max\nresolution=720\n" + conf
	}
	settings := displayValues(conf)
	windowMode := settings["window_mode"]
	if windowMode != "borderless" && windowMode != "exclusive" {
		windowMode = "windowed"
	}
	nativeResolution := size == "" && settings["resolution"] == "native"
	var width, height, hz int
	if (fps == "" && settings["fps"] == "max") || size == "" {
		width, height, hz = mode()
	}
	if fps == "" {
		switch value := settings["fps"]; value {
		case "30", "60", "90", "120", "144", "165", unlimitedFPS:
			fps = value
		case "max":
			if hz > 1 {
				fps = strconv.Itoa(min(hz, 240))
			}
		}
		if fps == "" {
			fps = "144"
			if deck == "1" {
				fps = "60"
			}
		}
	}
	if size == "" {
		// 1080p unless another size is chosen. Display files from before 1.11 may say "default",
		// which was a 1600x900 window.
		size = "1920x1080"
		if deck == "1" && settings["resolution"] == "720" {
			size = "1280x720"
		}
		if width > 0 && height > 0 {
			switch value := settings["resolution"]; value {
			case "native":
				size = fmt.Sprintf("%dx%d", width, height)
			default:
				switch value {
				case "540", "640", "720", "900", "1080", "1440", "2160":
				default:
					value = "1080"
				}
				edge, _ := strconv.Atoi(value)
				short := min(width, height)
				edge = min(short, edge)
				size = fmt.Sprintf("%dx%d", (width*edge+short/2)/short, (height*edge+short/2)/short)
			}
		}
	}
	var effectsOff int
	for bit, name := range []string{"shadows", "reflections", "bloom"} {
		if settings[name] == "off" {
			effectsOff |= 1 << bit
		}
	}
	integer := func(key string, fallback, minimum, maximum int) int {
		value, err := strconv.Atoi(settings[key])
		if err != nil || value < minimum || value > maximum {
			return fallback
		}
		return value
	}
	// The upscalers run on the GPU through Vulkan, which software rendering avoids.
	software := settings["renderer"] == "software"
	upscaler := map[string]string{"fsr31": "fsr31", "fsr4": "fsr4", "dlss": "dlss"}[settings["upscale"]]
	if software {
		upscaler = ""
	}
	gpu := settings["gpu"]
	if software || !gpuID.MatchString(gpu) {
		gpu = ""
	}
	// Supersampling draws the scene larger than the window and shrinks it. An upscaler draws it
	// smaller, and software rendering has no time to spare: either leaves it out.
	supersample := map[string]int{"150": 150, "200": 200}[settings["supersample"]]
	if software || upscaler != "" {
		supersample = 0
	}
	frameStats := map[string]int{"top_left": 1, "top_right": 2, "bottom_left": 3, "bottom_right": 4}[settings["frame_stats"]]
	shadowMap := map[string]int{"2048": 2048, "4096": 4096}[settings["shadow_map"]]
	shadowStrength := integer("shadow_strength", 100, 0, 150)
	if effectsOff&1 != 0 {
		// Keep dark detail independent of the switch for cast shadows.
		shadowMap, shadowStrength = 0, 0
	}
	return displaySettings{fps: fps, size: size, textureSkip: map[string]string{"half": "1", "quarter": "2"}[settings["textures"]],
		effectsOff: effectsOff, idle: settings["idle"] == "on", windowMode: windowMode, nativeResolution: nativeResolution,
		nativeSizeUnknown: nativeResolution && (width == 0 || height == 0), upscaler: upscaler,
		fsrQuality: integer("fsr_quality", 1, 0, 4), sharpness: integer("fsr_sharpness", 20, 0, 100), supersample: supersample, software: software, gpu: gpu, frameStats: frameStats,
		shadowMap: shadowMap, shadowStrength: shadowStrength, shadowDetail: integer("shadow_detail", 0, 0, 100),
		hdr: !software && settings["hdr"] == "on", hdrPeak: integer("hdr_peak", 400, 400, 4000),
		hdrPaper: integer("hdr_paper", 160, 80, 400), hdrUI: integer("hdr_ui", 140, 80, 400),
		hdrColor: integer("hdr_color", 100, 0, 200), hdrHue: integer("hdr_hue", 0, -180, 180),
		hdrWarmth: integer("hdr_warmth", 0, -100, 100), hdrContrast: integer("hdr_contrast", 100, 50, 150),
		hdrMidtones: integer("hdr_midtones", 100, 50, 150), shadersOff: settings["shaders"] == "off",
		vsync: settings["vsync"] == "on", rgba32Textures: settings["texture_compression"] == "off"}
}

// The launcher and its save commands can also be built on a non-Windows host.
var displayMode = func() (int, int, int) { return 0, 0, 0 }

func previousWindowSize(data string) (string, bool) {
	contents, err := os.ReadFile(filepath.Join(data, "window-size"))
	if err != nil {
		return "", false
	}
	var width, height, maximized int
	if n, err := fmt.Sscan(string(contents), &width, &height, &maximized); err != nil || n != 3 ||
		width < 1 || height < 1 || width > 32767 || height > 32767 || (maximized != 0 && maximized != 1) {
		return "", false
	}
	screenW, screenH, _ := displayMode()
	if screenW > 0 && screenH > 0 {
		width, height = min(width, screenW), min(height, screenH)
	}
	return fmt.Sprintf("%dx%d", width, height), maximized == 1
}

// windowLine tells the launcher's window how to show the game, which runs inside it. In a
// new installation the player has not given that window a size yet, so the chosen
// resolution goes along (FirstGame in build/native_player/window-size.h).
func windowLine(data string, display displaySettings) string {
	line := "windowed"
	if display.windowMode == "borderless" {
		line = "borderless"
	}
	if size, _ := previousWindowSize(data); size == "" {
		if width, height, err := renderDimensions(display.size); err == nil {
			line += " " + width + " " + height
		}
	}
	return line
}

// savedDisplay reads Bunker Display. With software, the game draws on the CPU
// whatever is chosen there (startRenderer).
func savedDisplay(data, fps, render string, software bool) (displaySettings, error) {
	conf, err := os.ReadFile(filepath.Join(data, "pods", "display.conf"))
	if err != nil && !errors.Is(err, os.ErrNotExist) {
		return displaySettings{}, fmt.Errorf("read Bunker Display: %w", err)
	}
	if software {
		conf = append(conf, "\nrenderer=software"...)
	}
	return desktopDisplay(string(conf), fps, render, displayMode), nil
}

func (display displaySettings) colorProfile() string {
	return fmt.Sprintf("%d,%d,%d,%d,%d,%d,%d,%d", display.hdrPeak, display.hdrPaper, display.hdrUI,
		display.hdrColor, display.hdrHue, display.hdrWarmth, display.hdrContrast, display.hdrMidtones)
}

// liveMessage packs what a save changes in the running Windows player beyond
// its window and colors: the frame limit (0 for the game's own), effects, idle
// pacing, V-Sync, HDR on or off and textures. Matches live_display::Settings
// in build/native_player/live-display.h.
func (display displaySettings) liveMessage() uintptr {
	fps, _ := strconv.Atoi(display.fps) // "game" is 0
	if fps < 0 || fps > 1000 {
		fps = 0
	}
	skip, _ := strconv.Atoi(display.textureSkip)
	word := uintptr(fps) | uintptr(display.effectsOff&7)<<10 | uintptr(skip+1)<<16
	for bit, on := range map[uint]bool{13: display.idle, 14: display.vsync, 15: display.hdr && !display.software} {
		if on {
			word |= 1 << bit
		}
	}
	return word
}

// displayNote is what a save could not change in the running game. The
// Display page shows it after "Saved."
type displayNote string

func (note displayNote) Error() string { return string(note) }

// upscaleMessage packs the upscaler, its quality and sharpness, and
// supersampling for the running Windows player. Matches fsr31::live::Config
// in build/native_player/fsr31-live.h.
func (display displaySettings) upscaleMessage() uintptr {
	mode := map[string]uintptr{"fsr31": 1, "fsr4": 2, "dlss": 3}[display.upscaler]
	scale := map[int]uintptr{150: 1, 200: 2}[display.supersample]
	return mode | uintptr(display.fsrQuality&7)<<2 | uintptr(display.sharpness&127)<<5 | scale<<12
}

// restartNeeded is a saved renderer, graphics card or texture compression. A game
// process keeps the graphics driver and the converted cache it started with, so the Display page offers to restart the
// game (the launcher's /restart).
type restartNeeded string

func (text restartNeeded) Error() string { return string(text) }

// restartFor compares what Display asked for when the game started with what
// it asks for now.
func restartFor(asked, saved displaySettings) error {
	if saved.software != asked.software {
		return restartNeeded("The renderer changes when the game restarts.")
	}
	if saved.gpu != asked.gpu {
		return restartNeeded("The graphics card changes when the game restarts.")
	}
	if saved.rgba32Textures != asked.rgba32Textures {
		return restartNeeded("Texture compression changes when the game restarts.")
	}
	return nil
}

// errUpscalingWaits is a running player without the upscaler plugin: it
// started on the CPU, or the plugin could not be loaded.
var errUpscalingWaits = errors.New("the running game has no upscaler plugin")

// restartNote names what such a player takes only at its next start.
func restartNote(started, saved displaySettings) error {
	if saved.upscaler == started.upscaler && saved.supersample == started.supersample &&
		(saved.upscaler == "" || (saved.fsrQuality == started.fsrQuality && saved.sharpness == started.sharpness)) {
		return nil
	}
	return displayNote("Upscaling changes the next time the game starts.")
}

func (display displaySettings) colorEnvironment() string {
	if display.hdr && !display.software {
		return "REINCOMP_HDR=" + display.colorProfile()
	}
	return "REINCOMP_SCENE_COLOR=" + display.colorProfile()
}

// registrySettings reports an installation that was played while the game's
// settings were still in the Windows registry and has not moved them into its
// own prefs folder yet. The player then takes them over once. A new
// installation starts without them, so another one's settings stay out of it.
func registrySettings(data string) bool {
	if _, err := os.Stat(filepath.Join(data, "prefs")); err == nil {
		return false
	}
	for _, played := range []string{"player.log", filepath.Join(previousRun, "player.log"), "window-size"} {
		if _, err := os.Stat(filepath.Join(data, played)); err == nil {
			return true
		}
	}
	return false
}

func desktopCommand(game, root, data string, display displaySettings, windowSize string) (*exec.Cmd, error) {
	width, height, err := renderDimensions(windowSize)
	if err != nil {
		return nil, err
	}
	cmd := exec.Command(game, "-force-glcore45", "-screen-width", width, "-screen-height", height, "-screen-fullscreen", "0",
		"-logFile", filepath.Join(data, "player.log"))
	cmd.Env = append(os.Environ(), "REINCOMP_NATIVE_CHECKPOINT=1", "REINCOMP_DESKTOP_BUNDLES=1",
		"REINCOMP_INTERACTIVE_WINDOW=1", "REINCOMP_WINDOW_WIDTH="+width, "REINCOMP_WINDOW_HEIGHT="+height,
		"REINCOMP_INSTALL_ROOT="+root, "REINCOMP_PLAYER_DATA="+data, "REINCOMP_TARGET_FPS="+display.fps)
	if registrySettings(data) {
		cmd.Env = append(cmd.Env, "REINCOMP_PREFS_IMPORT=1")
	}
	if os.Getenv("REINCOMP_BENCHMARK_HIGHEST") != "1" {
		cmd.Env = append(cmd.Env, fmt.Sprintf("REINCOMP_SCENE_SHADOWS=%d,%d,%d",
			display.shadowMap, display.shadowStrength, display.shadowDetail))
		if display.textureSkip != "" {
			cmd.Args = append(cmd.Args, "-texture-mipmap-skip-level", display.textureSkip)
		}
		if display.effectsOff != 0 {
			cmd.Env = append(cmd.Env, "REINCOMP_BUNKER_EFFECTS_OFF="+strconv.Itoa(display.effectsOff))
		}
		if display.idle {
			cmd.Env = append(cmd.Env, "REINCOMP_BUNKER_IDLE=1")
		}
		if display.frameStats != 0 {
			cmd.Env = append(cmd.Env, "REINCOMP_FRAME_OVERLAY="+strconv.Itoa(display.frameStats))
		}
	}
	if display.fps != "game" {
		limit, err := strconv.Atoi(display.fps)
		if err != nil || limit < 1 || limit > 1000 {
			return nil, fmt.Errorf("invalid frame rate %q (use game or 1 to 1000)", display.fps)
		}
		if limit > 120 && limit <= 165 {
			cmd.Env = append(cmd.Env, "REINCOMP_NATIVE_PRESENT_RATE="+display.fps)
		}
	}
	if display.vsync {
		cmd.Env = append(cmd.Env, "REINCOMP_VSYNC=1")
	}
	if display.rgba32Textures {
		cmd.Env = append(cmd.Env, "REINCOMP_TEXTURES=rgba32") // texture-cache.h, desktop_bundles.py
	}
	if display.windowMode == "borderless" {
		cmd.Env = append(cmd.Env, "REINCOMP_NATIVE_FULLSCREEN=1")
	}
	if display.windowMode == "exclusive" {
		size := display.size
		if display.nativeResolution {
			size = "native"
		}
		cmd.Env = append(cmd.Env, "REINCOMP_EXCLUSIVE_SIZE="+size)
	}
	if display.software {
		cmd.Env = append(cmd.Env, softwareEnvironment(false)...)
	}
	if display.gpu != "" {
		cmd.Env = append(cmd.Env, "REINCOMP_GPU="+display.gpu) // gpu-choice.h
	}
	cmd.Env = append(cmd.Env, display.colorEnvironment())
	if !display.software {
		// REINCOMP_FSR31 loads the upscaler plugin; REINCOMP_UPSCALER picks FSR 3.1, FSR 4 or DLSS in it, or
		// "off". It is loaded at every start on a graphics card, so that a save of the Display page can
		// turn upscaling or supersampling on while the game runs (upscaleMessage).
		upscaler := display.upscaler
		if upscaler == "" {
			upscaler = "off"
		}
		cmd.Env = append(cmd.Env, "REINCOMP_FSR31=1", "REINCOMP_UPSCALER="+upscaler, "REINCOMP_FSR_QUALITY="+strconv.Itoa(display.fsrQuality),
			"REINCOMP_FSR_SHARPNESS="+strconv.Itoa(display.sharpness))
		if display.supersample != 0 {
			// The same plugin, with no upscaler: it sets the pipeline's render scale and the final pass's viewport.
			cmd.Env = append(cmd.Env, "REINCOMP_SUPERSAMPLE="+strconv.Itoa(display.supersample))
		}
	}
	return cmd, nil
}
