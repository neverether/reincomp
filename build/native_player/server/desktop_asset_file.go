package service

import (
	"os"
	"path/filepath"
)

// OpenInRoot shares deletion on Windows. An import can replace the asset
// while requests using the existing handle finish reading its original bytes.
func openDesktopAssetFile(name string) (*os.File, error) {
	// Windows can open a file in an installed revision even when enumerating
	// an ancestor to normalize its name fails.
	f, err := os.OpenInRoot(filepath.Dir(name), filepath.Base(name))
	if err == nil {
		return f, nil
	}
	// A catalog or notice archive may itself link outside its parent.
	resolved, resolveErr := filepath.EvalSymlinks(name)
	if resolveErr != nil || resolved == name {
		return nil, err
	}
	return os.OpenInRoot(filepath.Dir(resolved), filepath.Base(resolved))
}
