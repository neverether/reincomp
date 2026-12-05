package main

import (
	"encoding/json"
	"io"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"runtime"
	"slices"
	"strconv"
	"strings"
	"testing"
	"time"
)

func TestServerHostPreference(t *testing.T) {
	root := t.TempDir()
	data := filepath.Join(root, "data")
	write(t, filepath.Join(root, masterName), "", 0600)
	write(t, filepath.Join(data, "launcher.json"), `{"theme":"dark"}`, 0600)
	menu, err := startLauncher(root, "", root, filepath.Join(root, masterName), "", false, true, nil)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(menu.close)
	for _, tc := range []struct {
		body, saved string
		status      int
	}{
		{`{"serverHost":" Nier.LAN "}`, "nier.lan", 200},
		{`{"serverHost":"nier.lan:8080"}`, "nier.lan", 400},
		{`{"serverHost":"localhost"}`, "", 200},
	} {
		req, _ := http.NewRequest(http.MethodPost, menu.homeURL+"preferences", strings.NewReader(tc.body))
		req.Header.Set("Origin", "http://"+req.URL.Host)
		resp, err := http.DefaultClient.Do(req)
		if err != nil {
			t.Fatal(err)
		}
		resp.Body.Close()
		// The game files are on the server.
		if got := readLauncherPreferences(data).ServerHost; resp.StatusCode != tc.status || got != tc.saved || menu.verified != (got != "") {
			t.Fatalf("%s: HTTP %d, host %q, ready %v", tc.body, resp.StatusCode, got, menu.verified)
		}
	}
	if saved, _ := os.ReadFile(filepath.Join(data, "launcher.json")); strings.Contains(string(saved), "serverHost") {
		t.Fatalf("launcher.json = %s", saved)
	}
}

// listenRemote listens on 127.0.0.2, a computer other than 127.0.0.1 for the launcher.
func listenRemote(t *testing.T) net.Listener {
	t.Helper()
	l, err := net.Listen("tcp4", "127.0.0.2:0")
	if err != nil {
		t.Skip("no 127.0.0.2 here")
	}
	t.Cleanup(func() { l.Close() })
	return l
}

// remoteServer listens on 127.0.0.2 at an asset port and the game port that goes with it.
func remoteServer(t *testing.T) (asset net.Listener, offset int) {
	t.Helper()
	for range 20 {
		asset := listenRemote(t)
		port := asset.Addr().(*net.TCPAddr).Port
		if game, err := net.Listen("tcp4", "127.0.0.2:"+strconv.Itoa(port-77)); err == nil {
			t.Cleanup(func() { game.Close() })
			return asset, port - baseAssetPort
		}
		asset.Close()
	}
	t.Skip("no free game port")
	return nil, 0
}

func TestLinuxRemotePlay(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("shell stand-ins")
	}
	root, runtimeDir := linuxInstall(t)
	l := at(root)
	_, offset := remoteServer(t)
	t.Setenv("REINCOMP_BUNKER_PORT_OFFSET", strconv.Itoa(offset))
	write(t, filepath.Join(l.data, "launcher.json"), `{"serverHost":"127.0.0.2"}`, 0600)
	write(t, filepath.Join(root, masterName), "master", 0644)
	write(t, filepath.Join(l.pods, "app", "desktop_runtime.py"), "", 0644)
	write(t, l.server, "#!/bin/sh\ntouch '"+root+"/server-started'\n", 0755)
	write(t, l.python, "#!/bin/sh\necho '<title>Bunker</title>'\n", 0755)
	write(t, l.window, "#!/bin/sh\nprintf 'window\\t77\\n'\ncat >/dev/null\n", 0755)
	t.Setenv("DISPLAY", ":77")
	write(t, filepath.Join(l.data, "player-"+filepath.Base(runtimeDir), "Reincarnation.x86_64"),
		"#!/bin/sh\ncp \"$REINCOMP_VIEW_STATE\" \"$REINCOMP_INSTALL_ROOT/view-seen\"\n", 0755)
	t.Chdir(root)
	if err := runLinux(root, linuxOptions{noLauncher: true}); err != nil {
		t.Fatal(err)
	}
	read := func(name string) string {
		b, _ := os.ReadFile(filepath.Join(root, name))
		return strings.TrimSpace(string(b))
	}
	if _, err := os.Stat(filepath.Join(root, "server-started")); err == nil {
		t.Fatal("a server started on this computer")
	}
	if log, _ := os.ReadFile(filepath.Join(l.data, "server.log")); !strings.Contains(string(log), "127.0.0.2") {
		t.Fatalf("server.log = %q", log)
	}
	// Pod Programs are the server's, forwarded from 8090 plus the port offset here.
	var seen map[string]string
	if json.Unmarshal([]byte(read("view-seen")), &seen) != nil || seen["url"] != "http://127.0.0.1:"+strconv.Itoa(8090+offset) || seen["token"] == "" {
		t.Fatalf("bunker-view.json = %s", read("view-seen"))
	}
}

func TestServerPortsCheck(t *testing.T) {
	asset, offset := remoteServer(t)
	if err := checkServerPorts("127.0.0.2", baseAssetPort+offset); err != nil {
		t.Fatal(err)
	}
	asset.Close()
	if err := checkServerPorts("127.0.0.2", baseAssetPort+offset); err == nil || !strings.Contains(err.Error(), "does not answer on port "+strconv.Itoa(baseAssetPort+offset)) {
		t.Fatalf("closed asset port: %v", err)
	}
}

func TestServerCheck(t *testing.T) {
	root := t.TempDir()
	write(t, filepath.Join(root, masterName), "", 0600)
	menu, err := startLauncher(root, "", root, filepath.Join(root, masterName), "", true, true, nil)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(menu.close)
	asset, offset := remoteServer(t)
	// Forwarding to the server, before Deploy.
	menu.mu.Lock()
	menu.deployed = false
	menu.checkHost, menu.checkPort = "127.0.0.2", baseAssetPort+offset
	menu.mu.Unlock()
	check := func() (int, string) {
		req, _ := http.NewRequest(http.MethodPost, menu.homeURL+"check", nil)
		req.Header.Set("Origin", "http://"+req.URL.Host)
		resp, err := http.DefaultClient.Do(req)
		if err != nil {
			t.Fatal(err)
		}
		body, _ := io.ReadAll(resp.Body)
		resp.Body.Close()
		return resp.StatusCode, string(body)
	}
	// Check asks the server on the other computer, as Lunar Tear here is only its forwarder.
	if status, _ := check(); status != http.StatusNoContent || !strings.Contains(menu.status, "127.0.0.2 answers") {
		t.Fatalf("check: HTTP %d, %q", status, menu.status)
	}
	asset.Close()
	if status, body := check(); status != http.StatusBadGateway || !strings.Contains(body, "does not answer") {
		t.Fatalf("check, server gone: HTTP %d, %q", status, body)
	}
}

func TestForwardPorts(t *testing.T) {
	if got := remotePorts(38080); !slices.Equal(got, []int{38003, 38080, 33000, 38090, 38091}) {
		t.Fatalf("remotePorts(38080) = %v", got)
	}
	echo, refused := listenRemote(t), listenRemote(t)
	go func() {
		for c, err := echo.Accept(); err == nil; c, err = echo.Accept() {
			go func() { io.Copy(c, c); c.Close() }()
		}
	}()
	refused.Close()
	ports := []int{echo.Addr().(*net.TCPAddr).Port, refused.Addr().(*net.TCPAddr).Port}
	stop, err := forwardPorts("127.0.0.2", ports)
	if err != nil {
		t.Fatal(err)
	}
	got := make([]byte, 5)
	c, _ := net.DialTimeout("tcp4", "127.0.0.1:"+strconv.Itoa(ports[0]), time.Second)
	if _, err := c.Write([]byte("hello")); err != nil {
		t.Fatal(err)
	}
	if _, err := io.ReadFull(c, got); err != nil || string(got) != "hello" {
		t.Fatalf("echo: %q %v", got, err)
	}
	c.Close()
	// Nothing at the server's port: the connection here is closed.
	c, _ = net.DialTimeout("tcp4", "127.0.0.1:"+strconv.Itoa(ports[1]), time.Second)
	c.SetDeadline(time.Now().Add(5 * time.Second))
	if n, err := c.Read(got); err != io.EOF {
		t.Fatalf("refused: %d %v", n, err)
	}
	stop()
	for _, port := range ports {
		l, err := net.Listen("tcp4", "127.0.0.1:"+strconv.Itoa(port))
		if err != nil {
			t.Fatalf("port %d after stop: %v", port, err)
		}
		l.Close()
	}
}
