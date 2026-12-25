package main

// A Bunker server for other devices: "Nier Reincarnation.exe" -server and
// ./Play.sh --server start Bunker's server and Pod Programs for every
// network, with this installation's save and game files, and no game. They
// run until closed. Phones, other computers and this computer's own launcher
// then play on it.

import (
	"bufio"
	"context"
	"crypto/rand"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net"
	"os"
	"os/exec"
	"os/signal"
	"path/filepath"
	"strconv"
	"strings"
	"syscall"
	"time"
)

// hostFlag is -server, or -server=ADDRESS, -server=PORT or -server=ADDRESS:PORT
// for one address of this computer or another asset port than 8080.
type hostFlag string

// hostNames is -server-name, once for each name.
type hostNames []string

func (n *hostNames) String() string     { return strings.Join(*n, ",") }
func (n *hostNames) Set(v string) error { *n = append(*n, v); return nil }

// hostAddress reads -server's value: where the server listens (every network
// unless an address is given) and its asset port.
func hostAddress(value string) (listen string, assetPort int, err error) {
	listen, port := "0.0.0.0", ""
	switch {
	case value == "" || value == "true":
	case strings.Contains(value, ":"):
		listen, port, _ = strings.Cut(value, ":")
	case strings.Contains(value, "."):
		listen = value
	default:
		port = value
	}
	if listen == "" {
		listen = "0.0.0.0"
	}
	assetPort = baseAssetPort
	if port != "" {
		assetPort, err = strconv.Atoi(port)
	}
	if err != nil || !validAssetPort(assetPort) || net.ParseIP(listen).To4() == nil {
		return "", 0, fmt.Errorf("Give the server one of this computer's IPv4 addresses, an asset port from 8080 to 65535, both as ADDRESS:PORT, or nothing for every network at 8080.")
	}
	return listen, assetPort, nil
}

// startWait is how long Bunker's programs may take to say they started, as for Play.
var startWait = 3 * time.Minute

// firstLine is the next line a started program says, "" when it says none in
// startWait or CTX ends first.
func firstLine(ctx context.Context, lines *bufio.Reader) string {
	said := make(chan string, 1)
	go func() {
		line, _ := lines.ReadString('\n')
		said <- line
	}()
	select {
	case line := <-said:
		return line
	case <-time.After(startWait):
	case <-ctx.Done():
	}
	return ""
}

func (f *hostFlag) String() string     { return string(*f) }
func (f *hostFlag) Set(v string) error { *f = hostFlag(v); return nil }
func (f *hostFlag) IsBoolFlag() bool   { return true }

// waitHosting shows TEXT and returns a channel closed when the person closes
// it; nil when only stopping the program (Ctrl+C) ends it.
var waitHosting = func(text string) <-chan struct{} {
	fmt.Println(text + "\nPress Ctrl+C to stop.")
	return nil
}

// releaseInstallation lets this installation be started again while it serves
// other devices, to play on that server. On Linux Play.sh allows one start at a
// time; Windows lets its folder go before hostServer.
var releaseInstallation = func() {}

// autostartFlag is -autostart on Windows: with -server, the server starts now
// and each time this user signs in to Windows, without a window (on Linux,
// ./Play.sh --server --autostart makes a service: linux_service.go).
// -autostart=off ends that. The server started that way is given
// -autostart=first by the launcher that set it up and -autostart=run by Windows.
type autostartFlag string

func (f *autostartFlag) String() string { return string(*f) }
func (f *autostartFlag) Set(v string) error {
	switch v {
	case "true", "on":
		*f = "on"
	case "false", "off":
		*f = "off"
	case "run", "first":
		*f = autostartFlag(v)
	default:
		return errors.New("use -autostart or -autostart=off")
	}
	return nil
}
func (f *autostartFlag) IsBoolFlag() bool { return true }

// What starting with Windows needs of Windows (autostart_windows.go).
var (
	// startWithWindows makes EXE with ARGS start at each sign-in, starts it now
	// and says where it answers: at VALUE (hostAddress).
	startWithWindows = func(root, exe string, args []string, value string) error {
		return errors.New("-autostart needs Windows.")
	}
	// stopWithWindows is -autostart=off.
	stopWithWindows = func() error { return errors.New("-autostart needs Windows.") }
	// backgroundStop is for the server that started with Windows: a channel
	// closed when -autostart=off asks it to stop, and what to call when it
	// has ended. It fails while another such server runs.
	backgroundStop = func() (stop <-chan struct{}, ended func(), err error) {
		return nil, nil, errors.New("-autostart needs Windows.")
	}
	// stopHostingHint says how to stop the server that starts with the
	// computer while it runs, and "" when none does.
	stopHostingHint = func() string { return "" }
)

// How long the server that started with Windows waits before it starts again
// after a failure, and how many failures in a row end it.
var restartWait, restartLimit = 5 * time.Second, 5

// serveInBackground is the server for other devices that started with
// Windows: SERVE, which reports whether it had started, until STOP asks it to
// end. Like the Linux service it starts again after a failure, since the
// network may not be up yet at sign-in, but not for ever: the last failure is
// returned. The one the launcher has just set up (FIRST) ends at once when it
// cannot start, for that launcher to say so.
func serveInBackground(first bool, stop <-chan struct{}, serve func() (started bool, err error)) error {
	for attempt, failures := 0, 0; ; attempt++ {
		started, err := serve()
		if err == nil {
			return nil
		}
		if started {
			failures = 0
		}
		if failures++; first && attempt == 0 && !started || failures > restartLimit {
			return err
		}
		select {
		case <-stop:
			return nil
		case <-time.After(restartWait):
		}
	}
}

// serveOthers is -server on Windows: for ROOT's installation, started as EXE.
// ASSETS is -assets as given, and RELEASE lets the installation's folder go.
func serveOthers(root, exe, assets, value string, names []string, autostart autostartFlag, release func()) error {
	given := assets
	assets, err := windowsAssets(root, filepath.Dir(exe), assets)
	if err == nil && autostart != "first" { // the launcher that set it up has looked
		err = notHosting(root)
	}
	if err != nil {
		return err
	}
	// A portable EXE's folder is held no longer, so the same EXE can play on this server.
	release()
	switch autostart {
	case "on":
		args := []string{"-server"}
		if value != "" && value != "true" {
			args = []string{"-server=" + value}
		}
		for _, name := range names {
			args = append(args, "-server-name="+name)
		}
		if given != "" {
			if given, err = filepath.Abs(given); err != nil {
				return err
			}
			args = append(args, "-assets="+given)
		}
		return startWithWindows(root, exe, args, value)
	case "run", "first":
		stop, ended, err := backgroundStop()
		if err != nil {
			return err
		}
		defer ended()
		wait, started := waitHosting, false
		defer func() { waitHosting = wait }()
		waitHosting = func(string) <-chan struct{} { started = true; return stop } // it shows nothing
		return serveInBackground(autostart == "first", stop, func() (bool, error) {
			started = false
			err := hostServer(root, assets, value, names)
			return started, err
		})
	}
	return hostServer(root, assets, value, names)
}

// hostServer serves ASSETS and this installation's save to other devices at
// VALUE (hostAddress) until closed. Pod Programs opened in a browser answer
// at this computer's addresses, its own name and NAMES.
func hostServer(root, assets, value string, names []string) error {
	listen, assetPort, err := hostAddress(value)
	if err != nil {
		return err
	}
	offset := strconv.Itoa(assetPort - baseAssetPort)
	l := at(root)
	if err := os.MkdirAll(l.data, 0o755); err != nil {
		return err
	}
	if err := installBundledNotices(root, assets); err != nil {
		return err
	}
	// Ctrl+C or a service manager's stop closes both programs, a second one only the launcher.
	ctx, stopped := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stopped()
	context.AfterFunc(ctx, stopped)
	// Being stopped is no failure, also while the programs start, and when
	// Ctrl+C in a terminal has reached them first.
	unlessStopped := func(err error) error {
		if ctx.Err() != nil {
			return nil
		}
		return err
	}
	secret := make([]byte, 24)
	if _, err := rand.Read(secret); err != nil {
		return err
	}
	token := "BUNKER_CONTROL_TOKEN=" + hex.EncodeToString(secret)
	// Their logs are kept out of data itself, where each Play moves the last run's away.
	logs := filepath.Join(l.data, "host")
	if err := os.MkdirAll(logs, 0o755); err != nil {
		return err
	}
	log, err := os.Create(filepath.Join(logs, "server.log"))
	if err != nil {
		return err
	}
	defer log.Close()
	serve := exec.Command(l.server, "-data", l.serverData(), "-assets", assets, "-listen", listen,
		"-port-offset", offset, "-control", "127.0.0.1:0", "-stdin")
	serve.Env = append(os.Environ(), token)
	serve.Stderr = log
	out, serverExited, stopServer, err := startHeld(serve)
	if err != nil {
		return fmt.Errorf("The server did not start: %v", err)
	}
	defer stopServer()
	lines := bufio.NewReader(out)
	var answer struct{ Control string }
	if !strings.Contains(firstLine(ctx, lines), "\"game\"") {
		err = fmt.Errorf("The server did not start. See %s.", log.Name())
	} else if json.Unmarshal([]byte(firstLine(ctx, lines)), &answer); answer.Control == "" { // the second line
		err = fmt.Errorf("The server did not name its control endpoint. See %s.", log.Name())
	}
	if err != nil {
		serve.Process.Kill() // it may not be reading its input yet
		return unlessStopped(err)
	}
	go io.Copy(io.Discard, lines)

	args := []string{"--data", l.serverData(), "--assets", assets, "--tools", filepath.Join(l.data, "pods"),
		"--control", answer.Control, "--listen", listen, "--port-offset", offset}
	for _, name := range names {
		args = append(args, "--name", name)
	}
	if master := originalMaster(root, l.data, assets); master != "" {
		args = append(args, "--original-master", master)
	}
	pods := l.podsPython(filepath.Join(l.pods, "app", "desktop_runtime.py"), args...)
	pods.Dir = filepath.Join(l.pods, "app")
	pods.Env = append(os.Environ(), token)
	podsLog, err := os.Create(filepath.Join(logs, "pods.log"))
	if err != nil {
		return err
	}
	defer podsLog.Close()
	pods.Stderr = podsLog
	out, podsExited, stopPods, err := startHeld(pods)
	if err != nil {
		return fmt.Errorf("Pod Programs did not start: %v", err)
	}
	defer stopPods()
	if !strings.Contains(firstLine(ctx, bufio.NewReader(out)), "\"url\"") {
		pods.Process.Kill()
		return unlessStopped(fmt.Errorf("Pod Programs did not start. See %s.", podsLog.Name()))
	}
	go io.Copy(io.Discard, out)

	// The launcher on this computer plays on it without asking the network (hostedHere).
	note := hostedFile(l.data)
	if err := os.WriteFile(note, []byte(fmt.Sprintf("{\"address\":%q,\"assetPort\":%d}\n", listen, assetPort)), 0o644); err != nil {
		return err
	}
	defer os.Remove(note)
	releaseInstallation()

	select {
	case <-waitHosting(hostingText(listen, assetPort)):
		return nil
	case <-ctx.Done():
	case <-serverExited:
		err = fmt.Errorf("The server stopped. See %s.", log.Name())
	case <-podsExited:
		err = fmt.Errorf("Pod Programs stopped. See %s.", podsLog.Name())
	}
	return unlessStopped(err)
}

// startHeld starts CMD with its standard input held open. The returned
// channel is closed when it exits; stop closes its input, which stops
// Bunker's programs, and waits for that.
func startHeld(cmd *exec.Cmd) (out io.Reader, exited <-chan struct{}, stop func(), err error) {
	hideHelperWindow(cmd)
	hold, err1 := cmd.StdinPipe()
	out, err2 := cmd.StdoutPipe()
	if err := errors.Join(err1, err2); err != nil {
		return nil, nil, nil, err
	}
	if err := cmd.Start(); err != nil {
		return nil, nil, nil, err
	}
	done := make(chan struct{})
	go func() { cmd.Wait(); close(done) }()
	return out, done, func() { hold.Close(); <-done }, nil
}

// hostingText says what the other devices enter to play on this computer.
func hostingText(listen string, assetPort int) string {
	offset := assetPort - baseAssetPort
	if listen != "0.0.0.0" {
		return fmt.Sprintf("Bunker's server is open to other devices at %s only, at asset port %d (port offset %d).\n"+
			"Enter %s as their server. Pod Programs are at port %d of it. The launcher on this computer plays on it by itself.",
			listen, assetPort, offset, listen, 8090+offset)
	}
	text := fmt.Sprintf("Bunker's server is open to other devices on every network this computer is on, at asset port %d (port offset %d).\n"+
		"Enter this computer's name or address as their server:\n", assetPort, offset)
	if name, err := os.Hostname(); err == nil {
		text += "  " + name + "\n"
	}
	// The address this computer reaches its network from. Nothing is sent.
	if route, err := net.Dial("udp4", "192.0.2.1:9"); err == nil {
		text += "  " + route.LocalAddr().(*net.UDPAddr).IP.String() + "\n"
		route.Close()
	}
	return text + fmt.Sprintf("Pod Programs are at port %d of the same address. The launcher on this computer plays on it by itself.", 8090+offset)
}
