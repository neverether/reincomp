//go:build !windows

package main

import (
	"context"
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"syscall"
)

func init() {
	if !linuxPlayer {
		return
	}
	// Unity's Linux player ends on SIGTERM. Its save is on the server.
	closePlayerWindow = func(pid int) bool { return syscall.Kill(pid, syscall.SIGTERM) == nil }
	displayMode = linuxDisplayMode
	startLinuxCompiler = linuxBackgroundCompiler
	restartLinux = func(root string) error {
		play := filepath.Join(root, "Play.sh")
		return syscall.Exec(play, append([]string{play}, os.Args[1:]...), os.Environ())
	}
	// Play.sh holds play.lock as descriptor 9 and becomes this program, whose
	// programs inherit it: unlocking it lets it go for all of them.
	releaseInstallation = func() { syscall.Flock(9, syscall.LOCK_UN) }
	stopHostingHint = linuxServiceHint
	lockResourceFiles = func(root string) (io.Closer, error) {
		if err := os.MkdirAll(root, 0755); err != nil {
			return nil, err
		}
		lock, err := os.OpenFile(filepath.Join(root, ".resource-import.lock"), os.O_RDWR|os.O_CREATE, 0644)
		if err == nil {
			if err = syscall.Flock(int(lock.Fd()), syscall.LOCK_EX|syscall.LOCK_NB); err != nil {
				lock.Close()
			}
		}
		if err != nil {
			return nil, fmt.Errorf("Could not lock game files for import: %w", err)
		}
		return lock, nil
	}
}

// The compiler and its native tools share a separate process group. Stop the
// whole group when the session ends, including an in-progress LLVM invocation.
func linuxBackgroundCompiler(l layout, root, player string) (func(), error) {
	dir := filepath.Join(player, "compiled")
	if !regularFile(filepath.Join(dir, "generation")) || regularFile(filepath.Join(dir, "complete")) {
		return func() {}, nil
	}
	failed := filepath.Join(dir, "failed")
	if err := os.Remove(failed); err != nil && !errors.Is(err, os.ErrNotExist) {
		return nil, err
	}
	log, err := os.Create(filepath.Join(l.data, "background-compiler.log"))
	if err != nil {
		return nil, err
	}
	defer log.Close()
	ctx, cancel := context.WithCancel(context.Background())
	cmd := exec.CommandContext(ctx, l.python, "-IBu", filepath.Join(l.scripts, "local_compiler.py"),
		"resume", root, l.data, player)
	cmd.Stdout, cmd.Stderr = log, log
	cmd.SysProcAttr = &syscall.SysProcAttr{Setpgid: true}
	cmd.Cancel = func() error { return syscall.Kill(-cmd.Process.Pid, syscall.SIGKILL) }
	// A hard launcher exit closes this pipe even when deferred cleanup cannot run.
	cmd.Env = append(cmd.Environ(), "REINCOMP_COMPILER_WATCH=1")
	parent, err := cmd.StdinPipe()
	if err != nil {
		cancel()
		return nil, err
	}
	if err := cmd.Start(); err != nil {
		parent.Close()
		cancel()
		return nil, err
	}
	done := make(chan struct{})
	go func() {
		defer close(done)
		defer parent.Close()
		if err := cmd.Wait(); err != nil && ctx.Err() == nil {
			os.WriteFile(failed, []byte(err.Error()), 0600)
		}
	}()
	return func() {
		cancel()
		<-done
	}, nil
}
