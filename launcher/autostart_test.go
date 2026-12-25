package main

import (
	"context"
	"errors"
	"fmt"
	"net"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

// hosting is the note of a server for other devices, and something that answers there.
func hosting(t *testing.T) string {
	t.Helper()
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { l.Close() })
	return fmt.Sprintf(`{"address":"0.0.0.0","assetPort":%d}`, l.Addr().(*net.TCPAddr).Port)
}

// What the running server uses is not replaced under it.
func TestNotWhileHosting(t *testing.T) {
	root, _ := linuxInstall(t)
	l := at(root)
	for _, file := range []string{l.server, l.python, filepath.Join(root, "game.apk"), filepath.Join(root, "original-master.bin.e"), filepath.Join(root, "Play.sh")} {
		write(t, file, "", 0755)
	}
	write(t, hostedFile(l.data), hosting(t), 0644)
	port, digest := "", strings.Repeat("a", 64)
	release := windowsRelease{Version: "999.0.0", Bunker: "999.0.0", Runtime: digest, Executable: digest, Asset: linuxPrefix + "999.0.0.tar.gz"}
	for name, err := range map[string]error{
		"second server": runLinux(root, linuxOptions{server: &port}),
		"import":        runLinux(root, linuxOptions{dump: "a.7z"}),
		"update":        linuxUpdate(context.Background(), root, release, func(string) {}),
	} {
		if err == nil || !strings.Contains(err.Error(), "serving other devices") {
			t.Errorf("%s: %v", name, err)
		}
	}
}

// windowsInstall is a Windows player as the web builder's EXE leaves it, with
// what an update needs and nothing else.
func windowsInstall(t *testing.T) (root, exe string) {
	t.Helper()
	outer := t.TempDir()
	root, exe = filepath.Join(outer, playerDirectory), filepath.Join(outer, "Nier Reincarnation.exe")
	write(t, exe, "installed", 0755)
	for _, name := range []string{"game-sound.apk", "original-master.bin.e"} {
		write(t, filepath.Join(root, "data", name), "", 0644)
	}
	return root, exe
}

// The same on Windows: no second server, no server that starts with Windows
// and no update while this installation serves.
func TestWindowsNotWhileHosting(t *testing.T) {
	root, exe := windowsInstall(t)
	write(t, hostedFile(at(root).data), hosting(t), 0644)
	digest := strings.Repeat("a", 64)
	release := windowsRelease{Version: "999.0.0", Bunker: "999.0.0", Runtime: digest, Executable: digest}
	let := func() { t.Error("the installation's folder was let go") }
	for name, err := range map[string]error{
		"second server": serveOthers(root, exe, "", "", nil, "", let),
		"autostart":     serveOthers(root, exe, "", "", nil, "on", let),
		"update":        updatePlayer(context.Background(), root, exe, release, "", func(string) {}, func(string) {}),
	} {
		if err == nil || !strings.Contains(err.Error(), "serving other devices") {
			t.Errorf("%s: %v", name, err)
		}
	}
	if stages, _ := filepath.Glob(filepath.Join(filepath.Dir(exe), updatePrefix+"*")); len(stages) != 0 {
		t.Errorf("the refused update left %q", stages)
	}
}

func TestAutostartFlag(t *testing.T) {
	for value, want := range map[string]autostartFlag{"true": "on", "on": "on", "off": "off", "false": "off", "run": "run", "first": "first"} {
		var got autostartFlag
		if err := got.Set(value); err != nil || got != want {
			t.Errorf("-autostart=%s is %q, %v", value, got, err)
		}
	}
	if new(autostartFlag).Set("later") == nil {
		t.Error("-autostart=later was accepted")
	}
}

// The server that started with Windows starts again after a failure, as the
// Linux service does, until it is asked to stop or has failed too often.
func TestServerStartedWithWindowsStartsAgain(t *testing.T) {
	wait := restartWait
	t.Cleanup(func() { restartWait = wait })
	restartWait = time.Millisecond
	failed := errors.New("The server did not start.")
	stop := make(chan struct{})
	calls := 0
	// The network is not up at sign-in: a later start works, and it serves until asked to stop.
	if err := serveInBackground(false, stop, func() (bool, error) {
		if calls++; calls < 3 {
			return false, failed
		}
		return true, nil
	}); err != nil || calls != 3 {
		t.Fatalf("a late network: %v after %d starts", err, calls)
	}
	// One that never starts is given up, with its last failure.
	calls = 0
	if err := serveInBackground(false, stop, func() (bool, error) { calls++; return false, failed }); err != failed || calls != restartLimit+1 {
		t.Fatalf("no start at all: %v after %d starts", err, calls)
	}
	// One that ran and then failed starts again, however often that was.
	calls = 0
	if err := serveInBackground(false, stop, func() (bool, error) {
		if calls++; calls <= 3*restartLimit {
			return true, failed
		}
		return true, nil
	}); err != nil || calls != 3*restartLimit+1 {
		t.Fatalf("failures while serving: %v after %d starts", err, calls)
	}
	// The one a launcher has just set up ends at once when it cannot start, for that launcher to say so…
	calls = 0
	if err := serveInBackground(true, stop, func() (bool, error) { calls++; return false, failed }); err != failed || calls != 1 {
		t.Fatalf("set up and not started: %v after %d starts", err, calls)
	}
	// …and starts again like the others once it has served.
	calls = 0
	if err := serveInBackground(true, stop, func() (bool, error) { calls++; return true, map[bool]error{true: failed}[calls == 1] }); err != nil || calls != 2 {
		t.Fatalf("set up, started and failed: %v after %d starts", err, calls)
	}
	// Asked to stop while it waits to start again, it ends without an error.
	restartWait = time.Hour
	close(stop)
	if err := serveInBackground(false, stop, func() (bool, error) { return false, failed }); err != nil {
		t.Fatalf("stopped between starts: %v", err)
	}
}

// systemd reads % and $ in a service's command itself.
func TestLinuxServiceText(t *testing.T) {
	text := linuxServiceText("/home/a b/100% game", []string{"--server", "--server-name", "odd$name%"})
	for _, want := range []string{"\nWorkingDirectory=/home/a b/100%% game\n", "\nExecStart=/usr/bin/env bash ./Play.sh \"--server\" \"--server-name\" \"odd$$name%%\"\n"} {
		if !strings.Contains(text, want) {
			t.Errorf("no %q in\n%s", want, text)
		}
	}
}

// autostartChild stands in for the server that a launcher starts to stay
// (startBackground). AUTOSTART_CHILD is the data folder it leaves its note in,
// or what it says when it cannot start.
func autostartChild() {
	data := os.Getenv("AUTOSTART_CHILD")
	if !filepath.IsAbs(data) {
		fmt.Fprintln(os.Stderr, "\n"+data)
		os.Exit(1)
	}
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		os.Exit(2)
	}
	note := fmt.Sprintf(`{"address":"127.0.0.1","assetPort":%d}`, l.Addr().(*net.TCPAddr).Port)
	if os.MkdirAll(filepath.Dir(hostedFile(data)), 0755) != nil || os.WriteFile(hostedFile(data), []byte(note), 0644) != nil {
		os.Exit(2)
	}
	// It serves until the test says so.
	for end := time.Now().Add(time.Minute); time.Now().Before(end); time.Sleep(20 * time.Millisecond) {
		if _, err := os.Stat(filepath.Join(data, "stop")); err == nil {
			break
		}
	}
	os.Exit(0)
}
