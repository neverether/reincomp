package service

import (
	"os"
	"path/filepath"
)

// OpenInRoot shares deletion on Windows. An import can replace the asset
// while requests using the existing handle finish reading its original bytes.
func openDesktopAssetFile(name string) (*os.File, error) {
	resolved, err := filepath.EvalSymlinks(name)
	if err != nil {
		return nil, err
	}
	return os.OpenInRoot(filepath.Dir(resolved), filepath.Base(resolved))
}
