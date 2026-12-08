package main

import (
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
)

// ./Play.sh --server starts the server and Pod Programs for other devices with
// this installation's save and game files, says where, and stops both when closed.
func TestLinuxHosting(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("shell stand-ins")
	}
	root, runtimeDir := linuxInstall(t)
	l := at(root)
	library(t, l.assets)
	write(t, filepath.Join(l.assets, "assets", "release", masterName), "master", 0644)
	write(t, filepath.Join(root, masterName), "master", 0644)
	write(t, filepath.Join(root, "notices.zip"), "notice pack", 0644)
	write(t, filepath.Join(l.pods, "app", "desktop_runtime.py"), "", 0644)
	write(t, l.server, `#!/bin/sh
printf '%s\n' "$*" > '`+root+`/server-args'
echo "$BUNKER_CONTROL_TOKEN" > '`+root+`/server-token'
echo '{"game":"127.0.0.1:9003"}'
echo '{"control":"http://127.0.0.1:1"}'
cat > /dev/null
touch '`+root+`/server-stopped'
`, 0755)
	write(t, l.python, `#!/bin/sh
printf '%s\n' "$*" > '`+root+`/pods-args'
echo "$BUNKER_CONTROL_TOKEN" > '`+root+`/pods-token'
echo '{"url":"http://127.0.0.1:9090","token":"pods"}'
cat > /dev/null
touch '`+root+`/pods-stopped'
`, 0755)
	shown, wait := "", waitHosting
	t.Cleanup(func() { waitHosting = wait })
	waitHosting = func(text string) <-chan struct{} {
		shown = text
		closed := make(chan struct{})
		close(closed)
		return closed
	}
	t.Chdir(root)
	port := "9080"
	if err := runLinux(root, linuxOptions{server: &port}); err != nil {
		t.Fatal(err)
	}
	read := func(name string) string {
		b, _ := os.ReadFile(filepath.Join(root, name))
		return strings.TrimSpace(string(b))
	}
	if got, want := read("server-args"), "-data "+l.serverData()+" -assets "+l.assets+" -listen 0.0.0.0 -port-offset 1000 -control 127.0.0.1:0 -stdin"; got != want {
		t.Fatalf("server: %q, want %q", got, want)
	}
	want := filepath.Join(runtimeDir, "tools", "run_pods.py") + " " + filepath.Join(l.pods, "app", "desktop_runtime.py") +
		" --data " + l.serverData() + " --assets " + l.assets + " --tools " + filepath.Join(l.data, "pods") +
		" --control http://127.0.0.1:1 --listen 0.0.0.0 --port-offset 1000"
	if got := read("pods-args"); !strings.Contains(got, want) {
		t.Fatalf("Pod Programs: %q, want %q", got, want)
	}
	if token := read("server-token"); len(token) < 16 || token != read("pods-token") {
		t.Fatalf("tokens %q and %q", token, read("pods-token"))
	}
	if !strings.Contains(shown, "asset port 9080") || !strings.Contains(shown, "port 9090") {
		t.Fatalf("shown: %q", shown)
	}
	for _, name := range []string{"server-stopped", "pods-stopped"} {
		if _, err := os.Stat(filepath.Join(root, name)); err != nil {
			t.Fatalf("%s: %v", name, err)
		}
	}
	// A port outside 8080 to 65535 is refused.
	port = "80"
	if err := runLinux(root, linuxOptions{server: &port}); err == nil {
		t.Fatal("port 80 was accepted")
	}
}
