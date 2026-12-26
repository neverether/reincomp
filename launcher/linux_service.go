package main

// ./Play.sh --server --autostart: the server for other devices as a systemd user
// service. It starts with the computer, also when nobody logs in, starts again
// after a failure and needs no root.

import (
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"
)

const linuxService = "reincomp-" + gameRegion + "-server.service"

func linuxServiceFile() string {
	config, _ := os.UserConfigDir()
	return filepath.Join(config, "systemd", "user", linuxService)
}

// systemctl runs one command on the user's services and returns what it said.
func systemctl(args ...string) (string, error) {
	out, err := exec.Command("systemctl", append([]string{"--user"}, args...)...).CombinedOutput()
	said := strings.TrimSpace(string(out))
	if err != nil {
		err = fmt.Errorf("systemctl --user %s: %w\n%s", strings.Join(args, " "), err, said)
	}
	return said, err
}

// linuxServiceText runs Play.sh with ARGS in ROOT. Play.sh is found from the
// folder: ExecStart has quoting rules that WorkingDirectory does not. In both,
// systemd reads % as the start of a specifier, and in ExecStart $ as a variable.
func linuxServiceText(root string, args []string) string {
	command := "/usr/bin/env bash ./Play.sh"
	for _, arg := range args {
		command += strings.NewReplacer("%", "%%", "$", "$$").Replace(fmt.Sprintf(" %q", arg))
	}
	return `[Unit]
Description=Bunker server for other devices (re[in]comp)

[Service]
WorkingDirectory=` + strings.ReplaceAll(root, "%", "%%") + `
ExecStart=` + command + `
Restart=on-failure
RestartSec=5
# The launcher alone is told to stop. It then closes the server and Pod Programs.
KillMode=mixed

[Install]
WantedBy=default.target
`
}

func removeLinuxService() error {
	if !regularFile(linuxServiceFile()) {
		fmt.Println("No server starts with this computer.")
		return nil
	}
	if _, err := systemctl("disable", "--now", linuxService); err != nil {
		return err
	}
	if err := os.Remove(linuxServiceFile()); err != nil {
		return err
	}
	systemctl("daemon-reload") // systemd forgets the service
	fmt.Println("The server is stopped and no longer starts with this computer.")
	return nil
}

// linuxServiceHint says how to stop the service while it runs (stopHostingHint).
func linuxServiceHint() string {
	if state, _ := systemctl("is-active", linuxService); state != "active" {
		return ""
	}
	return "Stop that server first with systemctl --user stop " + linuxService + ", and start it again after."
}

// linuxServiceReady checks what the service needs, before anything is imported or made.
func linuxServiceReady() error {
	if _, err := systemctl("show-environment"); err != nil {
		return fmt.Errorf("Starting with this computer needs systemd's user services, and they do not answer. "+
			"Log in as the user who runs the server, not through su or sudo.\n%w", err)
	}
	return linger()
}

// linger lets the user's services run without a login. Where polkit is not
// installed, only root may allow that.
func linger() error {
	user := fmt.Sprint(os.Getuid())
	if on, _ := exec.Command("loginctl", "show-user", user, "--property=Linger", "--value").Output(); string(on) == "yes\n" {
		return nil
	}
	if exec.Command("loginctl", "--no-ask-password", "enable-linger", user).Run() == nil {
		return nil
	}
	return fmt.Errorf("Unable to automatically enable linger, which keeps the server running after you log out and starts it with the computer.\n"+
		"Enable it manually, then try again:\n  sudo loginctl enable-linger %s", user)
}

// installLinuxService makes the service, starts it and says where it answers.
func installLinuxService(root string, options linuxOptions) error {
	listen, assetPort, err := hostAddress(*options.server)
	if err != nil {
		return err
	}
	data := at(root).data
	args := []string{"--server"}
	if *options.server != "" {
		args = append(args, *options.server)
	}
	for _, name := range options.serverNames {
		args = append(args, "--server-name", name)
	}
	if err := os.MkdirAll(filepath.Dir(linuxServiceFile()), 0o755); err != nil {
		return err
	}
	if err := os.WriteFile(linuxServiceFile(), []byte(linuxServiceText(root, args)), 0o644); err != nil {
		return err
	}
	// A service that was not made whole, or does not start, is not left behind.
	remove := func() {
		systemctl("disable", "--now", linuxService)
		os.Remove(linuxServiceFile())
		systemctl("daemon-reload")
	}
	for _, command := range [][]string{{"daemon-reload"}, {"enable", linuxService}} {
		if _, err := systemctl(command...); err != nil {
			remove()
			return err
		}
	}
	fmt.Println("Starting the server…")
	releaseInstallation() // the service takes it
	if _, err = systemctl("restart", linuxService); err == nil {
		err = awaitLinuxService(data)
	}
	if err != nil {
		remove()
		return fmt.Errorf("The server did not start, so it will not start with this computer either: %w\nSee journalctl --user -u %s and %s.",
			err, linuxService, filepath.Join(data, "host"))
	}
	fmt.Println(hostingText(listen, assetPort))
	fmt.Println("It starts with this computer.")
	fmt.Println("To stop that: ./Play.sh --server --autostart off")
	return nil
}

// awaitLinuxService waits until the service answers or has ended once.
func awaitLinuxService(data string) error {
	for end := time.Now().Add(startWait); time.Now().Before(end); time.Sleep(200 * time.Millisecond) {
		if _, _, ok := hostedHere(data); ok {
			return nil
		}
		if state, _ := systemctl("is-active", linuxService); state != "active" {
			return errors.New("it ended with an error")
		}
	}
	return errors.New("no answer in time")
}
