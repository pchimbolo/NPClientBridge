# NPClientBridge

Lets TrackIR connect to MSFS 2024 (and any other 64-bit TrackIR game) no matter which starts first, and reconnect if TrackIR5 is closed and reopened mid-flight.

## How It Works

Games load `NPClient64.dll` from the TrackIR5 folder and handshake with TrackIR5.exe once at startup. If TrackIR5 isn't running, that handshake fails and the game never tries again.

The bridge replaces `NPClient64.dll` with a proxy and renames the genuine DLL to `NPClient64_NP.dll`. The proxy forwards every call to the genuine DLL, tells the game the handshake succeeded, and replays the handshake whenever TrackIR5.exe appears. Head tracking data is passed through untouched.

## Build / Install

1. `build.cmd` builds `bin\NPClient64.dll` (needs VS 2019 Build Tools).
2. Close the sim, then run `install.cmd` (asks for admin).
3. `uninstall.cmd` puts the original DLL back.

Re-run `install.cmd` after any TrackIR software update, because the update restores the original DLL.

## Installer (For Distribution)

`build-installer.cmd` builds the DLL, then `installer\NPClientBridge.iss` (Inno Setup 7) into `dist\NPClientBridge-Setup-<version>.exe`. The version comes from `src\NPClientBridge.rc`.

The installer shows an antivirus notice, finds TrackIR5 through the registry, backs up the genuine DLL, and adds Start menu shortcuts for "Re-Apply After TrackIR Update" and the config/log folder. Uninstalling from Settings > Apps restores the genuine DLL.

## Config And Log

`C:\ProgramData\NPClientBridge\NPClientBridge.ini` is re-read live (no restart). The log is in the same folder.

## License

MIT. See `LICENSE`.
