package main

import (
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"
)

func TestPreviousWindowSize(t *testing.T) {
	original := displayMode
	displayMode = func() (int, int, int) { return 1920, 1080, 60 }
	t.Cleanup(func() { displayMode = original })
	data := t.TempDir()
	if size, max := previousWindowSize(data); size != "" || max {
		t.Fatalf("fresh install returned %q, maximized %v", size, max)
	}
	for _, tc := range []struct {
		file, want string
		maximized  bool
	}{
		{"1438 778 0", "1438x778", false},
		{"1190 702 1", "1190x702", true},
		{"3840 2160 0", "1920x1080", false},
		{"1400 0 0", "", false},
		{"1400 800 2", "", false},
		{"1400", "", false},
	} {
		if err := os.WriteFile(filepath.Join(data, "window-size"), []byte(tc.file), 0600); err != nil {
			t.Fatal(err)
		}
		if size, max := previousWindowSize(data); size != tc.want || max != tc.maximized {
			t.Errorf("read %q as %q, maximized %v", tc.file, size, max)
		}
	}
}

// The game runs inside the launcher's window. A new installation has no size for it yet, so the
// chosen resolution goes along; a size the player gave it stays.
func TestWindowLine(t *testing.T) {
	original := displayMode
	displayMode = func() (int, int, int) { return 3840, 2160, 60 }
	t.Cleanup(func() { displayMode = original })
	data := t.TempDir()
	line := func(conf string) string { return windowLine(data, desktopDisplay(conf, "", "", displayMode)) }
	for conf, want := range map[string]string{
		"": "windowed 1920 1080", "resolution=1440": "windowed 2560 1440", "window_mode=exclusive": "windowed 1920 1080",
		"window_mode=borderless\nresolution=720": "borderless 1280 720",
	} {
		if got := line(conf); got != want {
			t.Errorf("new installation with %q: %q, not %q", conf, got, want)
		}
	}
	if err := os.WriteFile(filepath.Join(data, "window-size"), []byte("1438 778 0\n"), 0600); err != nil {
		t.Fatal(err)
	}
	for conf, want := range map[string]string{"": "windowed", "resolution=1440": "windowed", "window_mode=borderless": "borderless"} {
		if got := line(conf); got != want {
			t.Errorf("with a saved size and %q: %q, not %q", conf, got, want)
		}
	}
}

func TestBunkerDisplay(t *testing.T) {
	mode := func() (int, int, int) { return 3840, 2160, 120 }
	for _, tc := range []struct{ conf, fps, size, wantFPS, wantSize, skip string }{
		{"", "", "", "144", "1920x1080", ""},
		{"", "165", "", "165", "1920x1080", ""},
		{"resolution=default", "", "", "144", "1920x1080", ""},
		{"fps=max\r\nresolution=native\r\ntextures=half", "", "", "120", "3840x2160", "1"},
		{"fps=60\nresolution=540\ntextures=quarter", "", "", "60", "960x540", "2"},
		{"fps=60\nresolution=540", "game", "2560x1440", "game", "2560x1440", ""},
		{"resolution=720", "", "", "144", "1280x720", ""},
		{"resolution=900", "", "", "144", "1600x900", ""},
		{"fps=165\nresolution=2160", "", "", "165", "3840x2160", ""},
		{"fps=1000\nresolution=1080", "", "", "1000", "1920x1080", ""},
		{"fps=bad\nresolution=bad\ntextures=bad", "", "", "144", "1920x1080", ""},
	} {
		d := desktopDisplay(tc.conf+"\nshadows=off\nbloom=off\nidle=on", tc.fps, tc.size, mode)
		if d.fps != tc.wantFPS || d.size != tc.wantSize || d.textureSkip != tc.skip || d.effectsOff != 5 || !d.idle || d.vsync {
			t.Errorf("settings %q, flags %q %q: got %+v", tc.conf, tc.fps, tc.size, d)
		}
	}
	// 1080p is the default on a larger screen, the whole screen on a smaller one, and 1920x1080 when the screen is unknown.
	if d := desktopDisplay("", "", "", func() (int, int, int) { return 1366, 768, 60 }); d.size != "1366x768" {
		t.Errorf("default on a 1366x768 screen: %s", d.size)
	}
	if d := desktopDisplay("", "", "", func() (int, int, int) { return 0, 0, 0 }); d.size != "1920x1080" {
		t.Errorf("default on an unknown screen: %s", d.size)
	}
	// What the running player is sent on a save (live-display.h).
	live := desktopDisplay("fps=144\nvsync=on\nidle=on\nshadows=off\nbloom=off\ntextures=quarter", "", "", mode)
	if word := live.liveMessage(); word != 144|5<<10|1<<13|1<<14|3<<16 {
		t.Errorf("live message %#x", word)
	}
	if word := desktopDisplay("fps=1000\nhdr=on\nrenderer=gpu", "", "", mode).liveMessage(); word != 1000|1<<15|1<<16 {
		t.Errorf("live message with HDR %#x", word)
	}
	if word := desktopDisplay("", "game", "", mode).liveMessage(); word != 1<<16 {
		t.Errorf("live message at the game's own rate %#x", word)
	}
	// A renderer, graphics card or texture compression saved while the game runs needs the game restarted; nothing else does.
	gpu := desktopDisplay("renderer=gpu", "", "", mode)
	for conf, want := range map[string]string{
		"renderer=gpu": "", "renderer=gpu\nhdr=on\nupscale=dlss\nfps=30": "",
		"renderer=software":                     "The renderer changes when the game restarts.",
		"renderer=gpu\ngpu=10de:2684":           "The graphics card changes when the game restarts.",
		"renderer=gpu\ntexture_compression=off": "Texture compression changes when the game restarts.",
		"renderer=gpu\ntexture_compression=on":  "",
	} {
		got := ""
		if err := restartFor(gpu, desktopDisplay(conf, "", "", mode)); err != nil {
			got = err.Error()
		}
		if got != want {
			t.Errorf("%q: %q, not %q", conf, got, want)
		}
	}
	// The upscaling settings for the running player (fsr31-live.h).
	for conf, want := range map[string]uintptr{
		"": 1<<2 | 20<<5, "upscale=fsr31\nfsr_quality=3\nfsr_sharpness=45": 1 | 3<<2 | 45<<5,
		"upscale=fsr4\nfsr_quality=0\nfsr_sharpness=0": 2, "upscale=dlss": 3 | 1<<2 | 20<<5,
		"supersample=150": 1<<2 | 20<<5 | 1<<12, "supersample=200": 1<<2 | 20<<5 | 2<<12,
	} {
		if word := desktopDisplay(conf, "", "", mode).upscaleMessage(); word != want {
			t.Errorf("%q: upscale message %#x, not %#x", conf, word, want)
		}
	}
	// A player without the upscaler plugin takes upscaling only at its next start; everything else is taken at once.
	plain, hdr := desktopDisplay("renderer=gpu", "", "", mode), desktopDisplay("hdr=on\nrenderer=gpu", "", "", mode)
	if restartNote(plain, plain) != nil || restartNote(hdr, plain) != nil || restartNote(plain, hdr) != nil || restartNote(plain, live) != nil ||
		restartNote(plain, desktopDisplay("fsr_quality=4\nfsr_sharpness=90", "", "", mode)) != nil {
		t.Error("a save that the running game takes has no note")
	}
	for _, conf := range []string{"upscale=dlss", "supersample=150"} {
		if err := restartNote(plain, desktopDisplay(conf, "", "", mode)); err == nil || err.Error() != "Upscaling changes the next time the game starts." {
			t.Errorf("%q without the plugin: %v", conf, err)
		}
	}
	if restartNote(desktopDisplay("upscale=dlss", "", "", mode), desktopDisplay("upscale=dlss\nfsr_quality=3", "", "", mode)) == nil {
		t.Error("another quality without the plugin has a note")
	}
	if !desktopDisplay("vsync=on", "", "", mode).vsync || desktopDisplay("vsync=off", "", "", mode).vsync {
		t.Error("vsync is on only when the file says so")
	}
}

func TestFrameRateOverlay(t *testing.T) {
	t.Setenv("REINCOMP_FRAME_OVERLAY", "")
	mode := func() (int, int, int) { return 1920, 1080, 60 }
	for value, corner := range map[string]int{"": 0, "off": 0, "on": 0, "top_left": 1, "top_right": 2, "bottom_left": 3, "bottom_right": 4} {
		display := desktopDisplay("frame_stats="+value, "", "", mode)
		if display.frameStats != corner {
			t.Errorf("%q: corner %d, want %d", value, display.frameStats, corner)
		}
		cmd, err := desktopCommand("game", "root", t.TempDir(), display, display.size)
		if err != nil {
			t.Fatal(err)
		}
		given := strings.Contains(strings.Join(cmd.Env, "\n"), fmt.Sprintf("REINCOMP_FRAME_OVERLAY=%d", corner))
		if given != (corner != 0) {
			t.Errorf("%q: the player was told %v", value, given)
		}
	}
}

func TestDesktopWindowModes(t *testing.T) {
	t.Setenv("REINCOMP_NATIVE_FULLSCREEN", "")
	t.Setenv("REINCOMP_EXCLUSIVE_SIZE", "")
	for _, value := range []string{"", "windowed", "borderless", "exclusive", "invalid"} {
		display := desktopDisplay("resolution=native\nwindow_mode="+value, "", "", func() (int, int, int) { return 1920, 1080, 60 })
		want := value
		if value == "" || value == "invalid" {
			want = "windowed"
		}
		if display.windowMode != want {
			t.Fatalf("window mode %q parsed as %q", value, display.windowMode)
		}
		cmd, err := desktopCommand("player.exe", ".", ".", display, "1200x700")
		if err != nil {
			t.Fatal(err)
		}
		args := strings.Join(cmd.Args, " ")
		env := strings.Join(cmd.Env, "\n")
		if !strings.Contains(args, "-screen-fullscreen 0") || !strings.Contains(args, "-screen-width 1200") ||
			strings.Contains(env, "REINCOMP_EXCLUSIVE_SIZE=native") != (value == "exclusive") ||
			strings.Contains(env, "REINCOMP_NATIVE_FULLSCREEN=1") != (value == "borderless") {
			t.Errorf("window mode %q produced %s", value, args)
		}
	}
}

func TestDesktopUpscalers(t *testing.T) {
	t.Setenv("REINCOMP_FSR31", "")
	t.Setenv("REINCOMP_UPSCALER", "")
	mode := func() (int, int, int) { return 1920, 1080, 60 }
	for _, tc := range []struct{ value, want string }{
		{"off", "off"}, {"", "off"}, {"fsr31", "fsr31"}, {"fsr4", "fsr4"}, {"dlss", "dlss"}, {"xess", "off"},
	} {
		display := desktopDisplay("upscale="+tc.value+"\nfsr_quality=3", "", "", mode)
		cmd, err := desktopCommand("player.exe", ".", ".", display, "1200x700")
		if err != nil {
			t.Fatal(err)
		}
		env := strings.Join(cmd.Env, "\n")
		// The plugin is loaded at every start on a graphics card: a save can turn upscaling on later.
		loaded := strings.Contains(env, "REINCOMP_FSR31=1")
		if !loaded || !strings.Contains(env, "REINCOMP_UPSCALER="+tc.want+"\n") || !strings.Contains(env, "REINCOMP_FSR_QUALITY=3") {
			t.Errorf("upscale=%q gave plugin %v and environment %q", tc.value, loaded, env)
		}
	}
}

func TestDesktopGraphicsCard(t *testing.T) {
	t.Setenv("REINCOMP_GPU", "")
	mode := func() (int, int, int) { return 1920, 1080, 60 }
	for conf, want := range map[string]string{
		"": "", "gpu=10de:2684": "10de:2684", "gpu=": "", "gpu=radeon": "", "gpu=1002:164e\nrenderer=software": "",
	} {
		cmd, err := desktopCommand("player.exe", ".", ".", desktopDisplay(conf, "", "", mode), "1200x700")
		if err != nil {
			t.Fatal(err)
		}
		if env := "\n" + strings.Join(cmd.Environ(), "\n") + "\n"; !strings.Contains(env, "\nREINCOMP_GPU="+want+"\n") {
			t.Errorf("%q: not REINCOMP_GPU=%s in %q", conf, want, env)
		}
	}
}

// Supersampling draws the scene larger than the window and shrinks it: the
// plugin is loaded for it without an upscaler. An upscaler chosen or software
// rendering leaves it out (they draw smaller, or on the CPU).
func TestDesktopSupersampling(t *testing.T) {
	t.Setenv("REINCOMP_FSR31", "")
	t.Setenv("REINCOMP_SUPERSAMPLE", "")
	mode := func() (int, int, int) { return 1920, 1080, 60 }
	for _, tc := range []struct {
		conf string
		want string // REINCOMP_SUPERSAMPLE, "" when it is off
	}{
		{"supersample=150", "150"}, {"supersample=200", "200"}, {"supersample=off", ""}, {"", ""}, {"supersample=300", ""},
		{"supersample=200\nupscale=dlss", ""}, {"supersample=200\nrenderer=software", ""},
	} {
		display := desktopDisplay(tc.conf, "", "", mode)
		cmd, err := desktopCommand("player.exe", ".", ".", display, "1200x700")
		if err != nil {
			t.Fatal(err)
		}
		env := "\n" + strings.Join(cmd.Env, "\n") + "\n"
		if got := strings.Contains(env, "\nREINCOMP_SUPERSAMPLE="+tc.want+"\n"); tc.want != "" && !got {
			t.Errorf("%q: no REINCOMP_SUPERSAMPLE=%s in %q", tc.conf, tc.want, env)
		}
		if tc.want == "" && strings.Contains(env, "\nREINCOMP_SUPERSAMPLE=1") || tc.want == "" && strings.Contains(env, "\nREINCOMP_SUPERSAMPLE=2") {
			t.Errorf("%q: supersampling set in %q", tc.conf, env)
		}
		if tc.want != "" && (!strings.Contains(env, "\nREINCOMP_FSR31=1\n") || !strings.Contains(env, "\nREINCOMP_UPSCALER=off\n")) {
			t.Errorf("%q: the plugin must load with the upscaler off: %q", tc.conf, env)
		}
	}
}

func TestDesktopShadows(t *testing.T) {
	t.Setenv("REINCOMP_BENCHMARK_HIGHEST", "")
	t.Setenv("REINCOMP_SCENE_SHADOWS", "")
	mode := func() (int, int, int) { return 1920, 1080, 60 }
	for _, tc := range []struct{ conf, want string }{
		{"", "0,100,0"},
		{"shadow_map=8192\nshadow_strength=151\nshadow_detail=-1", "0,100,0"},
		{"shadow_map=2048\nshadow_strength=115\nshadow_detail=30", "2048,115,30"},
		{"hdr=on\nshadow_map=4096\nshadow_strength=150\nshadow_detail=100", "4096,150,100"},
		{"renderer=software\nshadow_map=2048\nshadow_strength=0\nshadow_detail=10", "2048,0,10"},
		{"shadows=off\nshadow_map=4096\nshadow_strength=115\nshadow_detail=42", "0,0,42"},
	} {
		display := desktopDisplay(tc.conf, "", "", mode)
		cmd, err := desktopCommand("player", "game", "data", display, display.size)
		if err != nil {
			t.Fatal(err)
		}
		if !strings.Contains("\n"+strings.Join(cmd.Env, "\n")+"\n", "\nREINCOMP_SCENE_SHADOWS="+tc.want+"\n") {
			t.Errorf("shadow settings for %q did not produce %q", tc.conf, tc.want)
		}
	}
}

func TestDesktopHDR(t *testing.T) {
	t.Setenv("REINCOMP_HDR", "")
	mode := func() (int, int, int) { return 1920, 1080, 60 }
	for _, tc := range []struct{ conf, want string }{
		{"", ""}, {"hdr=off", ""}, {"hdr=invalid", ""}, {"hdr=on\nrenderer=software", ""},
		{"hdr=on", "400,160,140,100,0,0,100,100"},
		{"hdr=on\nhdr_peak=399\nhdr_paper=401\nhdr_ui=-1\nhdr_color=201\nhdr_hue=-181\nhdr_warmth=101\nhdr_contrast=49\nhdr_midtones=151", "400,160,140,100,0,0,100,100"},
		{"hdr=on\nhdr_peak=1450\nhdr_paper=200\nhdr_ui=120", "1450,200,120,100,0,0,100,100"},
		{"hdr=on\nhdr_peak=900\nhdr_paper=260\nhdr_ui=210\nhdr_color=125", "900,260,210,125,0,0,100,100"},
		{"hdr=on\nhdr_color=0\nhdr_hue=-180\nhdr_warmth=-100\nhdr_contrast=50\nhdr_midtones=150", "400,160,140,0,-180,-100,50,150"},
		{"hdr=on\nhdr_color=200\nhdr_hue=180\nhdr_warmth=100\nhdr_contrast=150\nhdr_midtones=50", "400,160,140,200,180,100,150,50"},
	} {
		display := desktopDisplay(tc.conf+"\nupscale=dlss", "", "", mode)
		cmd, err := desktopCommand("player.exe", ".", ".", display, "1280x720")
		if err != nil {
			t.Fatal(err)
		}
		var actual string
		for _, pair := range cmd.Environ() {
			if value, ok := strings.CutPrefix(pair, "REINCOMP_HDR="); ok {
				actual = value
			}
		}
		if actual != tc.want || (tc.want != "" && display.upscaler != "dlss") {
			t.Errorf("%q gave HDR %q, upscaler %q", tc.conf, actual, display.upscaler)
		}
	}
}

func TestRegistrySettingsMoveOnce(t *testing.T) {
	imports := func(data string) bool {
		cmd, err := desktopCommand("player.exe", ".", data, displaySettings{size: "1280x720", fps: "60"}, "1280x720")
		if err != nil {
			t.Fatal(err)
		}
		return slices.Contains(cmd.Env, "REINCOMP_PREFS_IMPORT=1")
	}
	fresh := t.TempDir()
	if imports(fresh) {
		t.Fatal("A new installation took the registry's settings")
	}
	for _, played := range []string{"player.log", "previous/player.log", "window-size"} {
		data := t.TempDir()
		write(t, filepath.Join(data, played), "x", 0o644)
		if !imports(data) {
			t.Fatalf("An installation with %s left its settings in the registry", played)
		}
		if err := os.Mkdir(filepath.Join(data, "prefs"), 0o755); err != nil {
			t.Fatal(err)
		}
		if imports(data) {
			t.Fatalf("An installation with %s and its own settings took the registry's again", played)
		}
	}
}
