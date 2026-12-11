package main

import (
	"syscall"
	"unsafe"
)

// Started without a terminal, the server's addresses are shown in a window,
// and closing it stops the server.
func init() {
	console := waitHosting
	waitHosting = func(text string) <-chan struct{} {
		if window, _, _ := syscall.NewLazyDLL("kernel32.dll").NewProc("GetConsoleWindow").Call(); window != 0 {
			return console(text)
		}
		message, _ := syscall.UTF16PtrFromString(text + "\n\nClose this window to stop the server.")
		title, _ := syscall.UTF16PtrFromString("Nier Reincarnation")
		closed := make(chan struct{})
		go func() {
			const iconInformation, setForeground = 0x40, 0x10000
			syscall.NewLazyDLL("user32.dll").NewProc("MessageBoxW").Call(0, uintptr(unsafe.Pointer(message)), uintptr(unsafe.Pointer(title)), iconInformation|setForeground)
			close(closed)
		}()
		return closed
	}
}
