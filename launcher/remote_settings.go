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
	client := http.Client{Timeout: 5 * time.Second}
	resp, err := client.Get("http://" + net.JoinHostPort(host, strconv.Itoa(assetPort)) + "/bunker/settings/" + platform)
	if err != nil {
		return err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return fmt.Errorf("the server answered %s", resp.Status)
	}
	var settings struct {
		Platform            string
		Display, Controller *string
		ClientDays          int64
	}
	if err := json.NewDecoder(io.LimitReader(resp.Body, 1<<20)).Decode(&settings); err != nil {
		return err
	}
	if settings.Platform != platform {
		return fmt.Errorf("the server answered for %q", settings.Platform)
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
