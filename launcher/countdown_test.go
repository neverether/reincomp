package main

import (
	"fmt"
	"testing"
	"time"
)

func TestCountdown(t *testing.T) {
	var c countdown
	start := time.Now()
	at := func(seconds float64, message, want string) {
		t.Helper()
		if got := c.left(message, start.Add(time.Duration(seconds*float64(time.Second)))); got != want {
			t.Errorf("after %v s, %q: %q, not %q", seconds, message, got, want)
		}
	}
	at(0, "Importing NieR.7z", "")
	at(1, "Importing NieR.7z · 0%", "")
	at(3, "Importing NieR.7z · 1%", "") // too early to tell
	at(5, "Importing NieR.7z · 2%", "About 4 minutes left.")
	at(31, "Importing NieR.7z · 20%", "About 2 minutes left.")
	at(76, "Importing NieR.7z · 50%", "About 80 seconds left.")
	at(82, "Importing NieR.7z · 51%", "About 80 seconds left.")
	at(83, "Importing NieR.7z · 51%", "About 80 seconds left.")
	at(156, "Importing NieR.7z · 90%", "About 20 seconds left.")
	at(157, "Importing NieR.7z · 90%", "About 20 seconds left.") // it runs on between two percentages
	at(556, "Importing NieR.7z · 90%", "About 60 seconds left.") // and takes a halt into account
	at(557, "Importing NieR.7z · 99%", "A few seconds left.")
	at(558, "Importing NieR.7z · 100%", "")
	// The next step counts from its own beginning, which may be anywhere.
	at(200, "Downloading game files · 40%", "")
	at(201, "Downloading game files · 42%", "")
	at(203, "Downloading game files · 43%", "About 60 seconds left.")
	at(204, "Downloading game files · 10%", "")
	at(205, "Preparing shaders for your graphics card (42%). About 40 seconds left.", "")
	at(206, "Downloading game files · 43%", "")

	if got := new(countdown).with("Starting the game…", start); got != "Starting the game…" {
		t.Error(got)
	}
	c, last := countdown{}, ""
	for percent := range 4 {
		last = c.with(fmt.Sprintf("Checking game files for cache sharing · %d%%", percent), start.Add(time.Duration(percent)*time.Second))
	}
	if last != "Checking game files for cache sharing · 3% · About 2 minutes left" {
		t.Error(last)
	}
}
