package main

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
)

// A previous release may already have multiplied the enemies in a fixed-party
// story. Rebuild the active master and calendar copies before the server opens them.
func (l layout) migrateStoryEnemies(assets string) error {
	tools := filepath.Join(l.data, "pods")
	state, err := os.ReadFile(filepath.Join(tools, "patcher", "challenges.json"))
	if errors.Is(err, os.ErrNotExist) {
		return nil
	}
	if err != nil {
		return fmt.Errorf("reading Bunker challenge settings: %w", err)
	}
	var receipt struct {
		Applied struct {
			HardEnemies       float64 `json:"hardEnemies"`
			FixedStoryParties bool    `json:"fixedStoryParties"`
		} `json:"applied"`
	}
	// Pod Programs treats an unreadable JSON receipt as having no applied settings.
	if json.Unmarshal(state, &receipt) != nil || receipt.Applied.HardEnemies <= 1 || receipt.Applied.FixedStoryParties {
		return nil
	}
	lock, err := lockResourceFiles(l.data)
	if err != nil {
		return err
	}
	defer lock.Close()
	cmd := l.podsPython(filepath.Join(l.pods, "app", "migrate_story_enemies.py"), l.serverData(), assets, tools)
	hideHelperWindow(cmd)
	if output, err := cmd.CombinedOutput(); err != nil {
		return fmt.Errorf("updating Hard enemies for fixed story parties: %w\n%s", err, output)
	}
	return nil
}
