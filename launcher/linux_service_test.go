//go:build !windows

package main

import (
	"context"
	"fmt"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"syscall"
	"testing"
)

// The test program stands in for the launcher that Play.sh becomes, with the
// lock Play.sh took, and starts a program that inherits it as the server does.
func TestReleaseInstallation(t *testing.T) {
	if data := os.Getenv("REINCOMP_TEST_LOCK"); data != "" {
		exec.Command("sleep", "30").Start()
		releaseInstallation()
		fmt.Println(exec.Command("flock", "-n", filepath.Join(data, "play.lock"), "true").Run())
		syscall.Kill(0, syscall.SIGKILL)
	}
	if _, err := exec.LookPath("flock"); err != nil {
		t.Skip("no flock")
	}
	data := t.TempDir()
	cmd := exec.Command("bash", "-c", `exec 9>"$REINCOMP_TEST_LOCK/play.lock"; flock -n 9 && exec "$0" -test.run '^TestReleaseInstallation$'`, os.Args[0])
	cmd.Env = append(os.Environ(), "REINCOMP_TEST_LOCK="+data)
	cmd.SysProcAttr = &syscall.SysProcAttr{Setpgid: true}
	if out, _ := cmd.Output(); string(out) != "<nil>\n" {
		t.Fatalf("Play.sh cannot start again: %q", out)
	}
}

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

func TestServerAutostart(t *testing.T) {
	config, bin := t.TempDir(), t.TempDir()
	t.Setenv("XDG_CONFIG_HOME", config)
	t.Setenv("PATH", bin+":"+os.Getenv("PATH"))
	root, _ := linuxInstall(t)
	l := at(root)
	library(t, l.assets)
	write(t, l.server, "", 0755)
	write(t, l.python, "", 0755)
	// The server's note comes with it, unless it fails.
	state, note := filepath.Join(bin, "state"), hostedFile(l.data)
	write(t, filepath.Join(bin, "answer"), hosting(t), 0644)
	write(t, filepath.Join(bin, "loginctl"), "#!/bin/sh\n", 0755)
	write(t, filepath.Join(bin, "systemctl"), `#!/bin/sh
case "$2" in
enable) echo enabled > '`+state+`';;
restart) grep -q enabled '`+state+`' || exit 1; echo active > '`+state+`'; mkdir -p '`+filepath.Dir(note)+`'; cp '`+bin+`/answer' '`+note+`' || echo activating > '`+state+`';;
disable) echo disabled > '`+state+`'; rm -f '`+note+`';;
is-active) cat '`+state+`';;
esac
`, 0755)
	is := func(want string) {
		t.Helper()
		if got, _ := os.ReadFile(state); strings.TrimSpace(string(got)) != want {
			t.Fatalf("the service is %q, want %q", got, want)
		}
	}
	port := "192.168.1.5:9080"
	if err := runLinux(root, linuxOptions{server: &port, serverNames: []string{"studio.example"}, autostart: "on"}); err != nil {
		t.Fatal(err)
	}
	is("active")
	unit, _ := os.ReadFile(filepath.Join(config, "systemd", "user", "reincomp-"+gameRegion+"-server.service"))
	if want := "\nWorkingDirectory=" + root + "\nExecStart=/usr/bin/env bash ./Play.sh \"--server\" \"192.168.1.5:9080\" \"--server-name\" \"studio.example\"\n"; !strings.Contains(string(unit), want) {
		t.Fatalf("no %q in\n%s", want, unit)
	}
	if err := runLinux(root, linuxOptions{autostart: "off"}); err != nil || regularFile(linuxServiceFile()) {
		t.Fatalf("not removed: %v", err)
	}
	is("disabled")
	// One that cannot start is not tried again and again.
	os.Remove(filepath.Join(bin, "answer"))
	if err := runLinux(root, linuxOptions{server: &port, autostart: "on"}); err == nil {
		t.Fatal("a server that failed was reported as started")
	}
	if regularFile(linuxServiceFile()) {
		t.Fatal("the service was left")
	}
	is("disabled")
}
