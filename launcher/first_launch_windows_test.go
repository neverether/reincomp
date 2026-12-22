package main

import (
	"runtime"
	"testing"
)

// Measure the painted header. DrawText's layout rectangle alone doesn't
// account for the character spacing applied by GDI.
func TestBuildBadgeCentered(t *testing.T) {
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	screen, _, _ := buildUser.NewProc("GetDC").Call(0)
	defer buildUser.NewProc("ReleaseDC").Call(0, screen)
	dc, _, _ := buildGDI.NewProc("CreateCompatibleDC").Call(screen)
	defer buildGDI.NewProc("DeleteDC").Call(dc)
	bitmap, _, _ := buildGDI.NewProc("CreateCompatibleBitmap").Call(screen, 1400, 170)
	defer buildDelete.Call(bitmap)
	old, _, _ := buildSelect.Call(dc, bitmap)
	defer buildSelect.Call(dc, old)
	brush, _, _ := buildGDI.NewProc("GetStockObject").Call(18)
	buildGDI.NewProc("SetBkMode").Call(dc, 1)
	pixel := buildGDI.NewProc("GetPixel")
	for _, dpi := range []int{96, 120, 144, 168, 192} {
		d := &buildDialog{scale: dpi, fonts: make(map[int]uintptr), ink: 0xffffff, brush: brush}
		d.surface(dc)
		for _, font := range d.fonts {
			buildDelete.Call(font)
		}

		left, right := d.px(512), d.px(669)
		first, last := right, left
		for x := left; x < right; x++ {
			for y := d.px(22); y < d.px(62); y++ {
				c, _, _ := pixel.Call(dc, uintptr(x), uintptr(y))
				if c&0xff > 127 {
					first, last = min(first, x), max(last, x)
					break
				}
			}
		}
		a, b := first-left, right-last-1
		t.Logf("%d DPI: left %d px, right %d px", dpi, a, b)
		if last <= first || min(a, b) < d.px(6) || max(a, b)-min(a, b) > 2 {
			t.Errorf("platform label missing, clipped or off-center at %d DPI", dpi)
		}
	}
}
