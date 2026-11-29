// Compiled into the pinned Bunker mobile package through the Linux Go overlay.
package mobile

import "syscall"

func availableMemory() uint64 {
	var info syscall.Sysinfo_t
	if syscall.Sysinfo(&info) != nil {
		return 0
	}
	return (uint64(info.Freeram) + uint64(info.Bufferram)) * uint64(info.Unit)
}
