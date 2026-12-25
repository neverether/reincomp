package main

import (
	"os"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
	"syscall"
	"testing"
	"time"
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
	noted := ""
	waitHosting = func(text string) <-chan struct{} {
		shown = text
		note, _ := os.ReadFile(hostedFile(l.data)) // for this computer's launcher, while it runs
		noted = string(note)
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
	if !strings.Contains(shown, "every network") || !strings.Contains(shown, "asset port 9080") || !strings.Contains(shown, "port 9090") {
		t.Fatalf("shown: %q", shown)
	}
	if _, err := os.Stat(hostedFile(l.data)); noted != "{\"address\":\"0.0.0.0\",\"assetPort\":9080}\n" || err == nil {
		t.Fatalf("the note while running: %q; after: %v", noted, err)
	}
	for _, name := range []string{"server-stopped", "pods-stopped"} {
		if _, err := os.Stat(filepath.Join(root, name)); err != nil {
			t.Fatalf("%s: %v", name, err)
		}
	}
	// One address of this computer, and the names it is reached by besides its own.
	port = "192.168.1.5:9080"
	if err := runLinux(root, linuxOptions{server: &port, serverNames: []string{"studio.example"}}); err != nil {
		t.Fatal(err)
	}
	if got := read("server-args"); !strings.Contains(got, " -listen 192.168.1.5 -port-offset 1000 ") {
		t.Fatalf("server: %q", got)
	}
	if got := read("pods-args"); !strings.HasSuffix(got, " --listen 192.168.1.5 --port-offset 1000 --name studio.example") {
		t.Fatalf("Pod Programs: %q", got)
	}
	if !strings.Contains(shown, "at 192.168.1.5 only") {
		t.Fatalf("shown: %q", shown)
	}
	// A service manager's stop closes both, and is no error.
	os.Remove(filepath.Join(root, "server-stopped"))
	os.Remove(filepath.Join(root, "pods-stopped"))
	waitHosting = func(string) <-chan struct{} {
		self, _ := os.FindProcess(os.Getpid())
		self.Signal(syscall.SIGTERM)
		return nil
	}
	if err := runLinux(root, linuxOptions{server: &port}); err != nil {
		t.Fatal(err)
	}
	for _, name := range []string{"server-stopped", "pods-stopped"} {
		if _, err := os.Stat(filepath.Join(root, name)); err != nil {
			t.Fatalf("%s: %v", name, err)
		}
	}
	// So does one that comes while the server is still starting: it is not waited for.
	os.Remove(filepath.Join(root, "pods-stopped"))
	server, _ := os.ReadFile(l.server)
	write(t, l.server, "#!/bin/sh\ntouch '"+root+"/server-starting'\nexec sleep 30\n", 0755)
	go func() {
		for end := time.Now().Add(10 * time.Second); time.Now().Before(end); sleepBriefly() {
			if _, err := os.Stat(filepath.Join(root, "server-starting")); err == nil {
				self, _ := os.FindProcess(os.Getpid())
				self.Signal(syscall.SIGTERM)
				return
			}
		}
	}()
	began := time.Now()
	if err := runLinux(root, linuxOptions{server: &port}); err != nil || time.Since(began) > 10*time.Second {
		t.Fatalf("stopped while starting: %v after %v", err, time.Since(began))
	}
	if _, err := os.Stat(filepath.Join(root, "pods-stopped")); err == nil {
		t.Fatal("Pod Programs started for a server that was stopped")
	}
	write(t, l.server, string(server), 0755)
	// A port outside 8080 to 65535 is refused.
	port = "80"
	if err := runLinux(root, linuxOptions{server: &port}); err == nil {
		t.Fatal("port 80 was accepted")
	}
	// A server that says nothing is not waited for forever, and one that names no control endpoint is an error.
	startWait = 200 * time.Millisecond
	t.Cleanup(func() { startWait = 3 * time.Minute })
	port = ""
	write(t, l.server, "#!/bin/sh\nexec sleep 30\n", 0755)
	began = time.Now()
	if err := runLinux(root, linuxOptions{server: &port}); err == nil || !strings.Contains(err.Error(), "did not start") || time.Since(began) > 10*time.Second {
		t.Fatalf("silent server: %v after %v", err, time.Since(began))
	}
	write(t, l.server, "#!/bin/sh\necho '{\"game\":\"127.0.0.1:9003\"}'\necho nonsense\ncat > /dev/null\n", 0755)
	if err := runLinux(root, linuxOptions{server: &port}); err == nil || !strings.Contains(err.Error(), "control endpoint") {
		t.Fatalf("no control endpoint: %v", err)
	}
}

func TestHostAddress(t *testing.T) {
	for value, want := range map[string]string{"": "0.0.0.0 8080", "true": "0.0.0.0 8080", "38080": "0.0.0.0 38080",
		"192.168.1.5": "192.168.1.5 8080", ":9080": "0.0.0.0 9080", "100.64.0.7:38080": "100.64.0.7 38080"} {
		if listen, port, err := hostAddress(value); err != nil || listen+" "+strconv.Itoa(port) != want {
			t.Errorf("%q: %s %d, %v", value, listen, port, err)
		}
	}
	for _, value := range []string{"80", "studio", "studio.lan", "192.168.1.5:80", "::1", "1.2.3"} {
		if listen, port, err := hostAddress(value); err == nil {
			t.Errorf("%q was taken as %s %d", value, listen, port)
		}
	}
}
