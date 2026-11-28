package service

import (
	"crypto/md5"
	"fmt"
	"net/http"
	"net/http/httptest"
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

func TestDesktopQuestAndBattleAssets(t *testing.T) {
	root := os.Getenv("BUNKER_TEST_ASSETS")
	if root == "" {
		t.Skip("set BUNKER_TEST_ASSETS to the imported Global 3.7.1 asset directory")
	}
	ResetOctoCaches()
	t.Cleanup(ResetOctoCaches)
	handler := NewOctoHTTPServer("", root).Handler()
	for id, digest := range map[string]string{
		// Eternal Steps banner and exchange item.
		"FLWweu": "e1f4438429eaccadcac9777ca468b707",
		"YWEdjt": "eea6b4bea9b4d51a798a21f9a3f3195b",
		// Both parts of the character skill used in Rion's fourth Hard Master door.
		"4CF5nF": "90a3e043df110a91d69c4f05bcdffb91",
		"ZP1EnZ": "d42fe15529f553ec899cb8dfde67609d",
	} {
		req := httptest.NewRequest(http.MethodGet, "/rrrrrrrrrrrrrrrrrrrr/unso-200116832-assetbundle/"+id, nil)
		resp := httptest.NewRecorder()
		handler.ServeHTTP(resp, req)
		if got := fmt.Sprintf("%x", md5.Sum(resp.Body.Bytes())); resp.Code != http.StatusOK || got != digest {
			t.Errorf("asset %s returned HTTP %d, digest %s", id, resp.Code, got)
		}
	}
}
