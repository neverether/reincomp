package main

import (
	"context"
	"crypto/subtle"
	"errors"
	"log"
	"net"
	"net/http"
	"os/exec"
	"time"
)

// Only the packaged Pod Programs service receives this loopback address and token.
// The game window can close during a calendar edit while the editor and its
// Bunker server remain alive. Closing the window normally still ends the launcher.
type playerSession struct {
	url          string
	server       *http.Server
	requests     chan playerRequest
	closed       chan struct{}
	editorGone   chan struct{}
	applyDisplay func(pid int, resize bool) error
	// resuming is set for the start that follows a restart asked for by the
	// Display page: the game then goes past its title screen by itself.
	resuming bool
	// restartFailed puts the renderer and graphics card of the game before a
	// restart back, after the restarted game ended with an error at once. It
	// reports whether the game should be started once more.
	restartFailed func() bool
	started       func(pid int)
	windowClosed  <-chan struct{}
}

type playerRequest struct {
	stop    bool
	restart bool // close the game and start it again, for a renderer or graphics card saved on the Display page
	display bool
	resize  bool
	result  chan error
}

var closePlayerWindow = func(pid int) bool { return false }

// How long a game asked to close may take before the launcher ends it.
var playerCloseWait = 10 * time.Second

// A restart is answered before the game closes: on Windows the page that asked
// is inside the game's window. This long is left for the page to show its answer.
var restartNotice = 1200 * time.Millisecond

// A restarted game that ends with an error within this time did not start.
var restartCrashWindow = 40 * time.Second
var applyPlayerDisplay = func(pid int, display displaySettings, resize bool) error {
	return errors.New("the native player is unavailable")
}

func openPlayerSession(token string) (*playerSession, error) {
	listener, err := net.Listen("tcp4", "127.0.0.1:0")
	if err != nil {
		return nil, err
	}
	address := listener.Addr().String()
	s := &playerSession{url: "http://" + address, requests: make(chan playerRequest), closed: make(chan struct{}), editorGone: make(chan struct{})}
	s.server = &http.Server{ReadHeaderTimeout: 5 * time.Second, Handler: http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.Host != address || subtle.ConstantTimeCompare([]byte(r.Header.Get("X-Bunker-Token")), []byte(token)) != 1 {
			http.Error(w, "Forbidden", http.StatusForbidden)
			return
		}
		if r.Method != http.MethodPost || (r.URL.Path != "/stop" && r.URL.Path != "/start" && r.URL.Path != "/display" && r.URL.Path != "/restart") {
			http.NotFound(w, r)
			return
		}
		req := playerRequest{stop: r.URL.Path == "/stop", restart: r.URL.Path == "/restart", display: r.URL.Path == "/display", resize: r.URL.Query().Get("resize") != "0", result: make(chan error, 1)}
		// A disconnected browser does not own the game process. The local editor
		// finishes the accepted stop/edit/start sequence on its own connection.
		ctx, cancel := context.WithTimeout(r.Context(), 45*time.Second)
		defer cancel()
		select {
		case s.requests <- req:
		case <-s.closed:
			http.Error(w, "Launcher is closing", http.StatusServiceUnavailable)
			return
		case <-ctx.Done():
			http.Error(w, "Player did not respond", http.StatusGatewayTimeout)
			return
		}
		select {
		case err := <-req.result:
			var again restartNeeded
			if errors.As(err, &again) {
				// Saved; the page offers to restart the game for it.
				w.Header().Set("X-Bunker-Restart", "1")
				w.Write([]byte(again))
				return
			}
			var note displayNote
			if errors.As(err, &note) {
				// Saved and applied, except what the game takes only as it starts.
				w.Write([]byte(note))
				return
			}
			if err != nil {
				http.Error(w, err.Error(), http.StatusConflict)
				return
			}
			w.WriteHeader(http.StatusNoContent)
		case <-s.closed:
			http.Error(w, "Launcher is closing", http.StatusServiceUnavailable)
		case <-ctx.Done():
			http.Error(w, "Player did not respond", http.StatusGatewayTimeout)
		}
	})}
	go s.server.Serve(listener)
	return s, nil
}

func (s *playerSession) close() {
	close(s.closed)
	s.server.Close()
}

func (s *playerSession) play(makePlayer func() (*exec.Cmd, error), menu *resourceWindow) error {
	var stopServices <-chan struct{}
	if menu != nil {
		stopServices = menu.stopServices
		menu.mu.Lock()
		if !menu.busy {
			menu.status = ""
		}
		menu.mu.Unlock()
	}
	var restart *playerRequest
	afterRestart := false
session:
	for {
		cmd, err := makePlayer()
		if err == nil {
			err = cmd.Start()
		}
		s.resuming = false
		var restartedAt time.Time
		if afterRestart {
			restartedAt, afterRestart = time.Now(), false
		}
		if restart != nil {
			restart.result <- err
			restart = nil
		}
		if err != nil {
			return err
		}
		if s.started != nil {
			s.started(cmd.Process.Pid)
		}
		exited := make(chan error, 1)
		go func() { exited <- cmd.Wait() }()
	playing:
		for {
			var req playerRequest
			select {
			case err := <-exited:
				select {
				case <-stopServices:
					return menu.stopped(errReturnToLauncher, err)
				default:
					if err != nil && !restartedAt.IsZero() && time.Since(restartedAt) < restartCrashWindow &&
						s.restartFailed != nil && s.restartFailed() {
						log.Print("The restarted game ended at once; starting it again with the renderer and graphics card it had.")
						s.resuming = true
						continue session
					}
					return err
				}
			case <-s.windowClosed:
				if !closePlayerWindow(cmd.Process.Pid) {
					cmd.Process.Kill()
				}
				<-exited
				return nil
			case <-stopServices:
				// A launcher stop ends this session, including its server.
			case req = <-s.requests:
				if req.display {
					req.result <- s.applyDisplay(cmd.Process.Pid, req.resize)
					continue
				}
				if req.restart {
					req.result <- nil
					time.Sleep(restartNotice)
					if closePlayerWindow(cmd.Process.Pid) {
						select {
						case <-exited:
						case <-time.After(playerCloseWait):
							log.Print("The game did not close in time; ending its process.")
							cmd.Process.Kill()
							<-exited
						}
					} else {
						cmd.Process.Kill()
						<-exited
					}
					s.resuming, afterRestart = true, true
					continue session
				}
				if !req.stop {
					req.result <- nil
					continue
				}
			}
			var stopErr error
			if closePlayerWindow(cmd.Process.Pid) {
				var err error
				select {
				case err = <-exited:
				case <-time.After(playerCloseWait):
					// The game can hang in its own shutdown after it has stopped
					// drawing. Its save is on the server, so end the process.
					log.Print("The game did not close in time; ending its process.")
					cmd.Process.Kill()
					<-exited
				}
				if req.result == nil {
					return menu.stopped(errReturnToLauncher, err)
				}
				req.result <- err
				break playing
			} else {
				stopErr = errors.New("the game window is not ready to close")
			}
			if req.result != nil {
				req.result <- stopErr
			} else {
				menu.mu.Lock()
				menu.busy = false
				if menu.update != nil {
					menu.update = nil
					menu.status = "Update failed: " + stopErr.Error() + ". Try again."
				} else if menu.exiting {
					menu.exiting = false
					menu.status = "Could not exit: " + stopErr.Error() + ". Try again."
				} else {
					menu.status = "Could not stop Lunar Tear: " + stopErr.Error() + ". Try again."
				}
				menu.mu.Unlock()
			}
		}
		// Recover if the editor exits between stopping and restarting the player.
	stopped:
		for {
			select {
			case <-stopServices:
				return menu.stopped(errReturnToLauncher, nil)
			case <-s.windowClosed:
				return nil
			case req := <-s.requests:
				if req.stop || req.display {
					req.result <- nil
					continue
				}
				restart = &req
				break stopped
			case <-s.editorGone:
				log.Print("Restarting the game after Pod Programs exited during the edit.")
				break stopped
			}
		}
	}
}
