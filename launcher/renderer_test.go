package main

import (
	"bytes"
	"encoding/json"
	"io"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
)

func TestSoftwareRendererSettings(t *testing.T) {
	t.Setenv("GALLIUM_DRIVER", "")
	mode := func() (int, int, int) { return 1920, 1080, 60 }
	for _, tc := range []struct {
		conf     string
		software bool
		upscaler string
	}{
		{"", false, ""},
		{"renderer=gpu\nupscale=dlss", false, "dlss"},
		{"renderer=bad\nupscale=fsr4", false, "fsr4"},
		// The upscalers need the GPU: Software turns them off but keeps the choice.
		{"renderer=software\nupscale=dlss\nfsr_quality=3", true, ""},
	} {
		display := desktopDisplay(tc.conf, "", "", mode)
		if display.software != tc.software || display.upscaler != tc.upscaler {
			t.Errorf("%q: software %v, upscaler %q", tc.conf, display.software, display.upscaler)
		}
		cmd, err := desktopCommand("player.exe", ".", ".", display, "1200x700")
		if err != nil {
			t.Fatal(err)
		}
		env := strings.Join(cmd.Env, "\n") + "\n"
		if strings.Contains(env, "GALLIUM_DRIVER=llvmpipe\n") != tc.software || strings.Contains(env, "REINCOMP_FSR31=1") == tc.software ||
			(!tc.software && !strings.Contains(env, "REINCOMP_UPSCALER="+map[string]string{"": "off"}[tc.upscaler]+tc.upscaler+"\n")) {
			t.Errorf("%q: player environment %q", tc.conf, env)
		}
		if args := strings.Join(cmd.Args, " "); !strings.Contains(args, "-force-glcore45") {
			t.Errorf("%q: player arguments %q", tc.conf, args)
		}
	}
}

func TestLinuxSoftwareRenderer(t *testing.T) {
	root, _ := linuxInstall(t)
	data := filepath.Join(root, "data")
	mode := func() (int, int, int) { return 1920, 1080, 60 }
	for _, software := range []bool{false, true} {
		conf := "renderer=gpu"
		if software {
			conf = "renderer=software"
		}
		env := strings.Join(linuxCommand("/player/game", root, data, "view", "home", false, desktopDisplay(conf, "", "", mode)).Env, "\n") + "\n"
		for _, name := range []string{"LIBGL_ALWAYS_SOFTWARE=1\n", "GALLIUM_DRIVER=llvmpipe\n", "__GLX_VENDOR_LIBRARY_NAME=mesa\n"} {
			if strings.Contains(env, name) != software {
				t.Errorf("renderer=%v: %q in the environment is %v", software, name, !software)
			}
		}
	}
}

func TestSoftwareRendererPlacement(t *testing.T) {
	game := t.TempDir()
	software := filepath.Join(game, softwareRendererDir)
	write(t, filepath.Join(software, "opengl32.dll"), "mesa opengl32", 0644)
	write(t, filepath.Join(software, "libgallium_wgl.dll"), "mesa gallium", 0644)
	beside := func(name string) string {
		contents, err := os.ReadFile(filepath.Join(game, name))
		if err != nil {
			return ""
		}
		return string(contents)
	}
	if err := placeSoftwareRenderer(game, true); err != nil {
		t.Fatal(err)
	}
	if beside("opengl32.dll") != "mesa opengl32" || beside("libgallium_wgl.dll") != "mesa gallium" {
		t.Fatal("Software did not put Mesa's DLLs beside the player")
	}
	// An update brings another Mesa: the next start uses it.
	write(t, filepath.Join(software, "libgallium_wgl.dll"), "newer gallium", 0644)
	if err := placeSoftwareRenderer(game, true); err != nil || beside("libgallium_wgl.dll") != "newer gallium" {
		t.Fatalf("an updated Mesa was not placed: %v", err)
	}
	// A GPU start removes them, a stray copy left by a closed launcher or an older install included.
	if err := placeSoftwareRenderer(game, false); err != nil {
		t.Fatal(err)
	}
	write(t, filepath.Join(game, "opengl32.dll.part"), "stray", 0644)
	if err := placeSoftwareRenderer(game, false); err != nil {
		t.Fatal(err)
	}
	for _, name := range []string{"opengl32.dll", "libgallium_wgl.dll", "opengl32.dll.part"} {
		if _, err := os.Stat(filepath.Join(game, name)); !os.IsNotExist(err) {
			t.Errorf("%s is still beside the player for a GPU start", name)
		}
	}
	if _, err := os.Stat(filepath.Join(software, "opengl32.dll")); err != nil {
		t.Fatal("removing the placed DLLs removed the shipped ones")
	}
	// Without the shipped DLLs, Software is an error rather than a GPU start.
	os.Remove(filepath.Join(software, "opengl32.dll"))
	if err := placeSoftwareRenderer(game, true); err == nil || !strings.Contains(err.Error(), "Renderer: GPU") {
		t.Fatalf("missing Mesa gave %v", err)
	}
}

// exited runs a process that ends as asked: "quit" (0), "error" (Unity's own
// exit code 1), "crash" (an access violation on Windows, SIGSEGV elsewhere) or
// by the signal named.
func exited(t *testing.T, how string) error {
	t.Helper()
	code, ends := map[string]string{"quit": "0", "error": "1", "crash": "3221225477"}[how]
	if runtime.GOOS == "windows" {
		return exec.Command("cmd", "/c", "exit", code).Run()
	}
	if how == "crash" {
		how, ends = "SEGV", false
	}
	if ends {
		return exec.Command("sh", "-c", "exit "+code).Run()
	}
	return exec.Command("sh", "-c", "kill -s "+how+" $$").Run()
}

func TestPlayerCrashed(t *testing.T) {
	for code, want := range map[int]bool{0: false, 1: false, 255: false, 0xC0000005: true, 0xC0000135: true, 0xCFFFFFFF: true, 0xFFFFFFFF: false} {
		if crashStatus(code) != want {
			t.Errorf("exit code %#x: crash %v", code, !want)
		}
	}
	ends := map[string]bool{"quit": false, "error": false, "crash": true}
	if runtime.GOOS != "windows" {
		for _, crash := range []string{"SEGV", "ABRT", "BUS", "ILL", "FPE", "TRAP"} {
			ends[crash] = true
		}
		// Steam, the system or the player ended the game.
		for _, outside := range []string{"KILL", "TERM", "HUP", "INT"} {
			ends[outside] = false
		}
	}
	for how, want := range ends {
		if got := playerCrashed(exited(t, how)); got != want {
			t.Errorf("%s: crash %v", how, got)
		}
	}
}

func TestStartsAfterCrashes(t *testing.T) {
	const gpu, software, radeon = "GPU", "software", "GPU 1002:164e"
	type start struct{ how, renderer string }
	for name, tc := range map[string]struct {
		conf, after string
		starts      []start
	}{
		"one crash changes nothing": {conf: "fps=60\n", after: "fps=60\n",
			starts: []start{{"crash", gpu}, {"quit", gpu}, {"crash", gpu}, {"quit", gpu}}},
		"after two in a row, one start with Software": {
			starts: []start{{"crash", gpu}, {"crash", gpu}, {"quit", software}, {"quit", gpu}, {"crash", gpu}, {"quit", gpu}}},
		"Software stays until an update when the GPU still crashes": {
			starts: []start{{"crash", gpu}, {"crash", gpu}, {"quit", software}, {"crash", gpu}, {"quit", software}, {"quit", software},
				{"update", ""}, {"crash", gpu}, {"quit", software}, {"quit", software}, {"update", ""}, {"quit", gpu}, {"crash", gpu}, {"quit", gpu}}},
		"not the graphics driver when Software crashes too": {
			starts: []start{{"crash", gpu}, {"crash", gpu}, {"crash", software}, {"crash", gpu}, {"quit", gpu}}},
		"other ends do not count": {
			starts: []start{{"crash", gpu}, {"error", gpu}, {"crash", gpu}, {"crash while playing", gpu}, {"crash", gpu}, {"upscaler crash", gpu}, {"crash", gpu}, {"quit", gpu}}},
		"the launcher was ended with the game": {
			starts: []start{{"crash", gpu}, {"crash", gpu}, {"launcher ended", software}, {"launcher ended", gpu}, {"crash", gpu}, {"quit", gpu}}},
		"chosen Software stays": {conf: "renderer=software\n", after: "renderer=software\n",
			starts: []start{{"quit", software}, {"crash", software}, {"crash", software}, {"update", ""}, {"quit", software}}},
		"1.9.1 chose Software after one crash": {conf: "renderer=software\r\nupscale=dlss\r\nrenderer_reason=start-crash\r\n", after: "upscale=dlss\n",
			starts: []start{{"quit", gpu}, {"crash", gpu}, {"quit", gpu}}},
		"1.9.1 chose Software for a GPU that still crashes": {conf: "renderer=software\nrenderer_reason=start-crash\n", after: "\n",
			starts: []start{{"crash", gpu}, {"quit", software}, {"quit", software}}},
		"a chosen card is given up before the GPU": {conf: "gpu=1002:164e\nfps=60\n", after: "fps=60\ngpu_reason=start-crash\n",
			starts: []start{{"crash", radeon}, {"quit", radeon}, {"crash", radeon}, {"crash", radeon}, {"crash", gpu}, {"crash", gpu}, {"quit", software}, {"quit", gpu}}},
	} {
		t.Run(name, func(t *testing.T) {
			installed := version
			t.Cleanup(func() { version = installed })
			data := t.TempDir()
			conf := filepath.Join(data, "pods", "display.conf")
			if tc.conf != "" {
				write(t, conf, tc.conf, 0644)
			}
			for i, start := range tc.starts {
				if start.how == "update" {
					version += ".1"
					continue
				}
				crashes, slow := startRenderer(data)
				display, err := savedDisplay(data, "", "", slow)
				if err != nil {
					t.Fatal(err)
				}
				display.startCrashes = crashes
				got := gpu
				if display.gpu != "" {
					got += " " + display.gpu
				}
				if display.software {
					got = software
				}
				if got != start.renderer {
					t.Fatalf("start %d draws with %s, not %s", i+1, got, start.renderer)
				}
				how, log := start.how, "Renderer: Some GPU\n"
				os.Remove(filepath.Join(data, "fsr31.starting"))
				switch how {
				case "launcher ended":
					continue
				case "crash while playing":
					how, log = "crash", log+"UnloadTime: 0.2 ms\nUnloading 834 Unused Serialized files\n"
				case "upscaler crash":
					how = "crash"
					write(t, filepath.Join(data, "fsr31.starting"), "DLSS, Fsr31.dll 1 2\n", 0644)
				}
				write(t, filepath.Join(data, "player.log"), log, 0644)
				afterStartCrash(data, display, exited(t, how), io.Discard)
			}
			if after, _ := os.ReadFile(conf); string(after) != tc.after {
				t.Fatalf("display.conf after the starts: %q", after)
			}
		})
	}
}

// Whole starts, with a server and a game that end as told.
func TestLinuxStartCrashes(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("shell stand-ins")
	}
	root, runtimeDir := linuxInstall(t)
	l := at(root)
	library(t, l.assets)
	write(t, filepath.Join(l.assets, "assets", "release", masterName), "master", 0644)
	write(t, l.packagedMaster, "master", 0644)
	write(t, filepath.Join(root, "notices.zip"), "notice pack", 0644)
	write(t, filepath.Join(l.pods, "app", "desktop_runtime.py"), "", 0644)
	write(t, l.server, `#!/bin/sh
echo '{"game":"127.0.0.1:1"}'
echo '{"control":"http://127.0.0.1:1"}'
cat > /dev/null
`, 0755)
	write(t, l.python, `#!/bin/sh
for arg; do case "$arg" in */resource_setup.py) echo '<title>Bunker</title>'; exit 0;; esac; done
echo '{"url":"http://127.0.0.1:2","token":"pods"}'
cat > /dev/null
`, 0755)
	write(t, filepath.Join(l.data, "player-"+filepath.Base(runtimeDir), "Reincarnation.x86_64"), `#!/bin/sh
echo "$LIBGL_ALWAYS_SOFTWARE" > "$REINCOMP_INSTALL_ROOT/software"
how=$(cat "$REINCOMP_INSTALL_ROOT/how")
[ -z "$how" ] || kill -s "$how" $$
`, 0755)
	t.Setenv("DISPLAY", "")
	t.Setenv("WAYLAND_DISPLAY", "")
	t.Setenv("LIBGL_ALWAYS_SOFTWARE", "")
	t.Setenv("REINCOMP_BUNKER_PORT_OFFSET", "4000")
	t.Chdir(root)
	conf := filepath.Join(l.data, "pods", "display.conf")
	for i, start := range []struct{ how, software, note string }{
		{"KILL", "", ""}, // as Steam or the player may end it; 1.9.1 took this for a crash
		{"SEGV", "", startAgainNote},
		{"KILL", "", ""},
		{"SEGV", "", startAgainNote},
		{"ABRT", "", softwareOnceNote},
		{"", "1", ""},
		{"SEGV", "", softwareStaysNote},
		{"", "1", ""},
		{"", "1", ""},
	} {
		write(t, filepath.Join(root, "how"), start.how, 0644)
		err := runLinux(root, linuxOptions{noLauncher: true})
		if (err == nil) != (start.how == "") {
			t.Fatalf("start %d: %v", i+1, err)
		} else if err != nil && (!strings.HasSuffix(err.Error(), start.note) || strings.Contains(err.Error(), "graphics") != (start.note != "")) {
			t.Fatalf("start %d says %q", i+1, err)
		}
		if got, _ := os.ReadFile(filepath.Join(root, "software")); strings.TrimSpace(string(got)) != start.software {
			t.Fatalf("start %d: LIBGL_ALWAYS_SOFTWARE=%s", i+1, got)
		}
	}
	if _, err := os.Stat(conf); err == nil {
		t.Fatal("the launcher wrote a renderer into the player's settings")
	}
	// GPU, chosen in Display: the page takes the count away.
	os.Remove(filepath.Join(l.data, startCrashFile))
	if err := runLinux(root, linuxOptions{noLauncher: true}); err != nil {
		t.Fatal(err)
	}
	if got, _ := os.ReadFile(filepath.Join(root, "software")); strings.TrimSpace(string(got)) != "" {
		t.Fatal("still drawing with Software")
	}
}

func TestStartCrashNotes(t *testing.T) {
	data := t.TempDir()
	conf := filepath.Join(data, "pods", "display.conf")
	crash := func(crashes int, gpu string) string {
		return afterStartCrash(data, displaySettings{gpu: gpu, startCrashes: crashes}, exited(t, "crash"), io.Discard)
	}
	// The launcher window shows the same words, while they apply to the next start.
	for i, want := range []struct{ message, launcher string }{{startAgainNote, ""}, {softwareOnceNote, softwareOnceNote}, {softwareStaysNote, softwareStaysNote}} {
		if note := crash(i, ""); note != want.message || softwareNote(data) != want.launcher {
			t.Errorf("after crash %d: %q, and in the launcher %q", i+1, note, softwareNote(data))
		}
	}
	if note := crash(0, "1002:164e"); note != cardAgainNote || softwareNote(data) != "" {
		t.Errorf("after a crash on a chosen card: %q", note)
	}
	if note := crash(1, "1002:164e"); note != cardFallbackNote {
		t.Errorf("after two crashes on a chosen card: %q", note)
	}
	for text, want := range map[string]string{"renderer=gpu\n": "", "renderer=software\n": softwareChosenNote, "renderer=software\nrenderer_reason=start-crash\n": ""} {
		write(t, conf, text, 0644)
		if note := softwareNote(data); note != want {
			t.Errorf("%q: %q", text, note)
		}
	}
	// Where the count cannot be kept, the next start stays as it is.
	blocked := filepath.Join(t.TempDir(), "file")
	write(t, blocked, "", 0644)
	var log bytes.Buffer
	if note := afterStartCrash(blocked, displaySettings{}, exited(t, "crash"), &log); note != "" || !strings.Contains(log.String(), "uses the same renderer") {
		t.Errorf("note %q, log %q", note, log.String())
	}
}

func TestLogRenderer(t *testing.T) {
	for want, display := range map[string]displaySettings{
		"GPU":                          {},
		"GPU, graphics card 1002:164e": {gpu: "1002:164e"},
		"GPU, crashes in a row before this start: 1":                                 {startCrashes: 1},
		"software (Mesa llvmpipe on the CPU), chosen in Pod Programs > Display":      {software: true},
		"software (Mesa llvmpipe on the CPU), crashes in a row before this start: 2": {software: true, startCrashes: 2},
	} {
		var log bytes.Buffer
		if logRenderer(&log, display); log.String() != "reincomp: renderer: "+want+"\n" {
			t.Errorf("%q", log.String())
		}
	}
}

func TestLauncherSaysSoftwareIsOn(t *testing.T) {
	root := t.TempDir()
	l := at(root)
	write(t, l.packagedMaster, "master", 0600)
	menu, err := startLauncher(root, "", l.assets, l.packagedMaster, "", true, true, nil)
	if err != nil {
		t.Fatal(err)
	}
	defer menu.close()
	menu.mu.Lock()
	menu.resetServices()
	menu.mu.Unlock()
	shown := func() string {
		t.Helper()
		r, err := http.Get(menu.homeURL + "state")
		if err != nil {
			t.Fatal(err)
		}
		defer r.Body.Close()
		var state struct{ Message string }
		if err := json.NewDecoder(r.Body).Decode(&state); err != nil {
			t.Fatal(err)
		}
		return state.Message
	}
	conf := filepath.Join(l.data, "pods", "display.conf")
	if got := shown(); got != "" {
		t.Fatalf("before a choice: %q", got)
	}
	write(t, conf, "renderer=software\n", 0644)
	if got := shown(); got != softwareChosenNote {
		t.Fatalf("with Software: %q", got)
	}
	write(t, conf, "renderer=gpu\n", 0644)
	if got := shown(); got != "" {
		t.Fatalf("back on the GPU: %q", got)
	}
	menu.mu.Lock()
	menu.status = "Lunar Tear is stopped."
	menu.mu.Unlock()
	write(t, conf, "renderer=software\n", 0644)
	if got := shown(); got != "Lunar Tear is stopped." {
		t.Fatalf("the launcher's own message was replaced: %q", got)
	}
}
