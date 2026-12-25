package main

// "Nier Reincarnation.exe" -server -autostart: the server for other devices
// starts now and each time this user signs in to Windows, without a window.
// Windows starts it from the user's own Run key, which needs no
// administrator. -autostart=off stops it and removes the entry.

import (
	"bytes"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"syscall"
	"time"
	"unsafe"
)

// The name of this edition's entry in the Run key, and of the event that asks
// the server it started to stop: one for a user, as the Linux service is.
const windowsService = "reincomp-" + gameRegion + "-server"

// The programs Windows starts when this user signs in, and the event's name.
// The tests use their own.
var runKey, stopEventName = `Software\Microsoft\Windows\CurrentVersion\Run`, windowsService

var (
	autostartRegistry = syscall.NewLazyDLL("advapi32.dll")
	autostartKernel   = syscall.NewLazyDLL("kernel32.dll")
	regCreateKey      = autostartRegistry.NewProc("RegCreateKeyExW")
	regSetValue       = autostartRegistry.NewProc("RegSetValueExW")
	regDeleteValue    = autostartRegistry.NewProc("RegDeleteValueW")
	createEvent       = autostartKernel.NewProc("CreateEventW")
	openEvent         = autostartKernel.NewProc("OpenEventW")
	setEvent          = autostartKernel.NewProc("SetEvent")
)

// runEntry is this edition's entry in the Run key, "" for none. With SET it
// is written first, or removed when that is "".
func runEntry(set *string) (string, error) {
	path, _ := syscall.UTF16PtrFromString(runKey)
	name, _ := syscall.UTF16PtrFromString(windowsService)
	var key syscall.Handle
	const queryValue, setValue, text, notFound = 0x1, 0x2, 1, 2
	code, _, _ := regCreateKey.Call(uintptr(syscall.HKEY_CURRENT_USER), uintptr(unsafe.Pointer(path)), 0, 0, 0,
		queryValue|setValue, 0, uintptr(unsafe.Pointer(&key)), 0)
	if code == 0 {
		defer syscall.RegCloseKey(key)
		if set != nil && *set == "" {
			if code, _, _ = regDeleteValue.Call(uintptr(key), uintptr(unsafe.Pointer(name))); code == notFound {
				code = 0
			}
		} else if set != nil {
			value, err := syscall.UTF16FromString(*set)
			if err != nil {
				return "", err
			}
			code, _, _ = regSetValue.Call(uintptr(key), uintptr(unsafe.Pointer(name)), 0, text,
				uintptr(unsafe.Pointer(&value[0])), uintptr(2*len(value)))
		}
	}
	if code != 0 {
		return "", fmt.Errorf("The programs that start with Windows could not be changed: %w", syscall.Errno(code))
	}
	value := make([]uint16, 4096)
	size := uint32(2 * len(value))
	if syscall.RegQueryValueEx(key, name, nil, nil, (*byte)(unsafe.Pointer(&value[0])), &size) != nil {
		return "", nil
	}
	return syscall.UTF16ToString(value[:size/2]), nil
}

// stopEvent opens the event that asks the server started with Windows to
// stop: the one that exists while such a server runs, or with CREATE a new
// one. It is 0 when none exists, or when one does and CREATE was asked.
func stopEvent(create bool) syscall.Handle {
	name, _ := syscall.UTF16PtrFromString(stopEventName)
	if !create {
		const modifyState, synchronize = 0x2, 0x100000
		handle, _, _ := openEvent.Call(modifyState|synchronize, 0, uintptr(unsafe.Pointer(name)))
		return syscall.Handle(handle)
	}
	// Reset by hand: once set it stays so, for a server that is still starting.
	handle, _, err := createEvent.Call(0, 1, 0, uintptr(unsafe.Pointer(name)))
	if handle != 0 && err == syscall.ERROR_ALREADY_EXISTS {
		syscall.CloseHandle(syscall.Handle(handle))
		return 0
	}
	return syscall.Handle(handle)
}

// stopBackground asks the server that started with Windows to stop and waits
// for it. It reports whether one ran, and an error when it runs on.
func stopBackground() (bool, error) {
	event := stopEvent(false)
	if event == 0 {
		return false, nil
	}
	setEvent.Call(uintptr(event))
	syscall.CloseHandle(event)
	// The event is gone when the server's program has ended.
	for end := time.Now().Add(30 * time.Second); time.Now().Before(end); time.Sleep(100 * time.Millisecond) {
		if event = stopEvent(false); event == 0 {
			return true, nil
		}
		syscall.CloseHandle(event)
	}
	return true, errors.New("The server that started with Windows did not stop. End it in Task Manager, or sign out of Windows.")
}

func init() {
	backgroundStop = func() (<-chan struct{}, func(), error) {
		event := stopEvent(true)
		if event == 0 {
			return nil, nil, errors.New("A server that starts with Windows is already running.")
		}
		stop := make(chan struct{})
		go func() {
			syscall.WaitForSingleObject(event, syscall.INFINITE)
			close(stop)
		}()
		// The event is there for as long as the server is (stopBackground).
		return stop, func() {
			setEvent.Call(uintptr(event))
			<-stop
			syscall.CloseHandle(event)
		}, nil
	}
	stopHostingHint = func() string {
		event := stopEvent(false)
		if event == 0 {
			return ""
		}
		syscall.CloseHandle(event)
		exe, _ := os.Executable()
		return fmt.Sprintf("Stop that server first with \"%s\" -autostart=off, and set it up again after.", filepath.Base(exe))
	}
	stopWithWindows = func() error {
		none := ""
		was, err := runEntry(nil)
		if err == nil {
			_, err = runEntry(&none)
		}
		if err != nil {
			return err
		}
		ran, err := stopBackground()
		if err != nil {
			return err
		}
		if was == "" && !ran {
			showNotice("No server starts with Windows.")
		} else {
			showNotice("The server is stopped and no longer starts with Windows.")
		}
		return nil
	}
	startWithWindows = func(root, exe string, args []string, value string) error {
		listen, assetPort, err := hostAddress(value)
		if err != nil {
			return err
		}
		if hint := stopHostingHint(); hint != "" {
			return errors.New("A server that starts with Windows is running. " + hint)
		}
		command := syscall.EscapeArg(exe)
		for _, arg := range append(args[:len(args):len(args)], "-autostart=run") {
			command += " " + syscall.EscapeArg(arg)
		}
		if _, err := runEntry(&command); err != nil {
			return err
		}
		fmt.Println("Starting the server…")
		if err = startBackground(at(root).data, exe, append(args[:len(args):len(args)], "-autostart=first")); err != nil {
			none := ""
			runEntry(&none)
			logs := filepath.Join(at(root).data, "host")
			if strings.Contains(err.Error(), logs) {
				return fmt.Errorf("The server did not start, so it will not start with Windows either: %w", err)
			}
			return fmt.Errorf("The server did not start, so it will not start with Windows either: %w\nSee %s.", err, logs)
		}
		showNotice(hostingText(listen, assetPort) + fmt.Sprintf("\nIt starts each time you sign in to Windows.\nTo stop that: \"%s\" -autostart=off", filepath.Base(exe)))
		return nil
	}
}

// startBackground starts the server that stays when this launcher ends, and
// waits until it answers. What it says when it cannot start is the error.
var startBackground = func(data, exe string, args []string) error {
	server := exec.Command(exe, args...)
	const detached, ownGroup = 0x8, 0x200 // no part of this launcher's terminal
	server.SysProcAttr = &syscall.SysProcAttr{CreationFlags: detached | ownGroup}
	var said bytes.Buffer
	server.Stderr = &said
	if err := server.Start(); err != nil {
		return err
	}
	ended := make(chan struct{})
	go func() { server.Wait(); close(ended) }()
	for end := time.Now().Add(startWait); time.Now().Before(end); {
		if _, _, ok := hostedHere(data); ok {
			return nil
		}
		select {
		case <-ended:
			if text := strings.TrimSpace(said.String()); text != "" {
				return errors.New(text)
			}
			return errors.New("it ended at once")
		case <-time.After(200 * time.Millisecond):
		}
	}
	stopBackground()
	server.Process.Kill()
	return errors.New("no answer in time")
}

// isBackgroundStart reports the server that Windows or a launcher started to
// stay: it must not become part of that launcher's terminal.
func isBackgroundStart(args []string) bool {
	for _, arg := range args {
		switch strings.TrimLeft(arg, "-") {
		case "autostart=run", "autostart=first":
			return true
		}
	}
	return false
}
