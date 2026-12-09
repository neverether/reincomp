package main

// A Bunker server on another computer: serverHost in launcher.json. Without
// one the launcher starts its own server, as before.

import (
	"fmt"
	"io"
	"net"
	"strconv"
	"strings"
	"time"
)

// checkServerHost returns the server's host: a host name or IP address in
// lower case. "" is this computer, as are 127.0.0.1 and localhost.
func checkServerHost(value string) (string, error) {
	host := strings.ToLower(strings.TrimSpace(value))
	if strings.ContainsAny(host, "/:@?#[]\\ \t") {
		return "", fmt.Errorf("Enter the server's host name or IPv4 address only, without http://, a port or a path.")
	}
	if host == "127.0.0.1" || host == "localhost" {
		return "", nil
	}
	return host, nil
}

// serverHostError is a failure to reach the saved server host. The launcher
// window opens with it, so the host can be changed or cleared.
type serverHostError struct{ error }

func (e serverHostError) Unwrap() error { return e.error }

// checkServerPorts makes sure the server takes connections on its game and asset ports.
func checkServerPorts(host string, assetPort int) error {
	for _, port := range []int{assetPort - baseAssetPort + 8003, assetPort} {
		connection, err := net.DialTimeout("tcp", net.JoinHostPort(host, strconv.Itoa(port)), 5*time.Second)
		if err != nil {
			return fmt.Errorf("The Bunker server at %s does not answer on port %d (%v).\nStart bunker-server there with port offset %d, or clear the server host under Server ports to play on this computer.",
				host, port, err, assetPort-baseAssetPort)
		}
		connection.Close()
	}
	return nil
}

// remotePorts are the ports this computer's server would take: the game,
// the assets, the accounts, and Pod Programs with the Archive beside them.
func remotePorts(assetPort int) []int {
	var ports []int
	for _, base := range []int{8003, baseAssetPort, 3000, 8090, 8091} {
		if port := base + assetPort - baseAssetPort; port <= 65535 {
			ports = append(ports, port)
		}
	}
	return ports
}

// forwardPorts takes the server's ports on this computer and passes each
// connection on to the same port at host, so the players need not know.
func forwardPorts(host string, ports []int) (stop func(), err error) {
	var listeners []net.Listener
	stop = func() {
		for _, l := range listeners {
			l.Close()
		}
	}
	for _, port := range ports {
		l, err := net.Listen("tcp4", "127.0.0.1:"+strconv.Itoa(port))
		if err != nil {
			stop()
			return nil, fmt.Errorf("Port %d on this computer is in use, so the Bunker server at %s cannot be reached through it (%v).", port, host, err)
		}
		listeners = append(listeners, l)
		target := net.JoinHostPort(host, strconv.Itoa(port))
		go func() {
			for client, err := l.Accept(); err == nil; client, err = l.Accept() {
				go pipe(client, target)
			}
		}()
	}
	return stop, nil
}

// pipe copies both ways until either end closes.
func pipe(client net.Conn, target string) {
	defer client.Close()
	server, err := net.DialTimeout("tcp", target, 10*time.Second)
	if err != nil {
		return
	}
	defer server.Close()
	done := make(chan struct{}, 2)
	go func() { io.Copy(server, client); done <- struct{}{} }()
	go func() { io.Copy(client, server); done <- struct{}{} }()
	<-done
}
