# Mute the Windows audio sessions of every process started from a test folder, for as long as the test runs.
# The game tests start the game with -nosound, but the Windows player still opens an audio session.
param([Parameter(Mandatory)][string]$Root,[int]$Seconds=600)
$ErrorActionPreference='Stop'
Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
[ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] class MMDeviceEnumerator {}
[Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
interface IMMDeviceEnumerator { int EnumAudioEndpoints(); [PreserveSig] int GetDefaultAudioEndpoint(int flow, int role, out IMMDevice device); }
[Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
interface IMMDevice { [PreserveSig] int Activate(ref Guid iid, int context, IntPtr parameters, [MarshalAs(UnmanagedType.IUnknown)] out object result); }
[Guid("77AA99A0-1BD6-484F-8BC7-2C654C9A9B6F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
interface IAudioSessionManager2 { int GetAudioSessionControl(); int GetSimpleAudioVolume(); [PreserveSig] int GetSessionEnumerator(out IAudioSessionEnumerator sessions); }
[Guid("E2F5BB11-0570-40CA-ACDD-3AA01277DEE8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
interface IAudioSessionEnumerator { [PreserveSig] int GetCount(out int count); [PreserveSig] int GetSession(int index, out IAudioSessionControl2 session); }
[Guid("BFB7FF88-7239-4FC9-8FA2-07C950BE9C6D"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
interface IAudioSessionControl2 {
    int GetState(); int GetDisplayName(); int SetDisplayName(); int GetIconPath(); int SetIconPath(); int GetGroupingParam();
    int SetGroupingParam(); int RegisterAudioSessionNotification(); int UnregisterAudioSessionNotification();
    int GetSessionIdentifier(); int GetSessionInstanceIdentifier(); [PreserveSig] int GetProcessId(out uint process);
}
[Guid("87CE5498-68D6-44E5-9215-6DA47EF883D8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
interface ISimpleAudioVolume {
    int SetMasterVolume(); int GetMasterVolume(); [PreserveSig] int SetMute([MarshalAs(UnmanagedType.Bool)] bool mute, ref Guid context);
    [PreserveSig] int GetMute([MarshalAs(UnmanagedType.Bool)] out bool mute);
}
public static class TestAudio {
    // Mutes the sessions of the given processes on the default output; returns the ones newly muted.
    public static List<uint> Mute(HashSet<uint> processes) {
        var done = new List<uint>();
        IMMDevice device; object activated; IAudioSessionEnumerator sessions; int count;
        var enumerator = (IMMDeviceEnumerator)new MMDeviceEnumerator();
        if (enumerator.GetDefaultAudioEndpoint(0, 1, out device) != 0) return done;
        var iid = typeof(IAudioSessionManager2).GUID;
        if (device.Activate(ref iid, 23, IntPtr.Zero, out activated) != 0) return done;
        if (((IAudioSessionManager2)activated).GetSessionEnumerator(out sessions) != 0 || sessions.GetCount(out count) != 0) return done;
        for (int i = 0; i < count; i++) {
            IAudioSessionControl2 session; uint process; bool muted; var none = Guid.Empty;
            if (sessions.GetSession(i, out session) != 0 || session.GetProcessId(out process) != 0 || !processes.Contains(process)) continue;
            var volume = (ISimpleAudioVolume)session;
            if (volume.GetMute(out muted) == 0 && !muted && volume.SetMute(true, ref none) == 0) done.Add(process);
        }
        return done;
    }
}
'@
$root=[IO.Path]::GetFullPath($Root).TrimEnd('\')+'\'
$end=(Get-Date).AddSeconds($Seconds)
while((Get-Date) -lt $end){
    $ids=[System.Collections.Generic.HashSet[uint32]]::new()
    foreach($p in Get-Process){ try{ if($p.Path -and $p.Path.StartsWith($root,[StringComparison]::OrdinalIgnoreCase)){ [void]$ids.Add([uint32]$p.Id) } }catch{} }
    if($ids.Count){ foreach($id in [TestAudio]::Mute($ids)){ "Muted the audio of process $id" } }
    Start-Sleep -Milliseconds 500
}
