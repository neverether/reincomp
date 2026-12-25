package main

import (
	"os"
	"syscall"
)

// The launcher is a windowed program (go build -ldflags -H=windowsgui), so a
// double-click opens no terminal beside the game. Started from a terminal, it
// writes its messages there instead: it attaches to that terminal and sends
// any output that is not already redirected to it.
func init() {
	kernel := syscall.NewLazyDLL("kernel32.dll")
	if window, _, _ := kernel.NewProc("GetConsoleWindow").Call(); window != 0 {
		return // a console build has its own
	}
	if isBackgroundStart(os.Args[1:]) {
		return // closing the terminal of the launcher that started it must not end it
	}
	const attachParentProcess = ^uintptr(0) // (DWORD)-1
	if ok, _, _ := kernel.NewProc("AttachConsole").Call(attachParentProcess); ok == 0 {
		return // started from Explorer: no terminal
	}
	parentConsole = true
	out, err := os.OpenFile("CONOUT$", os.O_WRONLY, 0)
	if err != nil {
		return
	}
	missing := func(f *os.File) bool {
		return f == nil || f.Fd() == 0 || syscall.Handle(f.Fd()) == syscall.InvalidHandle
	}
	if missing(os.Stdout) {
		os.Stdout = out
	}
	if missing(os.Stderr) {
		os.Stderr = out
	}
}
