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

// firstLine is the next line a started program says, "" when it says none in startWait.
func firstLine(lines *bufio.Reader) string {
	said := make(chan string, 1)
	go func() {
		line, _ := lines.ReadString('\n')
		said <- line
	}()
	select {
	case line := <-said:
		return line
	case <-time.After(startWait):
		return ""
	}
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
	if !strings.Contains(firstLine(lines), "\"game\"") {
		err = fmt.Errorf("The server did not start. See %s.", log.Name())
	} else if json.Unmarshal([]byte(firstLine(lines)), &answer); answer.Control == "" { // the second line
		err = fmt.Errorf("The server did not name its control endpoint. See %s.", log.Name())
	}
	if err != nil {
		serve.Process.Kill() // it may not be reading its input yet
		return err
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
	if !strings.Contains(firstLine(bufio.NewReader(out)), "\"url\"") {
		pods.Process.Kill()
		return fmt.Errorf("Pod Programs did not start. See %s.", podsLog.Name())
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
	if ctx.Err() != nil {
		return nil // Ctrl+C in a terminal stops them too
	}
	return err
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
