# NPClientBridge

Lets TrackIR connect to MSFS 2024 (and other 64-bit TrackIR games) no matter which starts first, and reconnects if TrackIR5 is closed and reopened mid-flight.

## Install

1. Close the sim and any TrackIR games.
2. Download `NPClientBridge-Setup-<version>.exe` from [Releases](https://github.com/pchimbolo/NPClientBridge/releases) and run it.
3. The installer is not code-signed. If SmartScreen appears, click **More Info**, then **Run Anyway**.

Requires the NaturalPoint TrackIR5 software on 64-bit Windows 10 or 11.

- **After a TrackIR update:** the update puts the original DLL back. Run **Re-Apply After TrackIR Update** from the Start menu.
- **Uninstall:** Settings > Apps > NPClientBridge. The original NaturalPoint DLL is restored.

## How It Works

Games load `NPClient64.dll` from the TrackIR5 folder. They poll `NP_GetSignature` until TrackIR5 publishes its signature, then handshake once. If TrackIR5 isn't running, or is restarted later, the game never tries again.

The bridge replaces `NPClient64.dll` with a proxy and renames the genuine DLL to `NPClient64_NP.dll`. The proxy forwards every call to the genuine DLL, tells the game the handshake succeeded, and replays the handshake whenever TrackIR5.exe appears. Head tracking data is passed through untouched.

It also covers two MSFS quirks:

- **Signature fallback:** if TrackIR5 is running but still reports a "Not Set" signature, the proxy returns TrackIR's standard signature so the game connects instead of waiting for a TrackIR5 restart.
- **Double registration:** MSFS registers its window twice at startup. The second "already registered" reply is treated as connected, so no needless reconnect happens.

## Config And Log

`C:\ProgramData\NPClientBridge\NPClientBridge.ini` is re-read live while a game runs. No restart needed.

| Setting | Default | Meaning |
|---|---|---|
| `Enabled` | `1` | `0` = plain pass-through (for example, for games with anti-cheat) |
| `Log` | `1` | Write `NPClientBridge.log` in the same folder |
| `RetryMs` | `2000` | How often to check whether TrackIR5 started or stopped |
| `ReloadAfterFailures` | `5` | Reload the genuine DLL after this many failed reconnects (`0` = never) |
| `SignatureFallback` | `1` | Return the standard signature when TrackIR5 runs but reports "Not Set" |
| `TrackIRProcess` | `TrackIR5.exe` | Process name to watch |

The log records each handshake step, signature state changes, `NP_GetData` status changes and frame stalls. Include it when reporting a problem.

## Build

Needs VS 2019 Build Tools and Inno Setup 7.

- `build.cmd` builds `bin\NPClient64.dll` and `bin\NPClientBridge-Reapply.exe`.
- `build-installer.cmd` runs `build.cmd`, then builds `dist\NPClientBridge-Setup-<version>.exe` from `installer\NPClientBridge.iss`. The version comes from `src\NPClientBridge.rc`.
- For local testing without the installer: close the sim, run `.\install.cmd` (asks for admin), and `.\uninstall.cmd` to restore the original DLL.

## Version History

- **1.0.2:** signature fallback, no reconnect on MSFS's double registration, more diagnostic logging.
- **1.0.1:** standalone Re-Apply tool (replaces the installer copying itself), read-only "DLL in use" check, fewer antivirus flags.
- **1.0.0:** first release.

## License

MIT. See `LICENSE`.

NPClientBridge is not affiliated with NaturalPoint. TrackIR is a trademark of NaturalPoint, Inc.
