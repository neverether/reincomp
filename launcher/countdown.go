package main

import (
	"fmt"
	"regexp"
	"strconv"
	"strings"
	"time"
)

// A countdown says how long a step still takes that reports a percentage, such
// as an import. It goes by the time the step has taken so far.
type countdown struct {
	step           string
	first, percent int // where it was first seen, and where it is now
	began, reached time.Time
}

var stepProgress = regexp.MustCompile(`^(.+) · (\d+)%$`)

// left reads a message such as "Importing NieR.7z · 42%". It returns "" for any
// other, and until the step has come far enough to tell.
func (c *countdown) left(message string, now time.Time) string {
	parts := stepProgress.FindStringSubmatch(message)
	if parts == nil {
		*c = countdown{}
		return ""
	}
	percent, _ := strconv.Atoi(parts[2])
	if parts[1] != c.step || percent < c.percent {
		*c = countdown{parts[1], percent, percent, now, now}
	} else if percent > c.percent {
		c.percent, c.reached = percent, now
	}
	took := c.reached.Sub(c.began)
	if c.percent-c.first < 2 || took < 2*time.Second || percent >= 100 {
		return ""
	}
	left := took*time.Duration(100-percent)/time.Duration(percent-c.first) - now.Sub(c.reached)
	// The next percent may be overdue. Then it takes at least as long as this.
	return timeLeft(max(left, now.Sub(c.began)*time.Duration(99-percent)/time.Duration(percent+1-c.first)))
}

// with adds the time left to the message, for a window that shows one line.
func (c *countdown) with(message string, now time.Time) string {
	if left := c.left(message, now); left != "" {
		message += " · " + strings.TrimSuffix(left, ".")
	}
	return message
}

func timeLeft(left time.Duration) string {
	switch seconds := int(left.Seconds()); {
	case seconds < 10:
		return "A few seconds left."
	case seconds <= 90:
		return fmt.Sprintf("About %d seconds left.", (seconds+9)/10*10)
	default:
		return fmt.Sprintf("About %d minutes left.", (seconds+59)/60)
	}
}
