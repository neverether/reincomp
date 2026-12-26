package main

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
)

// A RecompLauncher installation holds both editions and starts one program
// for either: the Global launcher in the installation's folder. The Japanese
// one, a whole installation of its own, is in the folder named after it.
func editionLauncher(self, edition string) (string, error) {
	if edition != "global" && edition != "jp" {
		return "", fmt.Errorf("-edition is global or jp, not %q.", edition)
	}
	root := filepath.Dir(self)
	if gameRegion != "global" {
		root = filepath.Dir(root)
	}
	target := filepath.Join(root, filepath.Base(self))
	if edition != "global" {
		target = filepath.Join(root, edition, filepath.Base(self))
	}
	if !regularFile(target) {
		return "", fmt.Errorf("This installation has no %s edition: %s is missing.", edition, target)
	}
	return target, nil
}

// The launcher's own options, with -edition taken out in each way flag reads it.
func withoutEdition(args []string) []string {
	var rest []string
	for i := 0; i < len(args); i++ {
		name := strings.TrimPrefix(strings.TrimPrefix(args[i], "-"), "-")
		if args[i] == "--" || !strings.HasPrefix(args[i], "-") {
			return append(rest, args[i:]...)
		}
		if name == "edition" {
			i++
		} else if !strings.HasPrefix(name, "edition=") {
			rest = append(rest, args[i])
		}
	}
	return rest
}

// RecompLauncher writes its Server ports setting to the Global launcher.json,
// the one file its profile can name. The other edition starts on that port too.
func shareAssetPort(from, to string) error {
	var chosen struct {
		AssetPort json.RawMessage `json:"assetPort"`
	}
	raw, err := os.ReadFile(filepath.Join(from, "launcher.json"))
	if errors.Is(err, os.ErrNotExist) || (err == nil && (json.Unmarshal(raw, &chosen) != nil || chosen.AssetPort == nil)) {
		return nil
	}
	if err != nil {
		return err
	}
	path := filepath.Join(to, "launcher.json")
	saved := map[string]json.RawMessage{}
	if raw, err = os.ReadFile(path); err == nil {
		if json.Unmarshal(raw, &saved) != nil {
			saved = map[string]json.RawMessage{}
		}
	} else if !errors.Is(err, os.ErrNotExist) {
		return err
	}
	if string(saved["assetPort"]) == string(chosen.AssetPort) {
		return nil
	}
	saved["assetPort"] = chosen.AssetPort
	if raw, err = json.Marshal(saved); err != nil {
		return err
	}
	if err = os.MkdirAll(to, 0755); err != nil {
		return err
	}
	if err = os.WriteFile(path+".part", raw, 0600); err != nil {
		return err
	}
	return os.Rename(path+".part", path)
}

// playEdition runs the other edition's launcher with this one's options and
// returns its exit code.
func playEdition(self, edition string, args []string) (int, error) {
	target, err := editionLauncher(self, edition)
	if err != nil {
		return 0, err
	}
	if err = shareAssetPort(filepath.Join(filepath.Dir(self), "data"), filepath.Join(filepath.Dir(target), "data")); err != nil {
		return 0, err
	}
	other := exec.Command(target, withoutEdition(args)...)
	other.Dir = filepath.Dir(target)
	other.Stdin, other.Stdout, other.Stderr = os.Stdin, os.Stdout, os.Stderr
	var failed *exec.ExitError
	if err = other.Run(); errors.As(err, &failed) {
		return failed.ExitCode(), nil
	}
	return 0, err
}
