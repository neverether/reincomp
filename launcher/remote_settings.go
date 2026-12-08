package main

// Display, Controller and the day reset from a Bunker server on another
// computer, fetched before each Play from its asset port:
//
//	GET /bunker/settings/<windows|linux>
//	200 {"platform": "<windows|linux>", "display": "<display.conf>" or null,
//	     "controller": "<controller.conf>" or null, "clientDays": <count>}
//
// They are kept in data/remote/pods, so this computer's own stay as they are.

import (
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"
)

// remoteData stands in for the data folder in what the players read of a server's settings.
func remoteData(data string) string { return filepath.Join(data, "remote") }

// syncServerSettings writes the server's Display and Controller for this
// platform, or removes them when it has none. On Windows the player starts
// the day again the first time it plays on a server, whose save is another,
// and then once for each clearing that server counts (client-days keeps
// "<host> <count>"). On an error the last ones stay.
func syncServerSettings(data, host string, assetPort int, linux bool) error {
	platform := "windows"
	if linux {
		platform = "linux"
	}
	settings, err := fetchServerSettings(host, assetPort, platform)
	if err != nil {
		return err
	}
	pods := filepath.Join(remoteData(data), "pods")
	if err := os.MkdirAll(pods, 0o700); err != nil {
		return err
	}
	for name, text := range map[string]*string{"display.conf": settings.Display, "controller.conf": settings.Controller} {
		if err := replaceFile(filepath.Join(pods, name), text); err != nil {
			return err
		}
	}
	if linux {
		return nil // the Linux player keeps no client days
	}
	seen := filepath.Join(remoteData(data), "client-days")
	days := host + " " + strconv.FormatInt(settings.ClientDays, 10)
	if last, _ := os.ReadFile(seen); strings.TrimSpace(string(last)) != days {
		marker := filepath.Join(data, "server", "client-days.reset")
		if err := os.MkdirAll(filepath.Dir(marker), 0o700); err != nil {
			return err
		}
		if err := os.WriteFile(marker, nil, 0o600); err != nil {
			return err
		}
	}
	return replaceFile(seen, &days)
}

type serverSettings struct {
	Platform            string
	Display, Controller *string
	ClientDays          int64
}

// fetchServerSettings asks the server at host for this platform's settings.
// Only a Bunker server for other devices (bunker-server -listen) has them.
func fetchServerSettings(host string, assetPort int, platform string) (serverSettings, error) {
	var settings serverSettings
	client := http.Client{Timeout: 5 * time.Second}
	resp, err := client.Get("http://" + net.JoinHostPort(host, strconv.Itoa(assetPort)) + "/bunker/settings/" + platform)
	if err != nil {
		return settings, err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return settings, fmt.Errorf("the server answered %s", resp.Status)
	}
	if err := json.NewDecoder(io.LimitReader(resp.Body, 1<<20)).Decode(&settings); err != nil {
		return settings, err
	}
	if settings.Platform != platform {
		return settings, fmt.Errorf("the server answered for %q", settings.Platform)
	}
	return settings, nil
}

// The asset ports a Bunker server for other devices is looked for on besides the
// saved one: the phones' (8080) and the Windows launcher's (38080).
var wellKnownAssetPorts = []int{baseAssetPort, defaultWindowsAssetPort}

// findServer returns the asset port of a Bunker server for other devices at host.
func findServer(host string, saved int, linux bool) (int, bool) {
	platform := "windows"
	if linux {
		platform = "linux"
	}
	for i, port := range append([]int{saved}, wellKnownAssetPorts...) {
		if i > 0 && port == saved {
			continue
		}
		if _, err := fetchServerSettings(host, port, platform); err == nil {
			return port, true
		}
	}
	return 0, false
}

// replaceFile writes TEXT to PATH through a temporary file, or removes PATH when TEXT is nil.
func replaceFile(path string, text *string) error {
	if text == nil {
		if err := os.Remove(path); err != nil && !errors.Is(err, os.ErrNotExist) {
			return err
		}
		return nil
	}
	if err := os.WriteFile(path+".part", []byte(*text), 0o600); err != nil {
		return err
	}
	return os.Rename(path+".part", path)
}
