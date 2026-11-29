package service

import (
	"net/http/httptest"
	"strings"
	"testing"
	"testing/fstest"
)

func TestDesktopLicenseContents(t *testing.T) {
	files := fstest.MapFS{
		"pods/licenses/a": {Data: []byte("last")},
		"licenses/b":      {Data: []byte("middle")},
		"licenses/a":      {Data: []byte("\nfirst & <license>")},
	}
	w := httptest.NewRecorder()
	writeDesktopLicenses(w, files)
	page := w.Body.String()
	// The HTML parser discards the first newline inside a pre element.
	for _, fragment := range []string{
		"<summary>licenses/a</summary><pre>\n\nfirst &amp; &lt;license&gt;</pre>",
		"<summary>licenses/b</summary><pre>\nmiddle</pre>",
		"<summary>pods/licenses/a</summary><pre>\nlast</pre>",
	} {
		_, rest, ok := strings.Cut(page, fragment)
		if !ok {
			t.Fatalf("missing or out-of-order notice %q", fragment)
		}
		page = rest
	}
}
