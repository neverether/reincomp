package main

import (
	"bytes"
	"compress/gzip"
	"context"
	"crypto/sha256"
	"encoding/binary"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
	"time"
)

func TestNoticeUpgrade(t *testing.T) {
	sum := func(s string) string { return fmt.Sprintf("%x", sha256.Sum256([]byte(s))) }
	previous := map[int64]string{3: sum("old")}
	for _, tc := range []struct {
		initial, source, want string
		fail                  bool
	}{
		{"", "latest", "latest", false},
		{"old", "latest", "latest", false},
		{"own", "latest", "own", false},
		{"latest", "damaged", "latest", false},
		{"old", "damaged", "old", true},
	} {
		dir := t.TempDir()
		source, dest := filepath.Join(dir, "source"), filepath.Join(dir, "assets", "notices.zip")
		write(t, source, tc.source, 0644)
		if tc.initial != "" {
			write(t, dest, tc.initial, 0644)
		}
		err := copyNotices(source, dest, previous, sum("latest"))
		if (err != nil) != tc.fail {
			t.Fatalf("copy %q over %q: %v", tc.source, tc.initial, err)
		}
		if data, err := os.ReadFile(dest); err != nil || string(data) != tc.want {
			t.Fatalf("got %q, %v, want %q", data, err, tc.want)
		}
	}
}

func TestCompilationSelection(t *testing.T) {
	prev := chooseCompilation
	t.Cleanup(func() { chooseCompilation = prev })
	calls := 0
	chooseCompilation = func() (string, error) {
		calls++
		return "all", nil
	}
	for _, c := range []struct {
		supported, interactive bool
		mode                   string
		want                   bool
	}{
		{false, true, "", false},
		{true, false, "", true},
		{true, true, "background", true},
		{true, false, "all", false},
		{true, true, "", false},
	} {
		if got, err := selectCompilation(c.supported, c.interactive, c.mode); err != nil || got != c.want {
			t.Fatalf("%+v got %t, %v", c, got, err)
		}
	}
	if calls != 1 {
		t.Fatalf("asked %d times", calls)
	}
	chooseCompilation = func() (string, error) { return "", errSetupCancelled }
	if _, err := selectCompilation(true, true, ""); !errors.Is(err, errSetupCancelled) {
		t.Fatalf("cancelled setup: %v", err)
	}
	if _, err := selectCompilation(true, true, "invalid"); err == nil {
		t.Fatal("accepted invalid compiler mode")
	}
}

func TestConcurrentPreparation(t *testing.T) {
	started := make(chan struct{}, 2)
	task := func(other chan struct{}, values ...int) preparationTask {
		return func(ctx context.Context, report func(string, int)) error {
			started <- struct{}{}
			select {
			case <-other:
			case <-time.After(3 * time.Second):
				return errors.New("other task did not start")
			}
			for _, v := range values {
				report("working", v)
			}
			return nil
		}
	}
	both := make(chan struct{})
	go func() { <-started; <-started; close(both) }()
	var values []int
	err := prepareTogether(task(both, 40, 52, 61, 53, 88), task(both, 9, 40, 86),
		func(_ string, v int) { values = append(values, v) })
	if err != nil || len(values) == 0 || values[len(values)-1] != 88 {
		t.Fatalf("progress %v, err %v", values, err)
	}
	last := 4
	for _, n := range values {
		if n < last || n > 88 {
			t.Fatalf("invalid progress %v", values)
		}
		last = n
	}
}

func TestConcurrentFailureCancelsAndWaits(t *testing.T) {
	for _, converterFails := range []bool{true, false} {
		errFailed := errors.New("helper failed")
		finished := make(chan struct{})
		fail := func(context.Context, func(string, int)) error { return errFailed }
		wait := func(ctx context.Context, _ func(string, int)) error {
			select {
			case <-ctx.Done():
				close(finished)
				return ctx.Err()
			case <-time.After(3 * time.Second):
				return errors.New("cancellation timed out")
			}
		}
		if !converterFails {
			fail, wait = wait, fail
		}
		if err := prepareTogether(fail, wait, func(string, int) {}); !errors.Is(err, errFailed) {
			t.Fatal(err)
		}
		select {
		case <-finished:
		default:
			t.Fatal("returned before sibling stopped")
		}
	}
}

func TestInstallProgressLifecycle(t *testing.T) {
	previous := lockPlayerPackage
	lockPlayerPackage = func(string) (func(), error) { return func() {}, nil }
	defer func() { lockPlayerPackage = previous }()
	exe := filepath.Join(t.TempDir(), "player.exe")
	var opened, closed, last int
	open := func() (func(string, int), func()) {
		opened++
		last = -1
		return func(text string, percent int) {
			if percent < last || percent > 100 || text == "" || opened != closed+1 {
				t.Fatalf("invalid update %q %d after %d", text, percent, last)
			}
			last = percent
		}, func() { closed++ }
	}
	makePortable(t, exe, "broken", "game/GuestRuntime.dll", true)
	if inst, err := playerInstallation(exe, open); err == nil {
		inst.close()
		t.Fatal("accepted a corrupt runtime")
	}
	if opened != 1 || closed != 1 || last < 0 || last == 100 {
		t.Fatalf("failed install: opened %d closed %d progress %d", opened, closed, last)
	}
	makePortable(t, exe, "valid", "game/GuestRuntime.dll", false)
	for i := 0; i < 2; i++ {
		inst, err := playerInstallation(exe, open)
		if err != nil {
			t.Fatal(err)
		}
		inst.close()
		if opened != 2 || closed != 2 || last != 100 {
			t.Fatalf("start %d: opened %d closed %d progress %d", i, opened, closed, last)
		}
	}
}

func TestAssetConversionProgress(t *testing.T) {
	if os.Getenv("REINCOMP_TEST_ASSET_HELPER") == "1" {
		fmt.Println("extract 50\nconvert 25\nconvert 101\nconversion diagnostic")
		fmt.Fprintln(os.Stderr, "test failure")
		os.Exit(1)
	}
	cmd := exec.Command(os.Args[0], "-test.run=^TestAssetConversionProgress$")
	cmd.Env = append(os.Environ(), "REINCOMP_TEST_ASSET_HELPER=1")
	var values []int
	err := runAssetConversion(cmd, func(_ string, value int) { values = append(values, value) })
	if fmt.Sprint(values) != "[50 67]" || err == nil || !strings.Contains(err.Error(), "conversion diagnostic") ||
		!strings.Contains(err.Error(), "test failure") {
		t.Fatalf("values %v, error %v", values, err)
	}
}

func TestLocalCompilerProgressAndFailure(t *testing.T) {
	if os.Getenv("REINCOMP_TEST_COMPILER") == "1" {
		fmt.Println("progress 10 Compiling Unity · 20 / 557")
		fmt.Println("progress 99 premature")
		fmt.Println("progress 86 Linking the Windows runtime")
		fmt.Fprintln(os.Stderr, "link failed")
		os.Exit(1)
	}
	log, err := os.CreateTemp(t.TempDir(), "compiler")
	if err != nil {
		t.Fatal(err)
	}
	defer log.Close()
	cmd := exec.Command(os.Args[0], "-test.run=^TestLocalCompilerProgressAndFailure$")
	cmd.Env = append(os.Environ(), "REINCOMP_TEST_COMPILER=1")
	var values []int
	err = runCompiler(cmd, log, func(_ string, percent int) { values = append(values, percent) })
	if err == nil || !strings.Contains(err.Error(), "link failed") || fmt.Sprint(values) != "[9 10 86]" {
		t.Fatalf("progress %v, err %v", values, err)
	}
	if b, err := os.ReadFile(log.Name()); err != nil || !bytes.Contains(b, []byte("link failed")) {
		t.Fatalf("compiler log %q, err %v", b, err)
	}
}

func TestStagedCompilerMembers(t *testing.T) {
	seen := map[string]bool{}
	for _, name := range []string{"game/package_assets.py", "data/game-sound.apk", "data/original-master.bin.e",
		"game/compiler/node.exe", "game/compiler/native/first-launch.mjs", "game/compiler/native/compile.mjs",
		"game/compiler/native/tools.mjs", "game/compiler/web/game-plan.json", "game/compiler/web/link/runtime-link.json",
		"game/compiler/tools/lift.exe", "game/compiler/tools/poll.exe", "game/compiler/tools/coff.exe", "game/compiler/tools/ld.exe"} {
		seen[name] = true
	}
	if err := checkCompilerMembers(seen); err != nil {
		t.Fatal(err)
	}
	seen["game/compiler/native/profile-global.json"] = true
	for _, name := range []string{"native/staged.mjs", "native/staged-coff.mjs", "native/worker-pool.mjs", "tools/staged-loader.o"} {
		if err := checkCompilerMembers(seen); err == nil {
			t.Fatal("accepted an incomplete staged compiler")
		}
		seen["game/compiler/"+name] = true
	}
	if err := checkCompilerMembers(seen); err != nil {
		t.Fatal(err)
	}
}

func TestFirstLaunchRejectsIncompletePackage(t *testing.T) {
	for _, extra := range []string{"", "game/GuestRuntime.dll"} {
		exe := filepath.Join(t.TempDir(), "player.exe")
		makePortable(t, exe, "test", extra, false)
		raw, err := os.ReadFile(exe)
		if err != nil {
			t.Fatal(err)
		}
		for _, format := range []string{"1", "2"} {
			raw = bytes.Replace(raw, []byte(`"format":`+format), []byte(`"format":3`), 1)
		}
		if err := os.WriteFile(exe, raw, 0600); err != nil {
			t.Fatal(err)
		}
		if inst, err := playerInstallation(exe, nil); err == nil {
			inst.close()
			t.Fatal("accepted incomplete compiler package")
		} else if !strings.Contains(err.Error(), "first-launch") {
			t.Fatal(err)
		}
	}
}

func makePortable(t *testing.T, exe, version, extra string, corrupt bool) {
	t.Helper()
	var payload []byte
	var members []playerFile
	names := []string{"game/WindowsPlayer.exe", "server/bunker-server.exe", "data/import-master.bin.e"}
	if extra != "" {
		names = append(names, extra)
	}
	format := 1
	for _, name := range names {
		b := []byte(version + name)
		hash := fmt.Sprintf("%x", sha256.Sum256(b))
		member := playerFile{Path: name, Size: int64(len(b)), Chunks: []string{hash}}
		if name == "game/GuestRuntime.dll" {
			var buf bytes.Buffer
			w := gzip.NewWriter(&buf)
			if _, err := w.Write(b); err != nil {
				t.Fatal(err)
			}
			if err := w.Close(); err != nil {
				t.Fatal(err)
			}
			b = buf.Bytes()
			format = 2
			member.Compression = "gzip"
			member.StoredSize = int64(len(b))
		}
		if corrupt && name == names[len(names)-1] {
			b[len(b)-1] ^= 1
		}
		payload = append(payload, b...)
		members = append(members, member)
	}
	manifest, err := json.Marshal(map[string]any{"format": format, "files": members})
	if err != nil {
		t.Fatal(err)
	}
	footer := []byte(packageMagic)
	footer = binary.LittleEndian.AppendUint32(footer, uint32(len(manifest)))
	footer = binary.LittleEndian.AppendUint64(footer, uint64(len(payload)))
	all := append([]byte("MZ"), payload...)
	all = append(all, manifest...)
	if err = os.WriteFile(exe, append(all, footer...), 0600); err != nil {
		t.Fatal(err)
	}
}

func TestPortableStartupCleansUpdateStages(t *testing.T) {
	if runtime.GOOS != "windows" {
		t.Skip("requires Windows sharing and portable startup")
	}
	outer := t.TempDir()
	exe := filepath.Join(outer, "player.exe")
	makePortable(t, exe, "v1", "", false)
	start := func() {
		t.Helper()
		inst, err := playerInstallation(exe, nil)
		if err != nil {
			t.Fatal(err)
		}
		inst.close()
	}
	stage := func(files ...string) string {
		t.Helper()
		dir, err := os.MkdirTemp(outer, updatePrefix)
		if err != nil {
			t.Fatal(err)
		}
		for _, file := range files {
			if err := os.WriteFile(filepath.Join(dir, file), []byte(file), 0600); err != nil {
				t.Fatal(err)
			}
		}
		return dir
	}
	absent := func(dir string) {
		t.Helper()
		if _, err := os.Lstat(dir); !os.IsNotExist(err) {
			t.Fatalf("expected %s to be gone, stat: %v", dir, err)
		}
	}
	start()
	legacy := stage("player.exe")
	retired := stage("old.exe")
	active := stage("player.exe", ".active")
	locked := stage("old.exe")
	unrelated := stage("notes.txt")
	recovery := stage("player.exe", "old.exe")
	splitRecovery := stage("old.exe", "player.pak")
	discarded := stage("player.exe", "player.pak")
	handle, err := os.Open(filepath.Join(active, ".active"))
	if err != nil {
		t.Fatal(err)
	}
	defer handle.Close()
	held, err := os.Open(filepath.Join(locked, "old.exe"))
	if err != nil {
		t.Fatal(err)
	}
	defer held.Close()
	start()
	absent(legacy)
	absent(retired)
	absent(discarded)
	for _, file := range []string{filepath.Join(active, "player.exe"), filepath.Join(locked, "old.exe"),
		filepath.Join(unrelated, "notes.txt"), filepath.Join(recovery, "old.exe"),
		filepath.Join(splitRecovery, "old.exe"), filepath.Join(splitRecovery, "player.pak")} {
		if !regularFile(file) {
			t.Fatalf("startup removed %s", file)
		}
	}
	held.Close()
	handle.Close()
	start()
	absent(active)
	absent(locked)
}

func TestPortableInstallAndRetry(t *testing.T) {
	if runtime.GOOS != "windows" {
		t.Skip("uses Windows player instance locking")
	}
	outer := t.TempDir()
	exe := filepath.Join(outer, "Nier Reincarnation.exe")
	makePortable(t, exe, "v1", "", false)
	first, err := playerInstallation(exe, nil)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := playerInstallation(exe, nil); err == nil {
		first.close()
		t.Fatal("two concurrent installations")
	}
	first.close()
	save := filepath.Join(first.root, "data", "save")
	if err := os.WriteFile(save, []byte("keep"), 0600); err != nil {
		t.Fatal(err)
	}
	for _, tc := range []struct {
		path    string
		corrupt bool
	}{{"../outside", false}, {"data/save", false}, {"", true}, {"game/windowsplayer.exe", false}, {"game/GuestRuntime.dll", true}} {
		makePortable(t, exe, "v2", tc.path, tc.corrupt)
		if inst, err := playerInstallation(exe, nil); err == nil {
			inst.close()
			t.Fatalf("accepted invalid package %+v", tc)
		}
		b, err := os.ReadFile(filepath.Join(first.root, "game", "WindowsPlayer.exe"))
		if err != nil || string(b) != "v1game/WindowsPlayer.exe" {
			t.Fatal("damaged previous installation", err)
		}
	}
	makePortable(t, exe, "v2", "game/GuestRuntime.dll", false)
	second, err := playerInstallation(exe, nil)
	if err != nil {
		t.Fatal(err)
	}
	defer second.close()
	for name, want := range map[string]string{save: "keep", filepath.Join(second.root, "game", "WindowsPlayer.exe"): "v2game/WindowsPlayer.exe", filepath.Join(second.root, "game", "GuestRuntime.dll"): "v2game/GuestRuntime.dll"} {
		b, err := os.ReadFile(name)
		if err != nil || string(b) != want {
			t.Fatalf("%s: %q, %v", name, b, err)
		}
	}
}

func TestPortableInstallClearsAbandonedStaging(t *testing.T) {
	previous := lockPlayerPackage
	lockPlayerPackage = func(string) (func(), error) { return func() {}, nil }
	defer func() { lockPlayerPackage = previous }()
	outer := t.TempDir()
	exe := filepath.Join(outer, "Nier Reincarnation.exe")
	makePortable(t, exe, "v1", "", false)
	// A launcher that was closed mid-install leaves its staging folder behind.
	install := filepath.Join(outer, playerDirectory)
	abandoned := filepath.Join(install, ".install-3287437195", "game")
	if err := os.MkdirAll(abandoned, 0755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(install, ".owner"), []byte("Bunker portable player 1"), 0600); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(abandoned, "WindowsPlayer.exe"), []byte("partial"), 0600); err != nil {
		t.Fatal(err)
	}
	inst, err := playerInstallation(exe, nil)
	if err != nil {
		t.Fatal(err)
	}
	defer inst.close()
	items, err := os.ReadDir(install)
	if err != nil {
		t.Fatal(err)
	}
	for _, item := range items {
		if strings.HasPrefix(item.Name(), ".install-") {
			t.Fatalf("staging folder %s was left behind", item.Name())
		}
	}
	if b, err := os.ReadFile(filepath.Join(install, "game", "WindowsPlayer.exe")); err != nil || string(b) != "v1game/WindowsPlayer.exe" {
		t.Fatalf("installed player: %q, %v", b, err)
	}
}

// A two-file build is the one-file build cut where the executable ends.
func TestPortableDataFileBesideTheExecutable(t *testing.T) {
	previous := lockPlayerPackage
	lockPlayerPackage = func(string) (func(), error) { return func() {}, nil }
	defer func() { lockPlayerPackage = previous }()
	outer := t.TempDir()
	exe := filepath.Join(outer, "Nier Reincarnation.exe")
	makePortable(t, exe, "v1", "game/GuestRuntime.dll", false)
	whole, err := os.ReadFile(exe)
	if err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(exe, whole[:2], 0600); err != nil {
		t.Fatal(err)
	}
	if runtime.GOOS == "windows" {
		_, err := playerInstallation(exe, nil)
		if err == nil || !strings.Contains(err.Error(), "Nier Reincarnation.pak is missing") || !strings.Contains(err.Error(), outer) {
			t.Fatalf("a missing data file: %v", err)
		}
	}
	pak := filepath.Join(outer, "Nier Reincarnation.pak")
	if err := os.WriteFile(pak, whole[2:len(whole)-1], 0600); err != nil {
		t.Fatal(err)
	}
	if inst, err := playerInstallation(exe, nil); err == nil {
		inst.close()
		t.Fatal("accepted a truncated data file")
	}
	if err := os.WriteFile(pak, whole[2:], 0600); err != nil {
		t.Fatal(err)
	}
	inst, err := playerInstallation(exe, nil)
	if err != nil {
		t.Fatal(err)
	}
	defer inst.close()
	if inst.root != filepath.Join(outer, playerDirectory) {
		t.Fatalf("installed into %s", inst.root)
	}
	for _, name := range []string{"game/WindowsPlayer.exe", "game/GuestRuntime.dll"} {
		if b, err := os.ReadFile(filepath.Join(inst.root, filepath.FromSlash(name))); err != nil || string(b) != "v1"+name {
			t.Fatalf("%s: %q, %v", name, b, err)
		}
	}
	// The package inside a one-file executable wins over a data file left beside it.
	makePortable(t, exe, "v2", "", false)
	inst.close()
	second, err := playerInstallation(exe, nil)
	if err != nil {
		t.Fatal(err)
	}
	defer second.close()
	if b, err := os.ReadFile(filepath.Join(second.root, "game", "WindowsPlayer.exe")); err != nil || string(b) != "v2game/WindowsPlayer.exe" {
		t.Fatalf("one-file build beside a data file: %q, %v", b, err)
	}
	// A normal build (a game folder beside the launcher) has no package at all.
	plain := t.TempDir()
	if err := os.Mkdir(filepath.Join(plain, "game"), 0755); err != nil {
		t.Fatal(err)
	}
	launcher := filepath.Join(plain, "reincomp.exe")
	if err := os.WriteFile(launcher, []byte("MZ"), 0600); err != nil {
		t.Fatal(err)
	}
	if inst, err := playerInstallation(launcher, nil); err != nil || inst.root != plain {
		t.Fatalf("normal build: %+v, %v", inst, err)
	}
}

// An update from a one-file release leaves a one-file player, which the new launcher cuts in two.
func TestSplitPackage(t *testing.T) {
	previous := lockPlayerPackage
	lockPlayerPackage = func(string) (func(), error) { return func() {}, nil }
	defer func() { lockPlayerPackage = previous }()
	outer := t.TempDir()
	exe := filepath.Join(outer, "NierReincarnation.exe")
	makePortable(t, exe, "v1", "", false)
	whole, err := os.ReadFile(exe)
	if err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(outer, "NierReincarnation.pak"), []byte("stale"), 0600); err != nil {
		t.Fatal(err)
	}
	f, err := os.Open(exe)
	if err != nil {
		t.Fatal(err)
	}
	err = splitPackage(exe, f, 2, int64(len(whole)))
	if err != nil {
		t.Fatal(err)
	}
	if b, err := os.ReadFile(exe); err != nil || string(b) != "MZ" {
		t.Fatalf("the executable: %q, %v", b, err)
	}
	if b, err := os.ReadFile(filepath.Join(outer, "NierReincarnation.pak")); err != nil || !bytes.Equal(b, whole[2:]) {
		t.Fatal("the data file is not the package", err)
	}
	if _, err := os.Stat(filepath.Join(outer, "NierReincarnation.pak.partial")); err == nil {
		t.Fatal("a partial data file was left behind")
	}
	// The old image waits in a stage folder that the next start removes.
	inst, err := playerInstallation(exe, nil)
	if err != nil {
		t.Fatal(err)
	}
	inst.close()
	items, _ := os.ReadDir(outer)
	for _, item := range items {
		if strings.HasPrefix(item.Name(), updatePrefix) {
			t.Fatalf("%s was left behind", item.Name())
		}
	}
	if b, err := os.ReadFile(filepath.Join(inst.root, "game", "WindowsPlayer.exe")); err != nil || string(b) != "v1game/WindowsPlayer.exe" {
		t.Fatalf("installed player: %q, %v", b, err)
	}
}
