package main

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"syscall"
	"testing"
	"time"
	"unsafe"
)

// The tests keep out of the programs that really start with Windows, and out
// of the way of a server that really started with it.
func scratchAutostart(t *testing.T) {
	t.Helper()
	key, event := runKey, stopEventName
	runKey = fmt.Sprintf(`Software\reincomp-test-%d`, os.Getpid())
	stopEventName = fmt.Sprintf("reincomp-test-%d-%s", os.Getpid(), t.Name())
	t.Cleanup(func() {
		path, _ := syscall.UTF16PtrFromString(runKey)
		autostartRegistry.NewProc("RegDeleteKeyW").Call(uintptr(syscall.HKEY_CURRENT_USER), uintptr(unsafe.Pointer(path)))
		runKey, stopEventName = key, event
	})
}

// "Nier Reincarnation.exe" -server -autostart leaves the server's command with
// Windows, starts it and says where it answers. -autostart=off takes it away.
func TestStartWithWindows(t *testing.T) {
	scratchAutostart(t)
	start, notice := startBackground, showNotice
	t.Cleanup(func() { startBackground, showNotice = start, notice })
	var started []string
	shown := ""
	startBackground = func(data, exe string, args []string) error { started = args; return nil }
	showNotice = func(text string) { shown = text }
	entry := func() string {
		t.Helper()
		command, err := runEntry(nil)
		if err != nil {
			t.Fatal(err)
		}
		return command
	}
	root, exe := t.TempDir(), `C:\Games\Nier Reincarnation\Nier Reincarnation.exe`
	args := []string{"-server=192.168.1.5:9080", "-server-name=studio.example", `-assets=D:\Game files\library`}
	if err := startWithWindows(root, exe, args, "192.168.1.5:9080"); err != nil {
		t.Fatal(err)
	}
	if want := `"C:\Games\Nier Reincarnation\Nier Reincarnation.exe" -server=192.168.1.5:9080 -server-name=studio.example "-assets=D:\Game files\library" -autostart=run`; entry() != want {
		t.Fatalf("Windows starts %q, want %q", entry(), want)
	}
	if want := append(args[:3:3], "-autostart=first"); !reflect.DeepEqual(started, want) {
		t.Fatalf("started now with %q, want %q", started, want)
	}
	for _, want := range []string{"at 192.168.1.5 only", "asset port 9080", "each time you sign in to Windows", `"Nier Reincarnation.exe" -autostart=off`} {
		if !strings.Contains(shown, want) {
			t.Fatalf("no %q in %q", want, shown)
		}
	}
	if err := stopWithWindows(); err != nil || entry() != "" || !strings.Contains(shown, "no longer starts with Windows") {
		t.Fatalf("-autostart=off: %v, entry %q, shown %q", err, entry(), shown)
	}
	if err := stopWithWindows(); err != nil || !strings.Contains(shown, "No server starts with Windows") {
		t.Fatalf("-autostart=off again: %v, shown %q", err, shown)
	}
	// One that cannot start is not left to fail at each sign-in.
	startBackground = func(string, string, []string) error {
		return errors.New("The server did not start. See server.log.")
	}
	err := startWithWindows(root, exe, []string{"-server"}, "")
	if err == nil || !strings.Contains(err.Error(), "will not start with Windows either: The server did not start.") || entry() != "" {
		t.Fatalf("a server that failed: %v, entry %q", err, entry())
	}
	// Nor is a command that the server would refuse.
	if err := startWithWindows(root, exe, []string{"-server=80"}, "80"); err == nil || entry() != "" {
		t.Fatalf("port 80: %v, entry %q", err, entry())
	}
}

// The server that started with Windows shows no window: -autostart=off asks
// it to stop, and has it stopped when the server has ended.
func TestStopWithWindows(t *testing.T) {
	scratchAutostart(t)
	notice := showNotice
	t.Cleanup(func() { showNotice = notice })
	shown := ""
	showNotice = func(text string) { shown = text }
	if stopHostingHint() != "" {
		t.Fatal("a server was found before one started")
	}
	stop, ended, err := backgroundStop()
	if err != nil {
		t.Fatal(err)
	}
	if _, _, err := backgroundStop(); err == nil {
		t.Fatal("a second server started with Windows")
	}
	if hint := stopHostingHint(); !strings.Contains(hint, "-autostart=off") {
		t.Fatalf("how to stop it: %q", hint)
	}
	if err := startWithWindows(t.TempDir(), `C:\Games\Nier Reincarnation.exe`, []string{"-server"}, ""); err == nil || !strings.Contains(err.Error(), "is running") {
		t.Fatalf("set up while one runs: %v", err)
	}
	if command, _ := runEntry(nil); command != "" {
		t.Fatalf("Windows was left %q", command)
	}
	asked := make(chan time.Time, 1)
	go func() {
		<-stop
		asked <- time.Now()
		time.Sleep(300 * time.Millisecond) // its programs close
		ended()
	}()
	if err := stopWithWindows(); err != nil || !strings.Contains(shown, "The server is stopped") {
		t.Fatalf("-autostart=off: %v, shown %q", err, shown)
	}
	if waited := time.Since(<-asked); waited < 300*time.Millisecond {
		t.Fatalf("it was said to have stopped %v after it was asked", waited)
	}
	if stopHostingHint() != "" {
		t.Fatal("the server is still found")
	}
}

// The launcher that sets it up starts the server to stay, and knows why when it does not.
func TestStartBackground(t *testing.T) {
	wait := startWait
	t.Cleanup(func() { startWait = wait })
	startWait = 20 * time.Second
	data := t.TempDir()
	t.Setenv("AUTOSTART_CHILD", data)
	if err := startBackground(data, os.Args[0], nil); err != nil {
		t.Fatal(err)
	}
	if _, _, ok := hostedHere(data); !ok {
		t.Fatal("the server does not answer")
	}
	write(t, filepath.Join(data, "stop"), "", 0644)
	t.Setenv("AUTOSTART_CHILD", "The server did not start. See server.log.")
	if err := startBackground(t.TempDir(), os.Args[0], nil); err == nil || err.Error() != "The server did not start. See server.log." {
		t.Fatalf("a server that failed: %v", err)
	}
}

func TestBackgroundStartKeepsOutOfTheTerminal(t *testing.T) {
	for args, want := range map[string]bool{"-server -autostart=run": true, "-server=9080 --autostart=first": true,
		"-server -autostart": false, "-autostart=off": false, "-server": false, "": false} {
		if got := isBackgroundStart(strings.Fields(args)); got != want {
			t.Errorf("%q: %v", args, got)
		}
	}
}
