package main

import (
	"runtime"
	"strconv"
	"syscall"
	"unicode/utf16"
	"unsafe"
)

func init() {
	chooseCompilation = compilationDialog
	openProgressWindow = func(text string) (func(string), func()) {
		update, close := openStatusWindow(text, false)
		return func(s string) { update(s, 0) }, close
	}
	openInstallWindow = func() (func(string, int), func()) {
		return openStatusWindow("Preparing game files...", true)
	}
}

// A native modal dialog gives keyboard navigation, scaling in dialog units
// and an explicit Cancel without a dependency on a browser or an installed UI.
func compilationDialog() (string, error) {
	const background, all, cancel = 101, 102, 2
	const button, label = 0x80, 0x82
	// DLGTEMPLATE (DS_SETFONT | DS_CENTER | DS_MODALFRAME, caption and system menu).
	template := []uint16{0x8c0, 0x80c8, 0, 0, 6, 0, 0, 342, 163, 0, 0}
	text := func(s string) {
		template = append(template, utf16.Encode([]rune(s))...)
		template = append(template, 0)
	}
	text("Nier Reincarnation — First launch")
	template = append(template, 10)
	text("Segoe UI")
	control := func(class, id, x, y, w, h, style uint16, caption string) {
		if len(template)%2 != 0 {
			template = append(template, 0)
		}
		flags := uint16(0x5000) // WS_CHILD | WS_VISIBLE
		if class == button {
			flags |= 1 // WS_TABSTOP
		}
		template = append(template, style, flags, 0, 0, x, y, w, h, id, 0xffff, class)
		text(caption)
		template = append(template, 0)
	}
	control(label, 0xffff, 12, 10, 318, 20, 0, "How would you like to compile the game on this PC?")
	control(button, background, 12, 31, 118, 26, 1, "Compile in &background")
	control(label, 0xffff, 140, 29, 190, 45, 0, "Start sooner. The rest compiles while you play and resumes next time. New areas may pause briefly to load.")
	control(button, all, 12, 82, 118, 26, 0, "Compile &everything first")
	control(label, 0xffff, 140, 80, 190, 44, 0, "Wait longer before playing. This can take tens of minutes. No background compiler runs during play.")
	control(button, cancel, 258, 132, 72, 21, 0, "Cancel")
	user := syscall.NewLazyDLL("user32.dll")
	end := user.NewProc("EndDialog")
	callback := syscall.NewCallback(func(hwnd, msg, wparam, lparam uintptr) uintptr {
		switch msg {
		case 0x0110: // WM_INITDIALOG
			return 1
		case 0x0111: // WM_COMMAND
			switch id := uint16(wparam); id {
			case background, all, cancel:
				end.Call(hwnd, uintptr(id))
				return 1
			}
		case 0x0010: // WM_CLOSE
			end.Call(hwnd, cancel)
			return 1
		}
		return 0
	})
	instance, _, _ := syscall.NewLazyDLL("kernel32.dll").NewProc("GetModuleHandleW").Call(0)
	result, _, err := user.NewProc("DialogBoxIndirectParamW").Call(instance, uintptr(unsafe.Pointer(&template[0])), 0, callback, 0)
	runtime.KeepAlive(template)
	switch result {
	case background:
		return "background", nil
	case all:
		return "all", nil
	case cancel:
		return "", errSetupCancelled
	}
	return "", err
}

func openStatusWindow(text string, progress bool) (func(string, int), func()) {
	user := syscall.NewLazyDLL("user32.dll")
	kernel := syscall.NewLazyDLL("kernel32.dll")
	create, destroy := user.NewProc("CreateWindowExW"), user.NewProc("DestroyWindow")
	getMessage, translate, dispatch := user.NewProc("GetMessageW"), user.NewProc("TranslateMessage"), user.NewProc("DispatchMessageW")
	metrics, setText, postThread := user.NewProc("GetSystemMetrics"), user.NewProc("SetWindowTextW"), user.NewProc("PostThreadMessageW")
	sendMessage, stockObject := user.NewProc("SendMessageW"), syscall.NewLazyDLL("gdi32.dll").NewProc("GetStockObject")
	utf16 := func(s string) uintptr {
		p, _ := syscall.UTF16PtrFromString(s)
		return uintptr(unsafe.Pointer(p))
	}
	type window struct{ label, bar, percent, thread uintptr }
	ready := make(chan window, 1)
	go func() {
		// A window belongs to the thread that created it, which must also pump its messages.
		runtime.LockOSThread()
		defer runtime.UnlockOSThread()
		width, height := uintptr(440), uintptr(120)
		if progress {
			width, height = 480, 144
			syscall.NewLazyDLL("comctl32.dll").NewProc("InitCommonControls").Call()
		}
		const overlapped, caption, visible, child = 0x00000000, 0x00C00000, 0x10000000, 0x40000000
		const center, centerImage, noPrefix = 0x1, 0x200, 0x80
		screenW, _, _ := metrics.Call(0)
		screenH, _, _ := metrics.Call(1)
		// The built-in dialog class needs no window procedure of our own.
		frame, _, _ := create.Call(0, utf16("#32770"), utf16("Nier Reincarnation"), overlapped|caption|visible,
			(screenW-width)/2, (screenH-height)/2, width, height, 0, 0, 0, 0)
		var label, bar, percent, font uintptr
		if frame != 0 {
			const setFont = 0x0030
			if progress {
				const right = 2
				label, _, _ = create.Call(0, utf16("STATIC"), utf16(text), child|visible|noPrefix,
					24, 21, width-120, 26, frame, 0, 0, 0)
				percent, _, _ = create.Call(0, utf16("STATIC"), utf16("0%"), child|visible|right,
					width-96, 21, 48, 26, frame, 0, 0, 0)
				bar, _, _ = create.Call(0, utf16("msctls_progress32"), 0, child|visible,
					24, 57, width-72, 14, frame, 0, 0, 0)
				font, _, _ = syscall.NewLazyDLL("gdi32.dll").NewProc("CreateFontW").Call(
					20, 0, 0, 0, 400, 0, 0, 0, 1, 0, 0, 5, 0, utf16("Segoe UI"))
			} else {
				label, _, _ = create.Call(0, utf16("STATIC"), utf16(text), child|visible|center|centerImage|noPrefix,
					10, 10, width-36, height-60, frame, 0, 0, 0)
			}
			if font != 0 {
				defer syscall.NewLazyDLL("gdi32.dll").NewProc("DeleteObject").Call(font)
			} else {
				const defaultGUIFont = 17
				font, _, _ = stockObject.Call(defaultGUIFont)
			}
			sendMessage.Call(label, setFont, font, 1)
			if percent != 0 {
				sendMessage.Call(percent, setFont, font, 1)
			}
		}
		thread, _, _ := kernel.NewProc("GetCurrentThreadId").Call()
		ready <- window{label, bar, percent, thread}
		var message [48]byte
		for frame != 0 {
			got, _, _ := getMessage.Call(uintptr(unsafe.Pointer(&message[0])), 0, 0, 0)
			if int32(got) <= 0 {
				break
			}
			translate.Call(uintptr(unsafe.Pointer(&message[0])))
			dispatch.Call(uintptr(unsafe.Pointer(&message[0])))
		}
		if frame != 0 {
			destroy.Call(frame)
		}
	}()
	shown := <-ready
	const quit = 0x0012
	return func(s string, percent int) {
			if shown.label != 0 {
				setText.Call(shown.label, utf16(s))
			}
			if shown.percent != 0 {
				setText.Call(shown.percent, utf16(strconv.Itoa(percent)+"%"))
			}
			if shown.bar != 0 {
				const setPosition = 0x0402
				sendMessage.Call(shown.bar, setPosition, uintptr(percent), 0)
			}
		}, func() {
			postThread.Call(shown.thread, quit, 0, 0)
		}
}
