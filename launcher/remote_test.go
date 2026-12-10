package main

import (
	"encoding/json"
	"io"
	"net"
	"net/http"
	"net/http/httptest"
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
	asset, offset := remoteServer(t)
	go http.Serve(asset, http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path == "/bunker/settings/linux" {
			w.Write([]byte(`{"platform":"linux","display":"fps=60\n","controller":"swap=on\n"}`))
		}
	}))
	write(t, filepath.Join(l.data, "pods", "display.conf"), "fps=30\n", 0644)
	// The saved port is not the server's: it is found on a well-known one, for this session.
	t.Setenv("REINCOMP_BUNKER_PORT_OFFSET", strconv.Itoa(offset+1))
	wellKnownAssetPorts = []int{baseAssetPort + offset}
	t.Cleanup(func() { wellKnownAssetPorts = nil })
	write(t, filepath.Join(l.data, "launcher.json"), `{"serverHost":"127.0.0.2"}`, 0600)
	write(t, filepath.Join(root, masterName), "master", 0644)
	write(t, filepath.Join(l.pods, "app", "desktop_runtime.py"), "", 0644)
	write(t, l.server, "#!/bin/sh\ntouch '"+root+"/server-started'\n", 0755)
	write(t, l.python, "#!/bin/sh\necho '<title>Bunker</title>'\n", 0755)
	write(t, l.window, "#!/bin/sh\nprintf 'window\\t77\\n'\ncat >/dev/null\n", 0755)
	t.Setenv("DISPLAY", ":77")
	write(t, filepath.Join(l.data, "player-"+filepath.Base(runtimeDir), "Reincarnation.x86_64"),
		"#!/bin/sh\necho \"$REINCOMP_BUNKER_PORT_OFFSET\" > \"$REINCOMP_INSTALL_ROOT/player-offset\"\necho \"$REINCOMP_CONTROLLER_CONF\" > \"$REINCOMP_INSTALL_ROOT/player-conf\"\ncp \"$REINCOMP_VIEW_STATE\" \"$REINCOMP_INSTALL_ROOT/view-seen\"\n", 0755)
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
	if got := read("player-offset"); got != strconv.Itoa(offset) {
		t.Fatalf("the player's port offset = %q", got)
	}
	// The server's Display and Controller are kept apart from this computer's.
	remote := filepath.Join(l.data, "remote", "pods")
	if got := read("player-conf"); got != filepath.Join(remote, "controller.conf") {
		t.Fatalf("the player's Controller = %q", got)
	}
	for path, want := range map[string]string{filepath.Join(remote, "controller.conf"): "swap=on\n", filepath.Join(l.data, "pods", "display.conf"): "fps=30\n"} {
		if got, _ := os.ReadFile(path); string(got) != want {
			t.Fatalf("%s = %q, want %q", path, got, want)
		}
	}
	if state, _ := os.ReadFile(linuxDisplayFile(l.data)); !strings.Contains(string(state), "fps=60\n") {
		t.Fatalf("the player's display = %q", state)
	}
}

func TestUnreachableServerOpensTheLauncher(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("shell stand-ins")
	}
	root := t.TempDir()
	l := at(root)
	gone := listenRemote(t)
	gone.Close()
	write(t, filepath.Join(l.data, "launcher.json"), `{"serverHost":"127.0.0.2","assetPort":`+strconv.Itoa(gone.Addr().(*net.TCPAddr).Port)+`}`, 0600)
	write(t, l.packagedMaster, "master", 0644)
	write(t, filepath.Join(l.pods, "app", "desktop_runtime.py"), "", 0644)
	write(t, l.python, "#!/bin/sh\necho '<title>Bunker</title>'\n", 0755)
	// The window names its page, and closes with the launcher or when the player closes it.
	write(t, l.window, `#!/bin/sh
printf 'window\t77\n'
echo "$2" >> '`+root+`/homes'
cat <&0 >/dev/null &
while [ ! -f '`+root+`/closed' ] && kill -0 $! 2>/dev/null; do sleep 0.05; done
kill $! 2>/dev/null
`, 0755)
	done := make(chan error, 1)
	go func() {
		done <- playSessions(root, l.data, l.assets, "", l.server, filepath.Join(l.data, "bunker-view.json"), "", "", "", "", true, false, nil)
	}()
	// The window opens with the error, first for the direct start, then for Deploy in it.
	opened := func(n int) string {
		t.Helper()
		for range 200 {
			select {
			case err := <-done:
				t.Fatalf("the launcher ended: %v", err)
			default:
			}
			b, _ := os.ReadFile(filepath.Join(root, "homes"))
			if homes := strings.Fields(string(b)); len(homes) == n {
				home := homes[n-1]
				resp, err := http.Get(home + "state")
				if err != nil {
					t.Fatal(err)
				}
				var state struct {
					Message                  string
					Ready, Deployed, Running bool
				}
				json.NewDecoder(resp.Body).Decode(&state)
				resp.Body.Close()
				if state.Message != "" {
					if !strings.Contains(state.Message, "does not answer") || !state.Ready || state.Deployed || state.Running {
						t.Fatalf("window %d: %+v", n, state)
					}
					return home
				}
			}
			sleepBriefly()
		}
		t.Fatalf("window %d did not open with the error", n)
		return ""
	}
	home := opened(1)
	req, _ := http.NewRequest(http.MethodPost, home+"deploy", nil)
	req.Header.Set("Origin", "http://"+req.URL.Host)
	resp, err := http.DefaultClient.Do(req)
	if err != nil {
		t.Fatal(err)
	}
	resp.Body.Close()
	if resp.StatusCode != http.StatusNoContent {
		t.Fatalf("Deploy: HTTP %d", resp.StatusCode)
	}
	opened(2)
	write(t, filepath.Join(root, "closed"), "", 0644)
	if err := <-done; err != nil {
		t.Fatalf("closing the window: %v", err)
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

func TestServerClientDays(t *testing.T) {
	data := t.TempDir()
	answer := ""
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path == "/bunker/settings/windows" {
			w.Write([]byte(answer))
		}
	}))
	defer server.Close()
	port := server.Listener.Addr().(*net.TCPAddr).Port
	marker := filepath.Join(data, "server", "client-days.reset")
	display := filepath.Join(remoteData(data), "pods", "display.conf")
	for _, tc := range []struct {
		host, answer  string
		fails, marked bool
		display       string
	}{
		// The day starts again the first time on a server, then once per clearing it counts, and on another server.
		{"127.0.0.1", `{"platform":"windows","display":"fps=60\n","clientDays":4}`, false, true, "fps=60\n"},
		{"127.0.0.1", `{"platform":"windows","display":"fps=60\n","clientDays":4}`, false, false, "fps=60\n"},
		{"127.0.0.1", `{"platform":"windows","display":null,"clientDays":5}`, false, true, ""},
		{"localhost", `{"platform":"windows","display":"fps=30\n","clientDays":5}`, false, true, "fps=30\n"},
		{"localhost", `{"platform":"windows","display":"fps=30\n","clientDays":5}`, false, false, "fps=30\n"},
		{"localhost", `{"platform":"linux","display":"fps=90\n","clientDays":9}`, true, false, "fps=30\n"},
	} {
		answer = tc.answer
		os.Remove(marker)
		err := syncServerSettings(data, tc.host, port, false)
		got, _ := os.ReadFile(display)
		_, marked := os.Stat(marker)
		if (err != nil) != tc.fails || (marked == nil) != tc.marked || string(got) != tc.display {
			t.Fatalf("%s %s: error %v, reset %v, display %q", tc.host, tc.answer, err, marked == nil, got)
		}
	}
}

// settingsServer answers the settings route as a Bunker server for other devices does, on l.
func settingsServer(l net.Listener) {
	go http.Serve(l, http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if platform, ok := strings.CutPrefix(r.URL.Path, "/bunker/settings/"); ok {
			w.Write([]byte(`{"platform":"` + platform + `"}`))
		} else {
			http.NotFound(w, r)
		}
	}))
}

func TestFindServer(t *testing.T) {
	saved := listenRemote(t)
	settingsServer(saved)
	port := saved.Addr().(*net.TCPAddr).Port
	if got, ok := findServer("127.0.0.2", port, false); !ok || got != port {
		t.Fatalf("saved port: %d %v", got, ok)
	}
	// A server without the settings route is not one for other devices.
	other := listenRemote(t)
	go http.Serve(other, http.NotFoundHandler())
	closed := listenRemote(t)
	closedPort := closed.Addr().(*net.TCPAddr).Port
	closed.Close()
	if got, ok := findServer("127.0.0.2", other.Addr().(*net.TCPAddr).Port, true); ok {
		t.Fatalf("a server without the route: %d", got)
	}
	// The Windows default is found when the saved port has none.
	windows := listenRemote(t)
	settingsServer(windows)
	wellKnownAssetPorts = []int{closedPort, windows.Addr().(*net.TCPAddr).Port}
	t.Cleanup(func() { wellKnownAssetPorts = nil })
	if got, ok := findServer("127.0.0.2", closedPort, false); !ok || got != wellKnownAssetPorts[1] {
		t.Fatalf("well-known port: %d %v", got, ok)
	}
}

func TestLinuxServerOnThisComputer(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("shell stand-ins")
	}
	root, runtimeDir := linuxInstall(t)
	l := at(root)
	// A Bunker server for other devices, already running here at an asset port and its game port.
	var asset net.Listener
	for range 20 {
		a, err := net.Listen("tcp4", "127.0.0.1:0")
		if err != nil {
			t.Fatal(err)
		}
		if game, err := net.Listen("tcp4", "127.0.0.1:"+strconv.Itoa(a.Addr().(*net.TCPAddr).Port-77)); err == nil {
			t.Cleanup(func() { game.Close() })
			asset = a
			break
		}
		a.Close()
	}
	if asset == nil {
		t.Skip("no free game port")
	}
	t.Cleanup(func() { asset.Close() })
	settingsServer(asset)
	offset := asset.Addr().(*net.TCPAddr).Port - baseAssetPort
	t.Setenv("REINCOMP_BUNKER_PORT_OFFSET", strconv.Itoa(offset))
	library(t, l.assets)
	write(t, filepath.Join(l.assets, "assets", "release", masterName), "master", 0644)
	write(t, filepath.Join(root, masterName), "master", 0644)
	write(t, filepath.Join(root, "notices.zip"), "notice pack", 0644)
	write(t, filepath.Join(l.pods, "app", "desktop_runtime.py"), "", 0644)
	write(t, l.server, "#!/bin/sh\ntouch '"+root+"/server-started'\n", 0755)
	write(t, l.python, "#!/bin/sh\ntouch '"+root+"/pods-started'\n", 0755)
	write(t, l.window, "#!/bin/sh\nprintf 'window\\t77\\n'\ncat >/dev/null\n", 0755)
	t.Setenv("DISPLAY", ":77")
	write(t, filepath.Join(l.data, "player-"+filepath.Base(runtimeDir), "Reincarnation.x86_64"),
		"#!/bin/sh\ncp \"$REINCOMP_VIEW_STATE\" \"$REINCOMP_INSTALL_ROOT/view-seen\"\n", 0755)
	t.Chdir(root)
	if err := runLinux(root, linuxOptions{noLauncher: true}); err != nil {
		t.Fatal(err)
	}
	for _, name := range []string{"server-started", "pods-started"} {
		if _, err := os.Stat(filepath.Join(root, name)); err == nil {
			t.Fatalf("%s on this computer", name)
		}
	}
	if log, _ := os.ReadFile(filepath.Join(l.data, "server.log")); !strings.Contains(string(log), "server at 127.0.0.1") {
		t.Fatalf("server.log = %q", log)
	}
	var seen map[string]string
	if b, _ := os.ReadFile(filepath.Join(root, "view-seen")); json.Unmarshal(b, &seen) != nil || seen["url"] != "http://127.0.0.1:"+strconv.Itoa(8090+offset) {
		t.Fatalf("bunker-view.json = %s", b)
	}
	// Its save is not this launcher's to import or export.
	write(t, filepath.Join(l.data, "launcher.json"), `{"theme":"dark"}`, 0600)
	write(t, filepath.Join(l.data, "server-ports.json"), `{"assetPort":`+strconv.Itoa(asset.Addr().(*net.TCPAddr).Port)+`}`, 0600) // the Linux launcher's saved port
	menu, err := startLauncher(root, "", root, filepath.Join(root, masterName), "", true, true, nil)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(menu.close)
	menu.mu.Lock()
	menu.deployed, menu.services = false, false
	menu.mu.Unlock()
	req, _ := http.NewRequest(http.MethodPost, menu.homeURL+"export-save", nil)
	req.Header.Set("Origin", "http://"+req.URL.Host)
	resp, err := http.DefaultClient.Do(req)
	if err != nil {
		t.Fatal(err)
	}
	body, _ := io.ReadAll(resp.Body)
	resp.Body.Close()
	if resp.StatusCode != http.StatusConflict || !strings.Contains(string(body), "127.0.0.1") {
		t.Fatalf("export-save: HTTP %d %q", resp.StatusCode, body)
	}
}

func TestServerTitle(t *testing.T) {
	asked, values, done := make(chan struct{}), make(chan string), make(chan struct{})
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		select {
		case asked <- struct{}{}:
			select {
			case v := <-values:
				w.Write([]byte(`{"platform":"windows","title":` + v + `}`))
			case <-done:
			}
		case <-done:
			http.NotFound(w, r)
		}
	}))
	defer server.Close()
	defer close(done)
	marker := filepath.Join(t.TempDir(), "server", "title.now")
	stop := make(chan struct{})
	defer close(stop)
	go watchTitle("127.0.0.1", server.Listener.Addr().(*net.TCPAddr).Port, marker, time.Millisecond, stop)
	// A value has been acted on once the next one is asked for.
	steps := []struct {
		value  string
		marked bool
	}{
		{"1765000000000", false}, // the first value read is only noted
		{"1765000000000", false}, // the same value
		{"1765000000002", true},  // a change in Pod Programs: back to the title screen
		{"0", false},             // the server restarted
		{"1765000000001", true},
		{"x", false}, // a read that does not parse changes nothing
		{"1765000000001", false},
	}
	for i, step := range append(steps, steps[0]) {
		<-asked
		if i > 0 {
			_, err := os.Stat(marker)
			if (err == nil) != steps[i-1].marked {
				t.Fatalf("after %s: marker %v", steps[i-1].value, err)
			}
			os.Remove(marker)
		}
		values <- step.value
	}
	<-asked // the last one is acted on before the folder goes
}

// Looking for a server on this computer does not hold Play up when a port there does not answer.
func TestServerOnThisComputerIsAskedBriefly(t *testing.T) {
	silent, err := net.Listen("tcp4", "127.0.0.1:0") // accepts, and never answers
	if err != nil {
		t.Fatal(err)
	}
	defer silent.Close()
	started := time.Now()
	if _, ok := findServer("127.0.0.1", silent.Addr().(*net.TCPAddr).Port, false); ok {
		t.Fatal("a server was found")
	}
	if took := time.Since(started); took > 3*time.Second {
		t.Fatalf("asked for %v", took)
	}
}
