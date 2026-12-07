package main

import (
	"bytes"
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
		{"renderer=software\r\nrenderer_reason=start-crash\r\n", true, ""},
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
		if strings.Contains(env, "GALLIUM_DRIVER=llvmpipe\n") != tc.software || strings.Contains(env, "REINCOMP_FSR31=1") != (tc.upscaler != "") {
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
// exit code 1) or "crash" (an access violation on Windows, SIGSEGV elsewhere).
func exited(t *testing.T, how string) error {
	t.Helper()
	var cmd *exec.Cmd
	code := map[string]string{"quit": "0", "error": "1", "crash": "3221225477"}[how]
	if runtime.GOOS == "windows" {
		cmd = exec.Command("cmd", "/c", "exit", code)
	} else if how == "crash" {
		cmd = exec.Command("sh", "-c", "kill -SEGV $$")
	} else {
		cmd = exec.Command("sh", "-c", "exit "+code)
	}
	return cmd.Run()
}

func TestCrashStatus(t *testing.T) {
	for code, want := range map[int]bool{0: false, 1: false, 255: false, -1: true, 0xC0000005: true, 0xC0000135: true, 0xCFFFFFFF: true} {
		if crashStatus(code) != want {
			t.Errorf("exit code %#x: crash %v", code, !want)
		}
	}
	for how, want := range map[string]bool{"quit": false, "error": false, "crash": true} {
		if got := playerCrashed(exited(t, how)); got != want {
			t.Errorf("%s: crash %v", how, got)
		}
	}
}

func TestSoftwareAfterStartCrash(t *testing.T) {
	mode := func() (int, int, int) { return 1920, 1080, 60 }
	const conf = "fps=60\r\nupscale=dlss\r\nrenderer=gpu\r\nwindow_mode=borderless\r\n"
	for _, tc := range []struct {
		name, how, playerLog string
		conf                 string
		upscalerMarker       bool
		switched             bool
	}{
		{name: "crash before drawing", how: "crash", playerLog: "Renderer: Some GPU\nOPENGL LOG: Creating OpenGL 4.5 graphics device\n", conf: conf, switched: true},
		{name: "crash with no player log", how: "crash", conf: "", switched: true},
		{name: "crash while playing", how: "crash", playerLog: "UnloadTime: 0.2 ms\nUnloading 834 Unused Serialized files\n", conf: conf},
		{name: "normal quit", how: "quit", conf: conf},
		{name: "Unity's own error", how: "error", conf: conf},
		{name: "already software", how: "crash", conf: "renderer=software\n"},
		{name: "upscaler crash", how: "crash", conf: conf, upscalerMarker: true},
	} {
		t.Run(tc.name, func(t *testing.T) {
			data := t.TempDir()
			path := filepath.Join(data, "pods", "display.conf")
			if tc.conf != "" {
				write(t, path, tc.conf, 0644)
			}
			if tc.playerLog != "" {
				write(t, filepath.Join(data, "player.log"), tc.playerLog, 0644)
			}
			if tc.upscalerMarker {
				write(t, filepath.Join(data, "fsr31.starting"), "DLSS, Fsr31.dll 1 2\n", 0644)
			}
			display := desktopDisplay(tc.conf, "", "", mode)
			var log bytes.Buffer
			note, switched := softwareAfterStartCrash(data, display, exited(t, tc.how), &log)
			after, _ := os.ReadFile(path)
			if switched != tc.switched || (note != "") != tc.switched || strings.Contains(log.String(), "software") != tc.switched {
				t.Fatalf("switched %v, note %q, log %q", switched, note, log.String())
			}
			if !tc.switched {
				if string(after) != tc.conf {
					t.Fatalf("display.conf changed to %q", after)
				}
				return
			}
			next := desktopDisplay(string(after), "", "", mode)
			if !next.software || next.upscaler != "" || !strings.Contains(string(after), "renderer_reason=start-crash\n") ||
				strings.Count(string(after), "renderer=") != 1 {
				t.Fatalf("display.conf after the crash: %q", after)
			}
			if tc.conf != "" && (next.fps != "60" || next.windowMode != "borderless" || !strings.Contains(string(after), "upscale=dlss")) {
				t.Fatalf("the other settings were lost: %q", after)
			}
			if !strings.Contains(note, "Renderer: GPU") {
				t.Fatalf("the note does not say how to go back: %q", note)
			}
		})
	}
}
