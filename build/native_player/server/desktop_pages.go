package service

import (
	"bytes"
	"html/template"
	"io"
	"io/fs"
	"net/http"
	"os"
	"path/filepath"
	"slices"
	"sync"
)

func serveDesktopContact(w http.ResponseWriter) {
	// The game adds its local session and device details to the inquiry URL.
	w.Header().Set("Referrer-Policy", "no-referrer")
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	io.WriteString(w, `<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Contact the re[in]comp project</title><style>
:root{color-scheme:dark}body{background:#181715;color:#f1ead7;font:1rem/1.5 system-ui,sans-serif;margin:1.5rem}
h1{font-size:1.4rem}a{color:#ecd398}
</style></head><body><h1>Contact the re[in]comp project</h1>
<p>For help with the desktop game, look for your problem in the issue tracker or open a new issue.
Include the menu or scene and the steps that led to the problem.</p>
<p><a href="https://github.com/veritr1x/reincomp/issues" rel="noreferrer">Open the re[in]comp issue tracker</a></p>
</body></html>`)
}

var desktopLicensesPage = template.Must(template.New("licenses").Parse(`<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Desktop software licenses</title><style>
:root{color-scheme:dark}body{background:#181715;color:#f1ead7;font:1rem/1.5 system-ui,sans-serif;margin:1.5rem}
h1{font-size:1.4rem}details{border-top:1px solid #59564e;padding:.45rem 0}
summary{cursor:pointer;overflow-wrap:anywhere}pre{white-space:pre-wrap;overflow-wrap:anywhere}
</style></head><body><h1>Desktop software licenses</h1>
{{range .}}<details><summary>{{.Name}}</summary><pre>
{{.Text}}</pre></details>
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
	writeDesktopLicenses(w, root.FS())
}

func writeDesktopLicenses(w http.ResponseWriter, files fs.FS) {
	var names []string
	for _, dir := range []string{"licenses", "pods/licenses"} {
		err := fs.WalkDir(files, dir, func(path string, entry fs.DirEntry, err error) error {
			if err != nil || !entry.Type().IsRegular() {
				return err
			}
			names = append(names, path)
			return err
		})
		if err != nil && !os.IsNotExist(err) {
			http.Error(w, "Cannot read the installed license files.", http.StatusInternalServerError)
			return
		}
	}
	type notice struct{ Name, Text string }
	notices := make([]notice, len(names))
	workers := min(6, len(names))
	var reads sync.WaitGroup
	for worker := range workers {
		reads.Add(1)
		go func() {
			defer reads.Done()
			for i := worker; i < len(names); i += workers {
				body, err := fs.ReadFile(files, names[i])
				if err == nil {
					notices[i] = notice{names[i], string(body)}
				}
			}
		}()
	}
	reads.Wait()
	readable := slices.DeleteFunc(notices, func(n notice) bool { return n.Name == "" })
	var page bytes.Buffer
	if err := desktopLicensesPage.Execute(&page, readable); err != nil {
		http.Error(w, "Cannot render the software licenses.", http.StatusInternalServerError)
		return
	}
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	page.WriteTo(w)
}
