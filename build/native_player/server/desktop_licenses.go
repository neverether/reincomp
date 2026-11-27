package service

import (
	"html/template"
	"io/fs"
	"net/http"
	"os"
	"path/filepath"
)

var desktopLicensesPage = template.Must(template.New("licenses").Parse(`<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Desktop software licenses</title><style>
:root{color-scheme:dark}body{background:#181715;color:#f1ead7;font:1rem/1.5 system-ui,sans-serif;margin:1.5rem}
h1{font-size:1.4rem}details{border-top:1px solid #59564e;padding:.45rem 0}
summary{cursor:pointer;overflow-wrap:anywhere}pre{white-space:pre-wrap;overflow-wrap:anywhere}
</style></head><body><h1>Desktop software licenses</h1>
{{range .}}<details><summary>{{.Name}}</summary><pre>{{.Text}}</pre></details>
{{else}}<p>The license files are missing from this installation.</p>{{end}}</body></html>`))

func serveDesktopLicenses(w http.ResponseWriter) {
	exe, err := os.Executable()
	if err != nil {
		http.Error(w, "Cannot locate the desktop installation.", http.StatusInternalServerError)
		return
	}
	// The launcher runs server/bunker-server.exe independently of its working directory.
	root, err := os.OpenRoot(filepath.Dir(filepath.Dir(exe)))
	if err != nil {
		http.Error(w, "Cannot open the desktop installation.", http.StatusInternalServerError)
		return
	}
	defer root.Close()

	var notices []struct{ Name, Text string }
	files := root.FS()
	for _, dir := range []string{"licenses", "pods/licenses"} {
		err := fs.WalkDir(files, dir, func(path string, entry fs.DirEntry, err error) error {
			if err != nil || !entry.Type().IsRegular() {
				return err
			}
			body, err := fs.ReadFile(files, path)
			if err == nil {
				notices = append(notices, struct{ Name, Text string }{path, string(body)})
			}
			return err
		})
		if err != nil && !os.IsNotExist(err) {
			http.Error(w, "Cannot read the installed license files.", http.StatusInternalServerError)
			return
		}
	}
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	desktopLicensesPage.Execute(w, notices)
}
