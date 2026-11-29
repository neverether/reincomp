//go:build !windows

package main

import (
	"fmt"
	"io"
	"os"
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
	restartLinux = func(root string) error {
		play := filepath.Join(root, "Play.sh")
		return syscall.Exec(play, append([]string{play}, os.Args[1:]...), os.Environ())
	}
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
