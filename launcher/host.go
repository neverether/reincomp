package main

// A Bunker server for other devices: "Nier Reincarnation.exe" -server and
// ./Play.sh --server start Bunker's server and Pod Programs for every
// network, with this installation's save and game files, and no game. They
// run until closed. Phones, other computers and this computer's own launcher
// then play on it.

import (
	"bufio"
	"crypto/rand"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
)

// hostFlag is -server, or -server=PORT for another asset port than 8080.
type hostFlag string

func (f *hostFlag) String() string     { return string(*f) }
func (f *hostFlag) Set(v string) error { *f = hostFlag(v); return nil }
func (f *hostFlag) IsBoolFlag() bool   { return true }

// waitHosting shows TEXT and returns a channel closed when the person closes
// it; nil when only stopping the program (Ctrl+C) ends it.
var waitHosting = func(text string) <-chan struct{} {
	fmt.Println(text + "\nPress Ctrl+C to stop.")
	return nil
}

// hostServer serves ASSETS and this installation's save to other devices on
// asset port VALUE (8080 when empty or "true") until closed.
func hostServer(root, assets, value string) error {
	assetPort := baseAssetPort
	if value != "" && value != "true" {
		port, err := strconv.Atoi(value)
		if err != nil || !validAssetPort(port) {
			return fmt.Errorf("Give the server an asset port from 8080 to 65535, or none for 8080.")
		}
		assetPort = port
	}
	offset := strconv.Itoa(assetPort - baseAssetPort)
	l := at(root)
	if err := os.MkdirAll(l.data, 0o755); err != nil {
		return err
	}
	if err := installBundledNotices(root, assets); err != nil {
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
	serve := exec.Command(l.server, "-data", l.serverData(), "-assets", assets, "-listen", "0.0.0.0",
		"-port-offset", offset, "-control", "127.0.0.1:0", "-stdin")
	serve.Env = append(os.Environ(), token)
	serve.Stderr = log
	out, serverExited, stopServer, err := startHeld(serve)
	if err != nil {
		return fmt.Errorf("The server did not start: %v", err)
	}
	defer stopServer()
	lines := bufio.NewReader(out)
	if line, _ := lines.ReadString('\n'); !strings.Contains(line, "\"game\"") {
		return fmt.Errorf("The server did not start. See %s.", log.Name())
	}
	var answer struct{ Control string }
	line, _ := lines.ReadString('\n') // the second line names the control endpoint
	json.Unmarshal([]byte(line), &answer)
	go io.Copy(io.Discard, lines)

	args := []string{"--data", l.serverData(), "--assets", assets, "--tools", filepath.Join(l.data, "pods"),
		"--control", answer.Control, "--listen", "0.0.0.0", "--port-offset", offset}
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
	if line, _ := bufio.NewReader(out).ReadString('\n'); !strings.Contains(line, "\"url\"") {
		return fmt.Errorf("Pod Programs did not start. See %s.", podsLog.Name())
	}
	go io.Copy(io.Discard, out)

	select {
	case <-waitHosting(hostingText(assetPort)):
		return nil
	case <-serverExited:
		return fmt.Errorf("The server stopped. See %s.", log.Name())
	case <-podsExited:
		return fmt.Errorf("Pod Programs stopped. See %s.", podsLog.Name())
	}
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
func hostingText(assetPort int) string {
	offset := assetPort - baseAssetPort
	text := fmt.Sprintf("Bunker's server is open to other devices, at asset port %d (port offset %d).\n"+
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
