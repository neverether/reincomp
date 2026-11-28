package service

import (
	"os"
	"path/filepath"
	"testing"
)

func TestDesktopResourceIndexReplacement(t *testing.T) {
	const id = "asset1"
	root := writeListBin(t, listBinItem(id, "ui)original", 1024, "a"))
	load := func() *listBinIndex {
		t.Helper()
		idx, ok := loadListBinIndex(root, "0", "android")
		if !ok {
			t.Fatal("could not open asset index")
		}
		return idx
	}
	original := load()
	path := filepath.Join(root, "assets", "revisions", "0", "android", "list.bin")
	if err := os.WriteFile(path+".new", listBinItem(id, "ui)replaced", 2048, "b"), 0644); err != nil {
		t.Fatal(err)
	}
	dir, err := os.OpenRoot(filepath.Dir(path))
	if err != nil {
		t.Fatal(err)
	}
	defer dir.Close()
	if err := dir.Rename("list.bin.new", "list.bin"); err != nil {
		t.Fatal(err)
	}
	checkIndex(t, original, map[string]listBinEntry{id: {Path: "ui)original", Size: 1024, MD5: "a"}})
	ResetOctoCaches()
	checkIndex(t, load(), map[string]listBinEntry{id: {Path: "ui)replaced", Size: 2048, MD5: "b"}})
}
