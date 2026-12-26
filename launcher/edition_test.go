package main

import (
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"
)

func TestEditionLauncherIsBesideOrInItsFolder(t *testing.T) {
	root := t.TempDir()
	global, jp := filepath.Join(root, "launcher.exe"), filepath.Join(root, "jp", "launcher.exe")
	self, other, otherName := global, jp, "jp"
	if gameRegion == "jp" {
		self, other, otherName = jp, global, "global"
	}
	if _, err := editionLauncher(self, otherName); err == nil || !strings.Contains(err.Error(), "no "+otherName+" edition") {
		t.Fatalf("a missing edition = %v", err)
	}
	for _, file := range []string{global, jp} {
		if err := os.MkdirAll(filepath.Dir(file), 0755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(file, nil, 0755); err != nil {
			t.Fatal(err)
		}
	}
	if got, err := editionLauncher(self, otherName); err != nil || got != other {
		t.Fatalf("the other edition = %q, %v", got, err)
	}
	if _, err := editionLauncher(self, "kr"); err == nil {
		t.Fatal("accepted an unknown edition")
	}
}

func TestEditionOptionIsNotPassedOn(t *testing.T) {
	for _, c := range []struct{ in, want []string }{
		{[]string{"-fps=60", "--edition=jp", "-nosound"}, []string{"-fps=60", "-nosound"}},
		{[]string{"-edition", "jp", "-fps=60"}, []string{"-fps=60"}},
		{[]string{"--edition", "jp"}, nil},
		{[]string{"-edition=jp", "--", "-edition=jp"}, []string{"--", "-edition=jp"}},
		{[]string{"-edition=jp", "word", "-edition=jp"}, []string{"word", "-edition=jp"}},
	} {
		if got := withoutEdition(c.in); !reflect.DeepEqual(got, c.want) {
			t.Errorf("withoutEdition(%q) = %q, want %q", c.in, got, c.want)
		}
	}
}

func TestOtherEditionStartsOnTheChosenAssetPort(t *testing.T) {
	from, to := t.TempDir(), filepath.Join(t.TempDir(), "data")
	read := func() string {
		raw, _ := os.ReadFile(filepath.Join(to, "launcher.json"))
		return string(raw)
	}
	if err := shareAssetPort(from, to); err != nil || read() != "" {
		t.Fatalf("without a setting: %v, %q", err, read())
	}
	// RecompLauncher's settings write the number as text.
	os.WriteFile(filepath.Join(from, "launcher.json"), []byte(`{"assetPort": "38090", "theme": "dark"}`), 0600)
	if err := shareAssetPort(from, to); err != nil || read() != `{"assetPort":"38090"}` {
		t.Fatalf("a new file: %v, %q", err, read())
	}
	if port := readLauncherPreferences(to).AssetPort; !linuxPlayer && port != 38090 {
		t.Fatalf("asset port = %d", port)
	}
	os.WriteFile(filepath.Join(to, "launcher.json"), []byte(`{"assetPort":8080,"theme":"light"}`), 0600)
	if err := shareAssetPort(from, to); err != nil || read() != `{"assetPort":"38090","theme":"light"}` {
		t.Fatalf("its other preferences: %v, %q", err, read())
	}
}
