package main

import (
	"bytes"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
)

// Software rendering is the safety net for a GPU driver that crashes the game
// or leaves it black: Pod Programs > Display > Renderer: Software draws with
// Mesa's llvmpipe on the CPU. It is slow, and the upscalers need the GPU.
//
// On Windows Unity loads opengl32.dll by name. That DLL is not one of Windows'
// KnownDLLs, so a copy beside WindowsPlayer.exe comes before System32's (PATH
// comes after it). Mesa's two DLLs ship in game/software/; the launcher links
// them beside the player only for a start with Software chosen, and removes
// them at every GPU start and when the game closes, so a copy never outlives
// the choice (an update or a reinstall included).
var softwareRendererFiles = []string{"opengl32.dll", "libgallium_wgl.dll"}

const softwareRendererDir = "software"

// logRenderer writes the renderer of a start to the console and to game.log,
// which Export logs collects beside the player's own log.
func logRenderer(w io.Writer, display displaySettings) {
	name := "GPU"
	if display.software {
		name = "software (Mesa llvmpipe on the CPU)"
	}
	fmt.Fprintf(io.MultiWriter(w, os.Stdout), "reincomp: renderer: %s\n", name)
}

// placeSoftwareRenderer puts Mesa's DLLs beside the player in GAME's folder
// when SOFTWARE is set, and removes them otherwise.
func placeSoftwareRenderer(gameDir string, software bool) error {
	if !software {
		return removeSoftwareRenderer(gameDir)
	}
	for _, name := range softwareRendererFiles {
		source := filepath.Join(gameDir, softwareRendererDir, name)
		info, err := os.Stat(source)
		if err != nil || !info.Mode().IsRegular() {
			return fmt.Errorf("software rendering needs %s, which is missing. Reinstall reincomp, or choose Renderer: GPU in Pod Programs > Display", source)
		}
		dest := filepath.Join(gameDir, name)
		if placed, err := os.Stat(dest); err == nil && (os.SameFile(info, placed) || sameContents(source, dest)) {
			continue
		}
		// A hard link costs no space; another volume or file system gets a copy.
		temp := dest + ".part"
		os.Remove(temp)
		if err := os.Link(source, temp); err != nil {
			if err = copyFile(source, temp); err != nil {
				os.Remove(temp)
				return fmt.Errorf("placing %s for software rendering: %w", name, err)
			}
		}
		if err := os.Rename(temp, dest); err != nil {
			os.Remove(temp)
			return fmt.Errorf("placing %s for software rendering: %w", name, err)
		}
	}
	return nil
}

func removeSoftwareRenderer(gameDir string) error {
	var errs []error
	for _, name := range softwareRendererFiles {
		for _, path := range []string{filepath.Join(gameDir, name), filepath.Join(gameDir, name+".part")} {
			if err := os.Remove(path); err != nil && !errors.Is(err, fs.ErrNotExist) {
				errs = append(errs, err)
			}
		}
	}
	if err := errors.Join(errs...); err != nil {
		return fmt.Errorf("removing the software renderer from the game folder: %w", err)
	}
	return nil
}

func sameContents(a, b string) bool {
	x, err := os.ReadFile(a)
	if err != nil {
		return false
	}
	y, err := os.ReadFile(b)
	return err == nil && bytes.Equal(x, y)
}

func copyFile(source, dest string) error {
	in, err := os.Open(source)
	if err != nil {
		return err
	}
	defer in.Close()
	out, err := os.OpenFile(dest, os.O_WRONLY|os.O_CREATE|os.O_TRUNC, 0644)
	if err != nil {
		return err
	}
	_, err = io.Copy(out, in)
	return errors.Join(err, out.Close())
}

// softwareEnvironment is what selects llvmpipe in the player's process. Mesa's
// Windows opengl32.dll reads GALLIUM_DRIVER. On Linux, libglvnd would hand an
// NVIDIA desktop to NVIDIA's own library, so the vendor is named as well.
func softwareEnvironment(linux bool) []string {
	if linux {
		return []string{"LIBGL_ALWAYS_SOFTWARE=1", "GALLIUM_DRIVER=llvmpipe", "__GLX_VENDOR_LIBRARY_NAME=mesa"}
	}
	return []string{"GALLIUM_DRIVER=llvmpipe"}
}

// A crash ends the process with an exception status on Windows
// (0xC0000005 and the like, and 0xCFFFFFFF for a window Windows closed
// because it stopped responding) and with a signal on Linux. A normal quit
// exits with 0, and Unity's own errors with a small code.
func playerCrashed(e error) bool {
	var exit *exec.ExitError
	if !errors.As(e, &exit) {
		return false
	}
	return crashStatus(exit.ExitCode())
}

// crashStatus reads an exit code as exec reports it: -1 for a signal.
func crashStatus(code int) bool {
	return code == -1 || uint32(code) >= 0xC0000000
}

// Unity writes this to the player log when it unloads its first scene's
// assets, after the splash has been drawing for a while: a crash before it
// happened while the game was starting.
const playerLogStarted = "Unloading "

func playerStartedDrawing(playerLog string) bool {
	contents, err := os.ReadFile(playerLog)
	return err == nil && bytes.Contains(contents, []byte(playerLogStarted))
}

const softwareFallbackNote = "The game closed while it was starting, which a graphics driver problem can cause. " +
	"The next start uses software rendering on the CPU: it is slow, but it does not need the graphics driver. " +
	"To go back, choose Renderer: GPU in Pod Programs > Display."

// softwareAfterStartCrash chooses Software for the next start when the game
// crashed with the GPU renderer before it started drawing, and says so. The
// upscalers' own crash guard (fsr31.starting) handles a crash in an upscaler.
func softwareAfterStartCrash(data string, display displaySettings, e error, w io.Writer) (string, bool) {
	if display.software || !playerCrashed(e) || playerStartedDrawing(filepath.Join(data, "player.log")) {
		return "", false
	}
	if _, err := os.Stat(filepath.Join(data, "fsr31.starting")); err == nil {
		return "", false
	}
	out := io.MultiWriter(w, os.Stdout)
	if err := chooseRenderer(data, "software", "start-crash"); err != nil {
		fmt.Fprintf(out, "reincomp: could not choose software rendering after the crash: %v\n", err)
		return "", false
	}
	fmt.Fprintln(out, "reincomp: renderer: the game crashed while starting on the GPU; the next start uses software rendering")
	return softwareFallbackNote, true
}

// chooseRenderer writes renderer=VALUE to Bunker Display, keeping the other
// settings. REASON, when given, tells the Display page why it was chosen;
// the page's next save drops it.
func chooseRenderer(data, value, reason string) error {
	path := filepath.Join(data, "pods", "display.conf")
	conf, err := os.ReadFile(path)
	if err != nil && !errors.Is(err, fs.ErrNotExist) {
		return err
	}
	var lines []string
	for _, line := range strings.Split(strings.ReplaceAll(string(conf), "\r\n", "\n"), "\n") {
		key, _, _ := strings.Cut(line, "=")
		if key = strings.TrimSpace(key); key == "renderer" || key == "renderer_reason" || strings.TrimSpace(line) == "" {
			continue
		}
		lines = append(lines, line)
	}
	lines = append(lines, "renderer="+value)
	if reason != "" {
		lines = append(lines, "renderer_reason="+reason)
	}
	if err := os.MkdirAll(filepath.Dir(path), 0755); err != nil {
		return err
	}
	temp := path + ".renderer"
	if err := os.WriteFile(temp, []byte(strings.Join(lines, "\n")+"\n"), 0644); err != nil {
		return err
	}
	if err := os.Rename(temp, path); err != nil {
		os.Remove(temp)
		return err
	}
	return nil
}
