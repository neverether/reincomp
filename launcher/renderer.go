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
	"syscall"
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
	if display.gpu != "" {
		name = "GPU, graphics card " + display.gpu
	}
	if display.software {
		name = "software (Mesa llvmpipe on the CPU)"
	}
	if display.startCrashes != 0 {
		name += fmt.Sprintf(", crashes in a row before this start: %d", display.startCrashes)
	} else if display.software {
		name += ", chosen in Pod Programs > Display"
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

// What a crash ends the game with on Linux. The signals that end a program
// from outside (SIGKILL, SIGTERM, SIGHUP) say nothing about the game.
var crashSignals = map[syscall.Signal]bool{
	syscall.SIGSEGV: true, syscall.SIGABRT: true, syscall.SIGBUS: true,
	syscall.SIGILL: true, syscall.SIGFPE: true, syscall.SIGTRAP: true,
}

func playerCrashed(e error) bool {
	var exit *exec.ExitError
	if !errors.As(e, &exit) {
		return false
	}
	if status, ok := exit.Sys().(syscall.WaitStatus); ok && status.Signaled() {
		return crashSignals[status.Signal()]
	}
	return crashStatus(exit.ExitCode())
}

// crashStatus reads an exit code. On Windows a crash leaves an exception status
// (0xC0000005 and the like, and 0xCFFFFFFF for a window Windows closed because
// it stopped responding), and -1 comes from a program that ended the game. A
// normal quit exits with 0, and Unity's own errors with a small code.
func crashStatus(code int) bool {
	return uint32(code) >= 0xC0000000 && uint32(code) != 0xFFFFFFFF
}

// Unity writes this to the player log when it unloads its first scene's
// assets, as the player leaves the title screen: a crash before it happened
// while the game was starting.
const playerLogStarted = "Unloading "

func playerStarted(playerLog string) bool {
	contents, err := os.ReadFile(playerLog)
	return err == nil && bytes.Contains(contents, []byte(playerLogStarted))
}

// A graphics driver can crash the game while it starts. After two such crashes
// in a row one start draws with Software, and the next tries the GPU again.
// After a third, Software stays until another version of reincomp is installed.
//
// This file in the data folder counts them: "2 1.9.1" is two crashes, and
// Software for 1.9.1. A start on the GPU takes it away. display.conf holds only
// the player's own choice, and Pod Programs > Display deletes this file when the
// player makes one (desktop_display.py).
const startCrashFile = "start-crashes"

func readStartCrashes(data string) (count int, software bool) {
	raw, _ := os.ReadFile(filepath.Join(data, startCrashFile))
	var installed string
	fmt.Sscan(string(raw), &count, &installed)
	return count, count >= 2 && installed == version
}

func writeStartCrashes(data string, count int, installed string) error {
	return os.WriteFile(filepath.Join(data, startCrashFile), []byte(fmt.Sprintln(count, installed)), 0644)
}

// startRenderer is called for each start. It returns the crashes in a row
// before it, and whether it draws with Software because of them.
func startRenderer(data string) (crashes int, software bool) {
	crashes, software = readStartCrashes(data)
	switch {
	case !software:
		os.Remove(filepath.Join(data, startCrashFile))
	case crashes == 2: // for this start only
		writeStartCrashes(data, crashes, "")
	}
	// 1.9.1 and older chose Software for good after one crash, or when the
	// game was ended while it was starting. Count that as two.
	if savedRenderer(data) == "" && chooseDisplay(data, "renderer", "", "") == nil {
		return 2, false
	}
	return crashes, software
}

// savedRenderer is the player's choice in Display, "gpu" or "software", or ""
// for the one that 1.9.1 and older made after a crash.
func savedRenderer(data string) string {
	conf, _ := os.ReadFile(filepath.Join(data, "pods", "display.conf"))
	settings := displayValues(string(conf))
	if settings["renderer"] != "software" {
		return "gpu"
	}
	if settings["renderer_reason"] != "" {
		return ""
	}
	return "software"
}

const (
	startAgainNote = "The game crashed while it was starting. This is often caused by a graphics driver. Please start it again. " +
		"If it crashes a second time, the game will switch to software rendering, which is much slower but does not need your graphics card."
	cardAgainNote = "The game crashed while it was starting on the graphics card you chose in Pod Programs > Display. Please start it again. " +
		"If it crashes a second time, the launcher will go back to choosing the card automatically."
	softwareOnceNote = "The game crashed twice in a row while it was starting, probably because of a graphics driver. " +
		"The next time you start it, it will use software rendering, which is much slower but does not need your graphics card. " +
		"After that, it will try your graphics card again."
	softwareStaysNote = "The game keeps crashing when it starts on your graphics card, so it will use software rendering until the next update. " +
		"This is much slower. To try your graphics card again sooner, open Pod Programs > Display and set Renderer to GPU."
	softwareChosenNote = "Software rendering is turned on, so the game runs slowly on your processor instead of your graphics card. " +
		"To switch back, open Pod Programs > Display and set Renderer to GPU."
	cardFallbackNote = "The game crashed twice in a row on the graphics card you chose in Pod Programs > Display. " +
		"From now on, the launcher will choose the card automatically again."
)

// softwareNote says why the next start draws with Software, or "" when it
// draws on the GPU.
func softwareNote(data string) string {
	switch crashes, software := readStartCrashes(data); {
	case savedRenderer(data) == "software":
		return softwareChosenNote
	case software && crashes == 2:
		return softwareOnceNote
	case software:
		return softwareStaysNote
	}
	return ""
}

// afterStartCrash counts a crash of the game while it was starting, and says
// what the next start does about it. A card chosen in Display is given up
// before the GPU is. The upscalers' own crash guard (fsr31.starting) handles a
// crash in an upscaler.
func afterStartCrash(data string, display displaySettings, e error, w io.Writer) string {
	if !playerCrashed(e) || playerStarted(filepath.Join(data, "player.log")) {
		return ""
	}
	if _, err := os.Stat(filepath.Join(data, "fsr31.starting")); err == nil {
		return ""
	}
	if display.software {
		// The graphics driver was not in use, so it is not what crashes the game.
		os.Remove(filepath.Join(data, startCrashFile))
		return ""
	}
	out := io.MultiWriter(w, os.Stdout)
	crashes := display.startCrashes + 1
	fmt.Fprintf(out, "reincomp: the game crashed while it was starting on the GPU (crashes in a row: %d)\n", crashes)
	var err error
	if display.gpu != "" && crashes >= 2 {
		if err = chooseDisplay(data, "gpu", "", "start-crash"); err == nil {
			return cardFallbackNote
		}
	} else if err = writeStartCrashes(data, crashes, version); err == nil {
		if display.gpu != "" {
			return cardAgainNote
		} else if crashes == 1 {
			return startAgainNote
		}
		return softwareNote(data)
	}
	fmt.Fprintf(out, "reincomp: could not save this, so the next start uses the same renderer: %v\n", err)
	return ""
}

// chooseDisplay writes KEY=VALUE to Bunker Display, or no KEY for an empty
// VALUE, keeping the other settings. REASON, when given, tells the Display page
// why it was chosen; the page's next save drops it.
func chooseDisplay(data, setting, value, reason string) error {
	path := filepath.Join(data, "pods", "display.conf")
	conf, err := os.ReadFile(path)
	if err != nil && !errors.Is(err, fs.ErrNotExist) {
		return err
	}
	var lines []string
	for _, line := range strings.Split(strings.ReplaceAll(string(conf), "\r\n", "\n"), "\n") {
		key, _, _ := strings.Cut(line, "=")
		if key = strings.TrimSpace(key); key == setting || key == setting+"_reason" || strings.TrimSpace(line) == "" {
			continue
		}
		lines = append(lines, line)
	}
	if value != "" {
		lines = append(lines, setting+"="+value)
	}
	if reason != "" {
		lines = append(lines, setting+"_reason="+reason)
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
