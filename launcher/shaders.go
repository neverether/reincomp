package main

import (
	"bufio"
	"context"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"time"
)

// A graphics driver builds a shader program when a scene first needs it, and
// the game stands still meanwhile. So the launcher hands the driver all of the
// game's programs before the game starts. The driver keeps them: this takes a
// minute or so once, and after that a look at a few of them is enough.
//
// shader_library.py collects the programs from the player's own game files.
// shader-build.h describes the program that hands them over: WindowsPlayer.exe
// itself on Windows, where drivers keep them for each program file, and
// tools/shader-builder on Linux.
type shaderStep struct {
	folder   string // the collected programs, and the record of what the driver has
	source   string // identifies the list and the script they are collected with
	files    []string
	collect  func(library string) *exec.Cmd
	build    func(library string) *exec.Cmd
	show     func(shaderProgress)
	log      io.Writer
	patience time.Duration // for a helper that says nothing
	pace     time.Duration // between two saves, and before the time left is worth saying
}

// How far it is, for the launcher's windows.
type shaderProgress struct {
	Percent int    `json:"percent"`
	Left    string `json:"left"` // "About 40 seconds left.", or "" while that is not known
}

func (p shaderProgress) String() string {
	return strings.TrimSpace(fmt.Sprintf("Preparing shaders for your graphics card (%d%%). %s", p.Percent, p.Left))
}

type shaderRecord struct {
	Source   string `json:"source"`
	Files    int    `json:"files"`    // how many of the list's files the programs came from
	Driver   string `json:"driver"`   // the card, its driver, and the program file it keeps them for
	Built    int    `json:"built"`    // the programs before this one are built
	New      int    `json:"new"`      // microseconds for a program that was new to the driver
	Kept     int    `json:"kept"`     // and for one it had kept, 0 until that was seen
	Failures int    `json:"failures"` // in a row, without getting further
}

// After this many failures in a row the step waits for the next version.
const shaderAttempts = 3

func (s *shaderStep) save(r *shaderRecord) error {
	raw, err := json.Marshal(r)
	path := filepath.Join(s.folder, shaderRecordFile)
	if err == nil {
		err = os.WriteFile(path+".part", raw, 0644)
	}
	if err == nil {
		err = os.Rename(path+".part", path)
	}
	return err
}

const shaderRecordFile = "state.json"

// next returns the program to build from, which is COUNT when the driver has
// them all. SAMPLE is how many microseconds one of a few programs took now.
func (r *shaderRecord) next(sample, count int) int {
	if r.New == 0 {
		r.New = sample
	}
	switch {
	case r.Built < count: // the first time, or the last start was cut short
	case r.Kept == 0:
		// The first start after all of them were built. If they take as long as
		// new ones, the driver kept none. Build them once more, then leave it.
		if r.Kept = sample; 2*sample >= r.New {
			r.Built = 0
		}
	case sample > 3*r.Kept && 3*sample > r.New:
		r.Built, r.Kept = 0, 0 // the driver's store was emptied
	default:
		r.Kept = min(r.Kept, sample)
	}
	return r.Built
}

// run prepares the shaders until that is done or ctx ends. The game starts
// either way, so a failure only goes to the log.
func (s *shaderStep) run(ctx context.Context) error {
	library := filepath.Join(s.folder, "programs")
	var r shaderRecord
	if raw, err := os.ReadFile(filepath.Join(s.folder, shaderRecordFile)); err == nil {
		json.Unmarshal(raw, &r)
	}
	if r.Source != s.source {
		r = shaderRecord{Source: s.source}
	}
	if r.Failures >= shaderAttempts {
		fmt.Fprintf(s.log, "Not prepared: this failed %d times in a row.\n", r.Failures)
		return nil
	}
	if err := os.MkdirAll(s.folder, 0755); err != nil {
		return err
	}
	// Counted beforehand, for a driver that takes the whole computer down.
	r.Failures++
	if err := s.save(&r); err != nil {
		return err
	}
	collected, err := s.gather(ctx, &r, library)
	if err == nil && r.Files > 0 && ctx.Err() == nil {
		first := 0
		if collected {
			first = shaderCollectShare
		}
		err = s.hand(ctx, &r, library, first)
		if end := (*exec.ExitError)(nil); errors.As(err, &end) && end.ExitCode() == shaderFileDamaged {
			os.Remove(library) // the next start collects them again
		}
	}
	if err == nil {
		r.Failures = 0
	}
	return errors.Join(err, s.save(&r))
}

// How the builder ends when it cannot read the collected programs.
const shaderFileDamaged = 2

// The part of the progress bar for collecting, when that is needed.
const shaderCollectShare = 10

// gather collects the programs, unless that is done.
func (s *shaderStep) gather(ctx context.Context, r *shaderRecord, library string) (bool, error) {
	if r.Files == len(s.files) && regularFile(library) {
		return false, nil
	}
	found := 0
	for _, file := range s.files {
		if regularFile(file) {
			found++
		}
	}
	// Without some of the files, once more only when there are others.
	if found == r.Files && (found == 0 || regularFile(library)) {
		return false, nil
	}
	s.show(shaderProgress{})
	err := s.helper(ctx, s.collect(library), func(line string, _ io.WriteCloser) {
		if number, ok := strings.CutPrefix(line, "progress "); ok {
			percent, _ := strconv.Atoi(number)
			s.show(shaderProgress{Percent: percent * shaderCollectShare / 100})
		} else {
			fmt.Fprintln(s.log, line)
		}
	})
	if err != nil || ctx.Err() != nil {
		return false, err
	}
	*r = shaderRecord{Source: r.Source, Files: found, Failures: r.Failures}
	return true, nil
}

// hand lets the driver build the programs it does not have. FIRST is the
// percentage the progress bar has reached before.
func (s *shaderStep) hand(ctx context.Context, r *shaderRecord, library string, first int) error {
	builder := s.build(library)
	var count, from, sample int
	var began, saved time.Time
	err := s.helper(ctx, builder, func(line string, answer io.WriteCloser) {
		word, rest, _ := strings.Cut(line, " ")
		if word != "built" {
			fmt.Fprintln(s.log, line)
		}
		switch word {
		case "driver":
			if driver := rest + " | " + builder.Path; driver != r.Driver {
				*r = shaderRecord{Source: r.Source, Files: r.Files, Driver: driver, Failures: r.Failures}
			}
		case "sample":
			fmt.Sscan(rest, &sample, &count)
			if from = r.next(sample, count); from == count {
				answer.Close()
				return
			}
			fmt.Fprintf(s.log, "Building from %d of %d.\n", from, count)
			fmt.Fprintln(answer, "build", from)
			began = time.Now()
			s.show(shaderProgress{Percent: first + (100-first)*from/count})
		case "built":
			r.Built, _ = strconv.Atoi(rest)
			progress := shaderProgress{Percent: first + (100-first)*r.Built/max(count, 1)}
			if took := time.Since(began); took >= s.pace && r.Built > from {
				progress.Left = timeLeft(took * time.Duration(count-r.Built) / time.Duration(r.Built-from))
				// Should this start be cut short, the next one goes on from here.
				if time.Since(saved) >= s.pace {
					saved, r.Failures = time.Now(), 1
					s.save(r)
				}
			}
			s.show(progress)
		case "done":
			r.Built = count
			answer.Close()
			s.show(shaderProgress{Percent: 100})
		}
	})
	if !began.IsZero() {
		fmt.Fprintf(s.log, "%d of %d are built. This took %s.\n", r.Built, count, time.Since(began).Round(time.Millisecond))
	}
	return err
}

// helper runs CMD and hands each line it prints to SEE. When ctx ends, the
// closed input tells the helper to stop.
func (s *shaderStep) helper(ctx context.Context, cmd *exec.Cmd, see func(line string, answer io.WriteCloser)) error {
	hideHelperWindow(cmd)
	cmd.Stderr = s.log
	input, e1 := cmd.StdinPipe()
	output, e2 := cmd.StdoutPipe()
	if err := errors.Join(e1, e2); err != nil {
		return err
	}
	if err := cmd.Start(); err != nil {
		return err
	}
	lines := make(chan string)
	go func() {
		defer close(lines)
		for scan := bufio.NewScanner(output); scan.Scan(); {
			lines <- scan.Text()
		}
	}()
	quiet := time.NewTimer(s.patience)
	defer quiet.Stop()
	stop, killed := ctx.Done(), false
	for more := true; more; {
		select {
		case line, ok := <-lines:
			if more = ok; ok {
				see(line, input)
				quiet.Reset(s.patience)
			}
		case <-stop:
			input.Close()
			stop = nil
			// The driver still files what it has built, which can take seconds.
			quiet.Reset(s.patience / 3)
		case <-quiet.C:
			cmd.Process.Kill()
			killed = true
		}
	}
	input.Close()
	err := cmd.Wait()
	if killed {
		err = errors.New("the program stopped answering")
	}
	if err != nil && ctx.Err() == nil {
		return fmt.Errorf("%s: %w", filepath.Base(cmd.Path), err)
	}
	return nil
}

// openShaderWindow shows the progress of a start without the launcher's
// window, with a button to skip it. Platforms without one print it.
var openShaderWindow = func() (show func(shaderProgress), skip <-chan struct{}, close func()) {
	said := -1
	return func(p shaderProgress) {
		if tenth := p.Percent / 10; tenth != said {
			said = tenth
			fmt.Println(p)
		}
	}, nil, func() {}
}

// A start with nothing to press takes this long at most. The next one goes on.
const shaderTimeWithoutWindow = 30 * time.Second

// The list names files of the Unity player's data folder this way.
const shaderPlayerFile = "player/"

// newShaderStep describes the step for this start, or returns nil when there
// is nothing to prepare: the game draws in software, the player turned it off,
// or this package has no list.
func newShaderStep(l layout, game, assets string, display displaySettings, log io.Writer) *shaderStep {
	script, list := filepath.Join(l.scripts, "shader_library.py"), filepath.Join(l.scripts, "shader-bundles.txt")
	names, e1 := os.ReadFile(list)
	code, e2 := os.ReadFile(script)
	bundles := revisionFolder(assets)
	if display.software || display.shadersOff || e1 != nil || e2 != nil || bundles == "" {
		return nil
	}
	bundles = filepath.Join(bundles, "assetbundle")
	builder, player := game, strings.TrimSuffix(game, ".exe")+"_Data"
	environment := []string{}
	if l.linux {
		builder, player = filepath.Join(l.scripts, "shader-builder"), strings.TrimSuffix(game, ".x86_64")+"_Data"
		environment = linuxGraphics(display)
	} else if display.gpu != "" {
		environment = append(environment, "REINCOMP_GPU="+display.gpu)
	}
	if !regularFile(builder) {
		return nil
	}
	digest := sha256.New()
	digest.Write(names)
	digest.Write(code)
	s := &shaderStep{folder: filepath.Join(l.data, "shaders"), source: hex.EncodeToString(digest.Sum(nil)), log: log,
		patience: time.Minute, pace: 2 * time.Second}
	for _, name := range strings.Fields(string(names)) {
		folder := bundles
		if inside, ok := strings.CutPrefix(name, shaderPlayerFile); ok {
			folder, name = player, inside
		}
		s.files = append(s.files, filepath.Join(folder, filepath.FromSlash(name)))
	}
	s.collect = func(library string) *exec.Cmd {
		return exec.Command(l.python, "-I", "-B", "-X", "utf8", script, list, bundles, player, library)
	}
	s.build = func(library string) *exec.Cmd {
		cmd := exec.Command(builder)
		cmd.Dir = filepath.Dir(game)
		cmd.Env = append(append(os.Environ(), environment...), "REINCOMP_BUILD_SHADERS="+library)
		return cmd
	}
	return s
}

// prepareShaders runs the step before the game starts and shows how far it is
// in the launcher's window, or in one of its own. ended says that the launcher
// was closed or its server stopped meanwhile, which RESULT reports.
func prepareShaders(l layout, game, assets string, display displaySettings, setup *resourceWindow, session *playerSession) (ended bool, result error) {
	log, err := os.Create(filepath.Join(l.data, "shaders.log"))
	if err != nil {
		return false, nil
	}
	defer log.Close()
	step := newShaderStep(l, game, assets, display, log)
	if step == nil {
		fmt.Fprintln(log, "Not prepared for this start.")
		return false, nil
	}
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	var skip, closed, stop <-chan struct{}
	var requests chan playerRequest
	if session != nil {
		requests = session.requests
	}
	if setup != nil {
		closed, stop, skip = setup.done, setup.stopServices, setup.skipShaders
		step.show = setup.showShaders
		defer setup.shadersReady()
	} else {
		show, skipped, closeWindow := func(shaderProgress) {}, make(chan struct{}, 1), func() {}
		opened := false
		step.show = func(p shaderProgress) {
			if !opened {
				opened = true
				var pressed <-chan struct{}
				show, pressed, closeWindow = openShaderWindow()
				if pressed == nil {
					time.AfterFunc(shaderTimeWithoutWindow, cancel)
				} else {
					go func() { <-pressed; skipped <- struct{}{} }()
				}
			}
			show(p)
		}
		defer func() { closeWindow() }()
		skip = skipped
	}
	finished := make(chan error, 1)
	go func() { finished <- step.run(ctx) }()
	for {
		select {
		case err := <-finished:
			if err != nil {
				fmt.Fprintln(log, "Not prepared:", err)
			}
			return ended, result
		case <-skip:
			fmt.Fprintln(log, "Skipped.")
			cancel()
		case <-closed:
			ended, closed, stop = true, nil, nil
			cancel()
		case <-stop:
			ended, result, closed, stop = true, setup.stopped(errStoppedFromLauncher, nil), nil, nil
			cancel()
		case request := <-requests:
			request.result <- nil // no game is running yet
		}
	}
}
