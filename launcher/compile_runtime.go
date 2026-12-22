package main

import (
	"bufio"
	"bytes"
	"context"
	"encoding/binary"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"time"
)

const runtimePath = "game/GuestRuntime.dll"

var chooseCompilation func() (string, error)
var errSetupCancelled = errors.New("setup cancelled")

func selectCompilation(staged, interactive bool, mode string) (bool, error) {
	if !staged {
		return false, nil
	}
	if mode == "" && interactive && chooseCompilation != nil {
		var err error
		mode, err = chooseCompilation()
		if err != nil {
			return false, err
		}
	}
	switch mode {
	case "", "background":
		return true, nil
	case "all":
		return false, nil
	default:
		return false, errors.New("choose -compile background or -compile all")
	}
}

type preparationTask func(context.Context, func(string, int)) error

// Both helpers read the verified APK. The converter owns the asset trees and
// the header emblem. Only the compiler writes scratch, shards and GuestRuntime.
// Never publish, or remove the staging directory, while either helper is alive.
func prepareTogether(convert, compile preparationTask, update func(string, int)) error {
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	var mu sync.Mutex
	assets, code := 40, 9
	label := "Starting the offline compiler"
	progress := func(asset bool) func(string, int) {
		return func(text string, value int) {
			mu.Lock()
			defer mu.Unlock()
			if asset {
				assets = max(assets, min(value, 88))
			} else if value >= code {
				code, label = min(value, 88), text
			}
			// 0–4 unpack, 4–16 conversion, 72 points for the compiler.
			total := 4 + (assets-40)/4 + (code-9)*72/79
			switch {
			case code == 88 && assets < 88:
				update("Finishing asset conversion", total)
			case assets < 88:
				update(fmt.Sprintf("Converting assets · Compiling code %d%%", (code-9)*100/79), total)
			default:
				update(label, total)
			}
		}
	}
	results := make(chan error, 2)
	run := func(task preparationTask, asset bool) {
		report := progress(asset)
		err := task(ctx, report)
		if err == nil {
			report("Checking game files", 88)
		}
		results <- err
	}
	go run(convert, true)
	go run(compile, false)
	first := <-results
	if first != nil {
		cancel()
	}
	second := <-results
	if first != nil {
		return first
	}
	return second
}

// Format 3 has an explicit offline compiler, never a missing or partial DLL.
func checkCompilerMembers(seen map[string]bool) error {
	if seen[strings.ToLower(runtimePath)] {
		return errors.New("unexpected precompiled Windows runtime in first-launch package")
	}
	if seen["game/compiler/native/profile-global.json"] {
		for _, name := range []string{"native/staged.mjs", "native/staged-coff.mjs", "native/worker-pool.mjs", "tools/staged-loader.o"} {
			if !seen["game/compiler/"+name] {
				return fmt.Errorf("missing staged compiler member %s", name)
			}
		}
	}
	for _, name := range []string{"game/package_assets.py", "data/game-sound.apk", "data/original-master.bin.e",
		"game/compiler/node.exe", "game/compiler/native/first-launch.mjs", "game/compiler/native/compile.mjs",
		"game/compiler/native/tools.mjs", "game/compiler/web/game-plan.json", "game/compiler/web/link/runtime-link.json",
		"game/compiler/tools/lift.exe", "game/compiler/tools/poll.exe", "game/compiler/tools/coff.exe", "game/compiler/tools/ld.exe"} {
		if !seen[name] {
			return fmt.Errorf("missing first-launch member %s", name)
		}
	}
	return nil
}

// Run only while this launcher owns the installation. Closing stdin cancels
// the driver and its workers before another launcher can acquire the lock.
func startBackgroundCompiler(root string) (func(), error) {
	dir := filepath.Join(root, "game", "compiler")
	log, err := os.Create(filepath.Join(root, "background-compiler.log"))
	if err != nil {
		return nil, err
	}
	defer log.Close()
	cmd := exec.Command(filepath.Join(dir, "node.exe"), filepath.Join(dir, "native", "first-launch.mjs"), "--background")
	cmd.Dir = dir
	cmd.Env = append(cmd.Environ(), "NODE_OPTIONS=", "NODE_PATH=")
	cmd.Stdout, cmd.Stderr = log, log
	hideHelperWindow(cmd)
	parent, err := cmd.StdinPipe()
	if err != nil {
		return nil, err
	}
	if err = cmd.Start(); err != nil {
		parent.Close()
		return nil, err
	}
	return func() {
		parent.Close()
		cmd.Wait()
	}, nil
}

// Read just the headers. Loading the full symbol table would slow down every
// launch. The recorded length catches a truncated DLL without a gigabyte read.
func runtimeSize(root *os.Root) (int64, error) {
	f, err := root.Open(filepath.FromSlash(runtimePath))
	if err != nil {
		return 0, err
	}
	defer f.Close()
	info, err := f.Stat()
	if err != nil {
		return 0, err
	}
	var dos [64]byte
	var pe [26]byte
	if _, err = f.ReadAt(dos[:], 0); err == nil && string(dos[:2]) == "MZ" && info.Mode().IsRegular() {
		offset := int64(binary.LittleEndian.Uint32(dos[60:]))
		if _, err = f.ReadAt(pe[:], offset); err == nil && string(pe[:4]) == "PE\x00\x00" &&
			binary.LittleEndian.Uint16(pe[4:]) == 0x8664 && binary.LittleEndian.Uint16(pe[22:])&0x2000 != 0 &&
			binary.LittleEndian.Uint16(pe[24:]) == 0x20b {
			return info.Size(), nil
		}
	}
	return 0, errors.New("invalid Windows x64 GuestRuntime.dll")
}

func compileRuntime(ctx context.Context, root *os.Root, stage string, staged bool, update func(string, int)) error {
	if err := root.MkdirAll(".shards", 0700); err != nil {
		return err
	}
	if info, err := root.Lstat(".shards"); err != nil || !info.IsDir() || info.Mode()&os.ModeSymlink != 0 {
		return errors.New("the compiler cache must be a directory inside the player folder")
	}
	log, err := root.OpenFile("compiler.log", os.O_CREATE|os.O_TRUNC|os.O_WRONLY, 0600)
	if err != nil {
		return err
	}
	defer log.Close()
	dir := filepath.Join(stage, "game", "compiler")
	cmd := exec.CommandContext(ctx, filepath.Join(dir, "node.exe"), filepath.Join(dir, "native", "first-launch.mjs"))
	if !staged {
		cmd.Args = append(cmd.Args, "--all")
	}
	cmd.Dir = dir
	cmd.Env = append(cmd.Environ(), "NODE_OPTIONS=", "NODE_PATH=")
	hideHelperWindow(cmd)
	return runCompiler(cmd, log, update)
}

func runCompiler(cmd *exec.Cmd, log *os.File, update func(string, int)) error {
	update("Starting the offline compiler", 9)
	started := time.Now()
	fmt.Fprintln(log, "Started", started.Format(time.RFC3339))
	var stderr bytes.Buffer
	cmd.Stderr = &stderr
	lines, err := cmd.StdoutPipe()
	if err != nil {
		return err
	}
	// EOF tells the driver to stop if the launcher exits mid-build.
	parent, err := cmd.StdinPipe()
	if err != nil {
		return err
	}
	defer parent.Close()
	if cmd.Cancel != nil {
		// Let the driver reap the native workers on EOF before escalating.
		cmd.Cancel = parent.Close
		cmd.WaitDelay = 5 * time.Second
	}
	if err = cmd.Start(); err != nil {
		return err
	}
	scanner := bufio.NewScanner(lines)
	for scanner.Scan() {
		line := scanner.Text()
		fmt.Fprintf(log, "[%.2fs] %s\n", time.Since(started).Seconds(), line)
		if rest, ok := strings.CutPrefix(line, "progress "); ok {
			value, label, _ := strings.Cut(rest, " ")
			if n, e := strconv.Atoi(value); e == nil && n >= 9 && n <= 88 && label != "" {
				update(label, n)
			}
		}
	}
	if scanner.Err() != nil {
		lines.Close()
	}
	err = errors.Join(scanner.Err(), cmd.Wait())
	fmt.Fprintf(log, "%sElapsed %.2fs\n", stderr.String(), time.Since(started).Seconds())
	if err != nil {
		return fmt.Errorf("compiling the Windows runtime: %w\n%s\nSee %s. Start the EXE again to resume", err, stderr.String(), log.Name())
	}
	return nil
}
