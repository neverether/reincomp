package main

import (
	"errors"
	"runtime"
	"strconv"
	"strings"
	"sync/atomic"
	"syscall"
	"unsafe"
)

// This dialog runs before extraction, so it cannot depend on WebView2,
// unpacked assets, or the server. Keep the layout in sync with first_launch_ui.c.
const (
	buildStart      = 1
	buildCancel     = 2
	buildBackground = 101
	buildEverything = 102
	buildStatus     = 103
	buildUpdate     = 0x8001
	buildFinish     = 0x8002
)

var (
	buildUser       = syscall.NewLazyDLL("user32.dll")
	buildGDI        = syscall.NewLazyDLL("gdi32.dll")
	buildKernel     = syscall.NewLazyDLL("kernel32.dll")
	buildFill       = buildUser.NewProc("FillRect")
	buildText       = buildUser.NewProc("DrawTextW")
	buildColor      = buildGDI.NewProc("SetTextColor")
	buildSelect     = buildGDI.NewProc("SelectObject")
	buildBrushColor = buildGDI.NewProc("SetDCBrushColor")
	buildDelete     = buildGDI.NewProc("DeleteObject")
	buildInvalidate = buildUser.NewProc("InvalidateRect")
	buildPost       = buildUser.NewProc("PostMessageW")
	buildCopyItem   = buildKernel.NewProc("RtlMoveMemory")
)

type buildRect struct{ left, top, right, bottom int32 }

type buildItem struct {
	kind, id, item, action, state uint32
	window, dc                    uintptr
	rect                          buildRect
	data                          uintptr
}

type buildProgress struct {
	label   string
	percent int
}

type buildDialog struct {
	frame, status                             uintptr
	options                                   [2]uintptr
	value                                     atomic.Pointer[buildProgress] // nil in the choice dialog
	skip                                      chan struct{}                 // only when the shaders are prepared
	skipped                                   atomic.Bool
	all                                       bool
	scale                                     int
	brush                                     uintptr
	fonts                                     map[int]uintptr
	paper, grid, panel, ink, command, inverse uintptr
}

func buildString(s string) *uint16 {
	p, _ := syscall.UTF16PtrFromString(s)
	return p
}

func buildDark() bool {
	var key syscall.Handle
	err := syscall.RegOpenKeyEx(syscall.HKEY_CURRENT_USER,
		buildString("Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"), 0, syscall.KEY_QUERY_VALUE, &key)
	if err != nil {
		return false
	}
	defer syscall.RegCloseKey(key)
	var value, kind uint32
	size := uint32(4)
	err = syscall.RegQueryValueEx(key, buildString("AppsUseLightTheme"), nil, &kind,
		(*byte)(unsafe.Pointer(&value)), &size)
	return err == nil && kind == syscall.REG_DWORD && value == 0
}

func (d *buildDialog) px(n int) int { return (n*d.scale + 48) / 96 }

func (d *buildDialog) rect(x, y, w, h int) buildRect {
	return buildRect{int32(d.px(x)), int32(d.px(y)), int32(d.px(x + w)), int32(d.px(y + h))}
}

func (d *buildDialog) fill(dc, color uintptr, x, y, w, h int) {
	r := d.rect(x, y, w, h)
	buildBrushColor.Call(dc, color)
	buildFill.Call(dc, uintptr(unsafe.Pointer(&r)), d.brush)
}

func (d *buildDialog) box(dc, border, color uintptr, x, y, w, h int) {
	d.fill(dc, border, x, y, w, h)
	d.fill(dc, color, x+2, y+2, w-4, h-4)
}

func (d *buildDialog) text(dc, color uintptr, size int, s string, x, y, w, h int, flags uintptr) {
	chars, err := syscall.UTF16FromString(s)
	if err != nil || len(chars) <= 1 {
		return
	}
	label, count := &chars[0], uintptr(len(chars)-1)
	font := d.fonts[size]
	if font == 0 {
		face, weight := "Segoe UI", 700
		if size == 11 || size == 24 {
			face = "Consolas"
		}
		if size == 11 || size == 14 || size == 15 {
			weight = 400
		}
		font, _, _ = buildGDI.NewProc("CreateFontW").Call(uintptr(-d.px(size)), 0, 0, 0, uintptr(weight), 0, 0, 0, 1, 0, 0, 5, 0,
			uintptr(unsafe.Pointer(buildString(face))))
		d.fonts[size] = font
	}
	previous, _, _ := buildSelect.Call(dc, font)
	r := d.rect(x, y, w, h)
	if size == 11 {
		extra := d.px(1)
		// DrawText centers the unspaced text. Include the gaps between
		// letters when centering the platform badge at the current DPI.
		if flags == lineCenter {
			var extent struct{ width, height int32 }
			ok, _, _ := buildGDI.NewProc("GetTextExtentPoint32W").Call(dc, uintptr(unsafe.Pointer(label)), count, uintptr(unsafe.Pointer(&extent)))
			if ok != 0 {
				width := extent.width + int32(extra)*int32(count-1)
				r.left += (r.right - r.left - width) / 2
				flags = lineLeft
			}
		}
		spacing := buildGDI.NewProc("SetTextCharacterExtra")
		old, _, _ := spacing.Call(dc, uintptr(extra))
		defer spacing.Call(dc, old)
	}
	buildColor.Call(dc, color)
	buildText.Call(dc, uintptr(unsafe.Pointer(label)), count, uintptr(unsafe.Pointer(&r)), 0x800|flags)
	buildSelect.Call(dc, previous)
}

const (
	lineLeft   = 0x24 // DT_SINGLELINE | DT_VCENTER
	lineCenter = lineLeft | 1
	lineRight  = lineLeft | 2
)

// height is that of the window's contents in logical pixels.
func (d *buildDialog) height() int {
	switch {
	case d.value.Load() == nil:
		return 513
	case d.skip != nil:
		return 471
	}
	return 391
}

func (d *buildDialog) surface(dc uintptr) {
	height, bottom := d.height(), 363
	badge, sub := "REINCOMP // BUILD TERMINAL", "Preparing game files on this PC. You can minimize this window."
	step, rule := "[   02   B U I L D   P R O G R E S S", 273
	if d.value.Load() == nil {
		bottom = 405
		sub = "Choose how to compile the game on first launch."
		step, rule = "[   01   C O M P I L A T I O N", 231
	} else if d.skip != nil {
		badge, sub = "REINCOMP // GRAPHICS", "This keeps battles smooth."
		step, rule = "[   S H A D E R S", 146
	}
	d.fill(dc, d.paper, 0, 0, 700, height)
	for x := 0; x < 700; x += 4 {
		d.fill(dc, d.grid, x, 0, 1, height)
	}
	for y := 0; y < height; y += 4 {
		d.fill(dc, d.grid, 0, y, 700, 1)
	}
	d.fill(dc, d.ink, 0, 84, 700, 1)
	d.text(dc, d.ink, 11, badge, 30, 16, 435, 20, lineLeft)
	d.text(dc, d.ink, 20, "B U N K E R", 30, 37, 390, 31, lineLeft)
	d.fill(dc, d.ink, 511, 20, 159, 44)
	d.fill(dc, d.paper, 512, 21, 157, 42)
	d.text(dc, d.ink, 11, "WINDOWS / X86-64", 511, 20, 159, 44, lineCenter)
	d.text(dc, d.ink, 30, "NieR Re[in]carnation", 30, 109, 640, 50, lineLeft)
	d.text(dc, d.ink, 15, sub, 30, 164, 640, 34, lineLeft)
	d.text(dc, d.ink, 13, step, 30, 216, rule-30, 26, lineLeft)
	d.fill(dc, d.ink, rule, 229, 645-rule, 1)
	d.text(dc, d.ink, 13, "]", 650, 216, 20, 26, lineRight)
	d.box(dc, d.ink, d.panel, 30, 260, 640, bottom-260)
	d.fill(dc, d.ink, 25, 255, 15, 3)
	d.fill(dc, d.ink, 25, 255, 3, 15)
	d.fill(dc, d.ink, 660, bottom+2, 15, 3)
	d.fill(dc, d.ink, 672, bottom-10, 3, 15)
	if d.skip != nil {
		d.text(dc, d.ink, 15, "The next start will pick up from here.", 166, 381, 504, 62, lineLeft)
	}
}

func (d *buildDialog) draw(item *buildItem) {
	dc := item.dc
	buildGDI.NewProc("SetBkMode").Call(dc, 1)
	switch item.id {
	case buildBackground, buildEverything:
		selected := (item.id == buildEverything) == d.all
		paper, ink := d.panel, d.ink
		if selected {
			paper, ink = d.command, d.inverse
		}
		d.box(dc, d.ink, paper, 0, 0, 296, 109)
		title := "COMPILE IN BACKGROUND"
		detail := "Start sooner. Work resumes next time you play. New areas may pause while they load."
		if item.id == buildEverything {
			title = "COMPILE EVERYTHING FIRST"
			detail = "Setup can take tens of minutes. No background compilation runs while you play."
		}
		dot := "○"
		if selected {
			dot = "◉"
		}
		d.text(dc, ink, 16, dot, 14, 11, 18, 25, lineCenter)
		d.text(dc, ink, 13, title, 38, 11, 246, 25, lineLeft)
		d.text(dc, ink, 14, detail, 16, 39, 264, 66, 0x10) // DT_WORDBREAK
	case buildCancel:
		label := "C A N C E L"
		if d.skip != nil {
			label = "S K I P"
		}
		d.box(dc, d.ink, d.paper, 0, 0, 116, 62)
		d.text(dc, d.ink, 13, label, 0, 0, 116, 62, lineCenter)
	case buildStart:
		d.fill(dc, d.command, 0, 0, 512, 62)
		d.text(dc, d.inverse, 13, "S T A R T   C O M P I L A T I O N    ▶", 0, 0, 512, 62, lineCenter)
	case buildStatus:
		status := d.value.Load()
		d.fill(dc, d.panel, 0, 0, 604, 67)
		d.text(dc, d.ink, 16, status.label, 0, 0, 506, 31, lineLeft|0x8000)
		d.text(dc, d.ink, 24, strconv.Itoa(status.percent)+"%", 506, 0, 98, 31, lineRight)
		d.box(dc, d.ink, d.panel, 0, 41, 604, 26)
		d.fill(dc, d.command, 5, 46, 594*status.percent/100, 16)
		return
	}
	if item.state&0x11 != 0 { // pressed or keyboard focus
		r := item.rect
		inset := int32(d.px(5))
		r.left += inset
		r.top += inset
		r.right -= inset
		r.bottom -= inset
		buildUser.NewProc("DrawFocusRect").Call(dc, uintptr(unsafe.Pointer(&r)))
	}
}

func (d *buildDialog) initWindow(hwnd uintptr) {
	d.frame = hwnd
	d.fonts = make(map[int]uintptr)
	d.brush, _, _ = buildGDI.NewProc("GetStockObject").Call(18) // DC_BRUSH
	// Win32 COLORREF stores red in the low byte.
	d.paper, d.grid, d.panel, d.ink, d.command, d.inverse = 0xb8ced3, 0xb1c6cb, 0xbdd3d8, 0x2f373a, 0x181c1e, 0xc8dfe4
	if buildDark() {
		d.paper, d.grid, d.panel, d.ink, d.command, d.inverse = 0x131819, 0x1b2122, 0x191f20, 0xbad3d9, 0xbad3d9, 0x0f1516
		dark := uint32(1)
		dwm := syscall.NewLazyDLL("dwmapi.dll").NewProc("DwmSetWindowAttribute")
		if dwm.Find() == nil {
			dwm.Call(hwnd, 20, uintptr(unsafe.Pointer(&dark)), 4)
		}
	}
	choice, height := d.value.Load() == nil, d.height()
	d.scale = 96
	dpi := buildUser.NewProc("GetDpiForWindow")
	if dpi.Find() == nil {
		if n, _, _ := dpi.Call(hwnd); n != 0 {
			d.scale = int(n)
		}
	}
	var work buildRect
	buildUser.NewProc("SystemParametersInfoW").Call(48, 0, uintptr(unsafe.Pointer(&work)), 0)
	sw, sh := int(work.right-work.left), int(work.bottom-work.top)
	if sw > 0 && sh > 0 {
		d.scale = max(48, min(d.scale, 96*(sw-24)/700, 96*(sh-64)/height))
	}
	shell := d.rect(0, 0, 700, height)
	style, _, _ := buildUser.NewProc("GetWindowLongW").Call(hwnd, ^uintptr(15))
	buildUser.NewProc("AdjustWindowRect").Call(uintptr(unsafe.Pointer(&shell)), style, 0)
	w, h := int(shell.right-shell.left), int(shell.bottom-shell.top)
	buildUser.NewProc("MoveWindow").Call(hwnd, uintptr(int(work.left)+(sw-w)/2), uintptr(int(work.top)+(sh-h)/2), uintptr(w), uintptr(h), 0)
	control := func(id int, title string, x, y, w, h int) uintptr {
		class, flags := "BUTTON", 0x5001000b // WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW
		if id == buildBackground || id == buildEverything {
			flags |= 0x4000 // BS_NOTIFY: arrow-key focus selects the option.
			if id == buildEverything {
				flags &^= 0x10000
			}
		}
		if id == buildBackground || id == buildCancel {
			flags |= 0x20000
		}
		if id == buildStatus {
			class, flags = "STATIC", 0x5000000d
		}
		r := d.rect(x, y, w, h)
		child, _, _ := buildUser.NewProc("CreateWindowExW").Call(0, uintptr(unsafe.Pointer(buildString(class))),
			uintptr(unsafe.Pointer(buildString(title))), uintptr(flags), uintptr(r.left), uintptr(r.top),
			uintptr(r.right-r.left), uintptr(r.bottom-r.top), hwnd, uintptr(id), 0, 0)
		return child
	}
	if choice {
		d.options[0] = control(buildBackground, "Compile in &background", 48, 278, 296, 109)
		d.options[1] = control(buildEverything, "Compile &everything first", 356, 278, 296, 109)
		control(buildCancel, "Cancel", 30, 423, 116, 62)
		control(buildStart, "Start compilation", 158, 423, 512, 62)
	} else {
		menu, _, _ := buildUser.NewProc("GetSystemMenu").Call(hwnd, 0)
		buildUser.NewProc("DeleteMenu").Call(menu, 0xf060, 0) // installation owns this window
		d.status = control(buildStatus, d.value.Load().label, 48, 278, 604, 67)
		if d.skip != nil {
			control(buildCancel, "Skip", 30, 381, 116, 62)
		}
	}
}

func (d *buildDialog) selectMode(all bool) {
	if d.all == all {
		return
	}
	d.all = all
	for i, option := range d.options {
		// Tab enters the group at the selected option. Left and right
		// move within it, just like the GTK radio buttons.
		style, _, _ := buildUser.NewProc("GetWindowLongW").Call(option, ^uintptr(15))
		style &^= 0x10000
		if (i == 1) == all {
			style |= 0x10000
		}
		buildUser.NewProc("SetWindowLongW").Call(option, ^uintptr(15), style)
		buildInvalidate.Call(option, 0, 0)
	}
}

func (d *buildDialog) process(hwnd, msg, wparam, lparam uintptr) uintptr {
	switch msg {
	case 0x110: // WM_INITDIALOG
		d.initWindow(hwnd)
		return 1
	case 0x14: // WM_ERASEBKGND
		buildGDI.NewProc("SetBkMode").Call(wparam, 1)
		d.surface(wparam)
		return 1
	case 0x2b: // WM_DRAWITEM
		// The dialog manager owns DRAWITEMSTRUCT only during this callback.
		var item buildItem
		buildCopyItem.Call(uintptr(unsafe.Pointer(&item)), lparam, unsafe.Sizeof(item))
		d.draw(&item)
		return 1
	case buildUpdate:
		v := d.value.Load()
		text := v.label + " " + strconv.Itoa(v.percent) + "%"
		buildUser.NewProc("SetWindowTextW").Call(d.status, uintptr(unsafe.Pointer(buildString(text))))
		buildInvalidate.Call(d.status, 0, 0)
		return 1
	case 0x111: // WM_COMMAND
		if d.value.Load() != nil {
			// Skip has the focus. Enter arrives as buildStart, and Escape as buildCancel.
			if id := uint16(wparam); d.skip != nil && (id == buildStart || id == buildCancel) {
				select {
				case d.skip <- struct{}{}:
				default: // pressed before
				}
				d.skipped.Store(true)
				d.value.Store(&buildProgress{shadersEnding, d.value.Load().percent})
				buildPost.Call(hwnd, buildUpdate, 0, 0)
			}
			return 1
		}
		switch uint16(wparam) {
		case buildBackground, buildEverything:
			if event := wparam >> 16; event == 0 || event == 6 { // BN_CLICKED or BN_SETFOCUS
				d.selectMode(uint16(wparam) == buildEverything)
			}
		case buildStart:
			id := uintptr(buildBackground)
			if d.all {
				id = buildEverything
			}
			buildUser.NewProc("EndDialog").Call(hwnd, id)
		case buildCancel:
			buildUser.NewProc("EndDialog").Call(hwnd, buildCancel)
		default:
			return 0
		}
		return 1
	case 0x10, buildFinish: // WM_CLOSE, or a finished install
		if msg == buildFinish || d.value.Load() == nil {
			buildUser.NewProc("EndDialog").Call(hwnd, buildCancel)
		}
		return 1
	}
	return 0
}

func (d *buildDialog) show(ready chan<- uintptr) (string, error) {
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	// Use system DPI on this UI thread only, preserving the game's settings.
	awareness := buildUser.NewProc("SetThreadDpiAwarenessContext")
	if awareness.Find() == nil {
		if prev, _, _ := awareness.Call(^uintptr(1)); prev != 0 {
			defer awareness.Call(prev)
		}
	}
	title := "NieR Re[in]carnation — First launch"
	if ready != nil {
		title = "Preparing NieR Re[in]carnation"
	}
	// DLGTEMPLATE without children. Position the controls in logical pixels
	// after Windows has selected a monitor and DPI for this dialog.
	template := []uint16{0x880, 0x82ca, 0, 0, 0, 0, 0, 100, 100, 0, 0}
	template = append(template, syscall.StringToUTF16(title)...)
	callback := syscall.NewCallback(func(hwnd, msg, wparam, lparam uintptr) uintptr {
		r := d.process(hwnd, msg, wparam, lparam)
		if msg == 0x110 && ready != nil {
			ready <- hwnd
		}
		return r
	})
	instance, _, _ := buildKernel.NewProc("GetModuleHandleW").Call(0)
	id, _, err := buildUser.NewProc("DialogBoxIndirectParamW").Call(instance, uintptr(unsafe.Pointer(&template[0])), 0, callback, 0)
	runtime.KeepAlive(template)
	if ready != nil && d.frame == 0 {
		ready <- 0
	}
	for _, f := range d.fonts {
		buildDelete.Call(f)
	}
	switch id {
	case buildBackground:
		return "background", nil
	case buildEverything:
		return "all", nil
	case buildCancel:
		return "", errSetupCancelled
	}
	return "", errors.New("opening first-launch dialog: " + err.Error())
}

func compilationDialog() (string, error) {
	return new(buildDialog).show(nil)
}

func openBuildProgress() (func(string, int), func()) {
	return new(buildDialog).open("Preparing game files")
}

// While the driver still files what it has built, after Skip.
const shadersEnding = "Finishing…"

// openShaderProgress shows how far the shaders are, with a button to skip them.
func openShaderProgress() (func(shaderProgress), <-chan struct{}, func()) {
	d := &buildDialog{skip: make(chan struct{}, 1)}
	set, done := d.open("Preparing shaders")
	return func(p shaderProgress) {
		label := strings.TrimSuffix(p.Left, ".")
		if d.skipped.Load() {
			label = shadersEnding
		} else if label == "" {
			label = "Preparing shaders"
		}
		set(label, p.Percent)
	}, d.skip, done
}

func (d *buildDialog) open(text string) (func(string, int), func()) {
	d.value.Store(&buildProgress{text, 0})
	ready, done := make(chan uintptr, 1), make(chan struct{})
	go func() { defer close(done); d.show(ready) }()
	hwnd := <-ready
	return func(text string, percent int) {
			if hwnd != 0 {
				d.value.Store(&buildProgress{text, max(0, min(percent, 100))})
				buildPost.Call(hwnd, buildUpdate, 0, 0)
			}
		}, func() {
			if hwnd != 0 {
				buildPost.Call(hwnd, buildFinish, 0, 0)
			}
			<-done
		}
}
