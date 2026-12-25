package main

import (
	"bufio"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"
	"time"
)

const shaderCount = 100

// shaderChild stands in for the script that collects the programs and for the
// one that builds them. SHADER_CHILD is a folder: "how" says how it ends,
// "driver" names the driver, "kept" is how many programs the driver keeps and
// "asked" lists where each build began.
func shaderChild() {
	dir := os.Getenv("SHADER_CHILD")
	read := func(name string) string {
		raw, _ := os.ReadFile(filepath.Join(dir, name))
		return string(raw)
	}
	note := func(name, line string) {
		f, _ := os.OpenFile(filepath.Join(dir, name), os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0644)
		fmt.Fprintln(f, line)
		f.Close()
	}
	say := func(format string, values ...any) { fmt.Printf(format+"\n", values...) }
	how := read("how")
	library := os.Getenv("REINCOMP_BUILD_SHADERS")
	if library == "" { // shader_library.py ... LIST BUNDLES PLAYER OUT
		note("asked", "collect")
		if how == "no collector" {
			fmt.Fprintln(os.Stderr, "Traceback")
			os.Exit(1)
		}
		say("progress 50")
		if how == "slow collector" {
			io.Copy(io.Discard, os.Stdin)
			os.Exit(1)
		}
		os.WriteFile(os.Args[len(os.Args)-1], []byte("programs"), 0644)
		say("progress 100")
		say("%d programs from 2 of 2 files", shaderCount)
		os.Exit(0)
	}
	if raw, err := os.ReadFile(library); err != nil || string(raw) != "programs" {
		os.Exit(2)
	}
	var kept, from int
	fmt.Sscan(read("kept"), &kept)
	say("driver %s", read("driver"))
	speed := 4000
	if kept == shaderCount && how != "keeps nothing" {
		speed = 400
	}
	say("sample %d %d", speed, shaderCount)
	line, err := bufio.NewReader(os.Stdin).ReadString('\n')
	if err != nil {
		note("asked", "nothing")
		os.Exit(0)
	}
	fmt.Sscanf(line, "build %d", &from)
	note("asked", fmt.Sprint(from))
	for built := from + 10; built < shaderCount; built += 10 {
		say("built %d", built)
		time.Sleep(2 * time.Millisecond)
		os.WriteFile(filepath.Join(dir, "kept"), []byte(fmt.Sprint(built)), 0644)
		if built < 40 {
			continue
		}
		switch how {
		case "crash", "crash at 40":
			if how == "crash" || built == 40 {
				os.Exit(3)
			}
		case "slow":
			io.Copy(io.Discard, os.Stdin)
			say("built %d", built+1)
			os.Exit(0)
		case "hang":
			time.Sleep(time.Minute)
		}
	}
	os.WriteFile(filepath.Join(dir, "kept"), []byte(fmt.Sprint(shaderCount)), 0644)
	say("done 2")
	os.Exit(0)
}

type shaderRig struct {
	*testing.T
	dir, game, assets string
	l                 layout
}

func newShaderRig(t *testing.T) *shaderRig {
	root := t.TempDir()
	r := &shaderRig{T: t, dir: filepath.Join(root, "child"), assets: filepath.Join(root, "data", "assets")}
	r.l = layout{data: filepath.Join(root, "data"), scripts: filepath.Join(root, "game"), python: os.Args[0]}
	library(t, r.assets)
	bundles := filepath.Join(revisionFolder(r.assets), "assetbundle")
	write(t, filepath.Join(r.l.scripts, "shader_library.py"), "script", 0644)
	write(t, filepath.Join(r.l.scripts, "shader-bundles.txt"), "a/one.assetbundle\nplayer/two\n", 0644)
	write(t, filepath.Join(bundles, "a", "one.assetbundle"), "", 0644)
	// The test program stands in for the player.
	r.game = filepath.Join(r.l.scripts, "WindowsPlayer.exe")
	if err := errors.Join(copyFile(os.Args[0], r.game), os.Chmod(r.game, 0755)); err != nil {
		t.Fatal(err)
	}
	write(t, filepath.Join(r.l.scripts, "WindowsPlayer_Data", "two"), "", 0644)
	r.set("driver", "NVIDIA")
	r.set("how", "")
	t.Setenv("SHADER_CHILD", r.dir)
	return r
}

func (r *shaderRig) set(name, value string) { write(r.T, filepath.Join(r.dir, name), value, 0644) }

func (r *shaderRig) record() (record shaderRecord) {
	raw, _ := os.ReadFile(filepath.Join(r.l.data, "shaders", shaderRecordFile))
	json.Unmarshal(raw, &record)
	return record
}

// start is one start of the game. It returns what the programs were asked for,
// and what was shown.
func (r *shaderRig) start(change ...func(*shaderStep, context.CancelFunc)) (asked string, shown []shaderProgress, err error) {
	r.Helper()
	log, e := os.Create(filepath.Join(r.l.data, "shaders.log"))
	if e != nil {
		r.Fatal(e)
	}
	defer log.Close()
	step := newShaderStep(r.l, r.game, r.assets, displaySettings{}, log)
	if step == nil {
		r.Fatal("no step for this start")
	}
	step.pace = 0
	step.show = func(p shaderProgress) { shown = append(shown, p) }
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	for _, f := range change {
		f(step, cancel)
	}
	os.Remove(filepath.Join(r.dir, "asked"))
	err = step.run(ctx)
	raw, _ := os.ReadFile(filepath.Join(r.dir, "asked"))
	return strings.Join(strings.Fields(string(raw)), " "), shown, err
}

func (r *shaderRig) expect(how, asked string, built, failures int, fails bool, change ...func(*shaderStep, context.CancelFunc)) []shaderProgress {
	r.Helper()
	r.set("how", how)
	got, shown, err := r.start(change...)
	if record := r.record(); got != asked || record.Built != built || record.Failures != failures || (err != nil) != fails {
		log, _ := os.ReadFile(filepath.Join(r.l.data, "shaders.log"))
		r.Fatalf("%q: asked for %q, want %q. Record %+v, error %v\n%s", how, got, asked, record, err, log)
	}
	return shown
}

func TestShadersOnce(t *testing.T) {
	r := newShaderRig(t)
	shown := r.expect("", "collect 0", shaderCount, 0, false)
	last := -1
	for _, p := range shown {
		if p.Percent < last {
			t.Fatalf("the progress went back: %v", shown)
		}
		last = p.Percent
	}
	if len(shown) < 10 || shown[0].Percent != 0 || last != 100 || shown[len(shown)-3].Left != "A few seconds left." {
		t.Fatalf("shown at the first start: %v", shown)
	}
	// Later starts ask the driver for a few, and show nothing.
	for range 3 {
		if shown := r.expect("", "nothing", shaderCount, 0, false); len(shown) != 0 {
			t.Fatalf("shown at a later start: %v", shown)
		}
	}
	// Another driver, an emptied store, and another version of the list.
	r.set("driver", "AMD")
	r.set("kept", "0")
	r.expect("", "0", shaderCount, 0, false)
	r.expect("", "nothing", shaderCount, 0, false)
	r.set("kept", "0")
	r.expect("", "0", shaderCount, 0, false)
	r.expect("", "nothing", shaderCount, 0, false)
	write(t, filepath.Join(r.l.scripts, "shader-bundles.txt"), "a/one.assetbundle\n", 0644)
	r.expect("", "collect 0", shaderCount, 0, false)
	// The driver had them all, so nothing was new to it. One more pass, then rest.
	r.expect("", "0", shaderCount, 0, false)
	r.expect("", "nothing", shaderCount, 0, false)
}

func TestShadersSkipped(t *testing.T) {
	r := newShaderRig(t)
	skipAt := func(percent int) func(*shaderStep, context.CancelFunc) {
		return func(s *shaderStep, cancel context.CancelFunc) {
			show := s.show
			s.show = func(p shaderProgress) {
				if show(p); p.Percent >= percent {
					cancel()
				}
			}
		}
	}
	r.expect("slow collector", "collect", 0, 0, false, skipAt(5))
	r.expect("slow", "collect 0", 41, 0, false, skipAt(46))
	r.expect("slow", "41", 52, 0, false, skipAt(51))
	r.expect("", "52", shaderCount, 0, false)
	r.expect("", "nothing", shaderCount, 0, false)
}

func TestShaderFailures(t *testing.T) {
	r := newShaderRig(t)
	for i := range shaderAttempts {
		r.expect("no collector", "collect", 0, i+1, true)
	}
	r.expect("", "", 0, shaderAttempts, false) // left alone until there is another version
	write(t, filepath.Join(r.l.scripts, "shader_library.py"), "another version", 0644)
	// Each start gets further, so it goes on.
	r.expect("crash", "collect 0", 40, 1, true)
	r.expect("crash", "40", 50, 1, true)
	r.expect("crash", "50", 60, 1, true)
	r.expect("crash", "60", 70, 1, true)
	r.expect("", "70", shaderCount, 0, false)
	// A builder that says nothing any more is ended.
	r.set("kept", "0")
	began := time.Now()
	r.expect("hang", "0", 40, 1, true, func(s *shaderStep, _ context.CancelFunc) { s.patience = 300 * time.Millisecond })
	if time.Since(began) > 20*time.Second {
		t.Fatal("waited for a builder that hangs")
	}
	r.expect("", "40", shaderCount, 0, false)
	// A driver that keeps nothing costs one more pass.
	r.set("driver", "keeps nothing")
	r.expect("keeps nothing", "0", shaderCount, 0, false)
	r.expect("keeps nothing", "0", shaderCount, 0, false)
	r.expect("keeps nothing", "nothing", shaderCount, 0, false)
	// The launcher itself was ended: the count was written beforehand.
	r.set("driver", "ends the computer")
	r.expect("", "0", shaderCount, 0, false, func(s *shaderStep, _ context.CancelFunc) {
		s.show = func(shaderProgress) {
			if record := r.record(); record.Failures != 1 {
				t.Errorf("the record during a start: %+v", record)
			}
		}
	})
}

func TestShaderFiles(t *testing.T) {
	r := newShaderRig(t)
	two := filepath.Join(r.l.scripts, "WindowsPlayer_Data", "two")
	one := filepath.Join(revisionFolder(r.assets), "assetbundle", "a", "one.assetbundle")
	os.Remove(one)
	os.Remove(two)
	r.expect("", "", 0, 0, false) // no game files, nothing to do
	write(t, one, "", 0644)
	r.expect("", "collect 0", shaderCount, 0, false)
	r.expect("", "nothing", shaderCount, 0, false)
	write(t, two, "", 0644) // one more than last time
	r.expect("", "collect 0", shaderCount, 0, false)
	programs := filepath.Join(r.l.data, "shaders", "programs")
	os.Remove(programs)
	r.expect("", "collect 0", shaderCount, 0, false)
	// The computer went down before the file was on the disk.
	write(t, programs, "\x00\x00\x00", 0644)
	r.expect("", "", shaderCount, 1, true)
	r.expect("", "collect 0", shaderCount, 0, false)
}

func TestShaderTimeLeft(t *testing.T) {
	for left, want := range map[time.Duration]string{
		0: "A few seconds left.", 9 * time.Second: "A few seconds left.", 11 * time.Second: "About 20 seconds left.",
		40 * time.Second: "About 40 seconds left.", 90 * time.Second: "About 90 seconds left.",
		91 * time.Second: "About 2 minutes left.", 200 * time.Second: "About 4 minutes left.",
	} {
		if got := timeLeft(left); got != want {
			t.Errorf("%s: %q", left, got)
		}
	}
	if got := (shaderProgress{Percent: 7}).String(); got != "Preparing shaders for your graphics card (7%)." {
		t.Errorf("without the time left: %q", got)
	}
}

func TestShaderStep(t *testing.T) {
	r := newShaderRig(t)
	step := func(change func(*displaySettings, *layout)) *shaderStep {
		display, l := displaySettings{}, r.l
		change(&display, &l)
		return newShaderStep(l, r.game, r.assets, display, io.Discard)
	}
	for name, change := range map[string]func(*displaySettings, *layout){
		"Software":     func(d *displaySettings, _ *layout) { d.software = true },
		"switched off": func(d *displaySettings, _ *layout) { d.shadersOff = true },
		"no list":      func(_ *displaySettings, l *layout) { l.scripts = r.dir },
	} {
		if step(change) != nil {
			t.Errorf("%s: a step for this start", name)
		}
	}
	if !desktopDisplay("shaders=off", "", "", displayMode).shadersOff || desktopDisplay("shaders=on", "", "", displayMode).shadersOff ||
		desktopDisplay("", "", "", displayMode).shadersOff {
		t.Error("Display's switch")
	}
	s := step(func(d *displaySettings, _ *layout) { d.gpu = "1002:164e" })
	build, collect := s.build("/out"), s.collect("/out")
	env := strings.Join(build.Env, "\n") + "\n"
	if build.Path != r.game || !strings.Contains(env, "REINCOMP_GPU=1002:164e\n") || !strings.Contains(env, "REINCOMP_BUILD_SHADERS=/out\n") {
		t.Errorf("the builder on Windows: %s %s", build.Path, env)
	}
	bundles := filepath.Join(revisionFolder(r.assets), "assetbundle")
	if want := []string{filepath.Join(bundles, "a", "one.assetbundle"), filepath.Join(r.l.scripts, "WindowsPlayer_Data", "two")}; !reflect.DeepEqual(s.files, want) {
		t.Errorf("the files: %q", s.files)
	}
	want := []string{filepath.Join(r.l.scripts, "shader_library.py"), filepath.Join(r.l.scripts, "shader-bundles.txt"), bundles, filepath.Join(r.l.scripts, "WindowsPlayer_Data"), "/out"}
	if got := collect.Args; !reflect.DeepEqual(got[len(got)-5:], want) {
		t.Errorf("the collector: %q", got)
	}
	// Linux has a program of its own for it, and the drivers' variables.
	r.game = filepath.Join(r.dir, "player", "Reincarnation.x86_64")
	linux := func(_ *displaySettings, l *layout) { l.linux = true }
	if step(linux) != nil {
		t.Error("a step without the builder")
	}
	builder := filepath.Join(r.l.scripts, "shader-builder")
	write(t, builder, "", 0755)
	s = step(linux)
	build = s.build("/out")
	if env := strings.Join(build.Env, "\n"); build.Path != builder || !strings.Contains(env, "__GL_SHADER_DISK_CACHE_APP_NAME=") || strings.Contains(env, "REINCOMP_GPU=") {
		t.Errorf("the builder on Linux: %s %s", build.Path, env)
	}
	if want := filepath.Join(r.dir, "player", "Reincarnation_Data", "two"); s.files[1] != want {
		t.Errorf("the player's file on Linux: %s", s.files[1])
	}
}

func TestShadersInTheLauncher(t *testing.T) {
	r := newShaderRig(t)
	menu := directTestLauncher(t)
	menu.status = "Starting the game…"
	state := func() (s struct {
		Message string
		Shaders *shaderProgress
	}) {
		resp, err := http.Get(menu.homeURL + "state")
		if err != nil {
			t.Fatal(err)
		}
		defer resp.Body.Close()
		if err := json.NewDecoder(resp.Body).Decode(&s); err != nil {
			t.Fatal(err)
		}
		return s
	}
	post := func(action string) {
		req, _ := http.NewRequest(http.MethodPost, menu.homeURL+action, nil)
		req.Header.Set("Origin", "http://"+req.URL.Host)
		resp, err := http.DefaultClient.Do(req)
		if err != nil {
			t.Fatal(err)
		}
		resp.Body.Close()
		if resp.StatusCode != http.StatusNoContent {
			t.Fatalf("%s: HTTP %d", action, resp.StatusCode)
		}
	}
	// start prepares the shaders until END is called with the progress on show.
	start := func(end func()) (ended bool, result error) {
		done := make(chan struct{})
		go func() {
			defer close(done)
			ended, result = prepareShaders(r.l, r.game, r.assets, displaySettings{}, menu, nil)
		}()
		limit := time.After(time.Minute)
		for shown := false; ; {
			select {
			case <-done:
				if !shown {
					t.Fatal("the launcher showed nothing")
				}
				return ended, result
			case <-limit:
				t.Fatal("the start does not end")
			case <-time.After(5 * time.Millisecond):
				if s := state(); !shown && s.Shaders != nil && s.Shaders.Percent >= 40 {
					if shown = true; !strings.HasPrefix(s.Message, "Preparing shaders for your graphics card (") {
						t.Errorf("message: %q", s.Message)
					}
					end()
				}
			}
		}
	}
	post("skip-shaders") // nothing to skip yet
	r.set("how", "slow")
	if ended, err := start(func() { post("skip-shaders"); post("skip-shaders") }); ended || err != nil {
		t.Fatalf("skipping also ended the start: %v", err)
	}
	if s := state(); s.Shaders != nil || s.Message != "Starting the game…" || len(menu.skipShaders) != 0 || r.record().Built != 41 {
		t.Fatalf("after Skip: %+v, record %+v", s, r.record())
	}
	r.set("driver", "another")
	if ended, err := start(func() { post("stop") }); !ended || !errors.Is(err, errStoppedFromLauncher) {
		t.Fatalf("after Stop: %v %v", ended, err)
	}
	menu.busy = false
	r.set("driver", "a third")
	if ended, err := start(func() { close(menu.done) }); !ended || err != nil {
		t.Fatalf("after closing the window: %v %v", ended, err)
	}
	menu.done = make(chan struct{})
}

func TestShadersWithoutTheLauncher(t *testing.T) {
	r := newShaderRig(t)
	was := openShaderWindow
	defer func() { openShaderWindow = was }()
	opened, closed, skips := 0, 0, true
	openShaderWindow = func() (func(shaderProgress), <-chan struct{}, func()) {
		opened++
		skip := make(chan struct{}, 1)
		return func(p shaderProgress) {
			if skips && p.Percent >= 40 {
				select {
				case skip <- struct{}{}:
				default:
				}
			}
		}, skip, func() { closed++ }
	}
	start := func(how string, opens int) {
		t.Helper()
		r.set("how", how)
		opened, closed = 0, 0
		if ended, err := prepareShaders(r.l, r.game, r.assets, displaySettings{}, nil, nil); ended || err != nil || opened != opens || closed != opens {
			t.Fatalf("%q: ended %v, error %v, windows opened %d and closed %d", how, ended, err, opened, closed)
		}
	}
	start("slow", 1)
	if built := r.record().Built; built != 41 {
		t.Fatalf("skipped at %d", built)
	}
	skips = false
	start("crash", 1) // the game starts all the same
	log, _ := os.ReadFile(filepath.Join(r.l.data, "shaders.log"))
	if !strings.Contains(string(log), "Not prepared: ") {
		t.Fatalf("the log of a failure: %s", log)
	}
	start("", 1)
	start("", 0) // no window for a look at a few of them
}
