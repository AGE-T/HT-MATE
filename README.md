# Griffin PowerMate Native
## Application Screenshot

![Griffin PowerMate Control Center](docs/images/download.png)


A native Windows controller for the **Griffin PowerMate** USB knob. The application combines a C++ device engine with a Tauri 2 desktop interface. It is designed to provide configurable knob gestures, per-application profiles, system audio controls, and LED behaviour without depending on the earlier Java or Python implementations.

> **Project status:** early native release (`0.1.0`). The Tauri interface, Rust host, C++ engine, WinUSB connection, and GUI-to-engine communication have been brought up and tested locally with a physical Griffin PowerMate on Windows. The project is still undergoing broader hardware, installer, and release validation. See [Validation status](#validation-status) before using it as a production release.

## Features

- Eight input gestures: rotate left/right, press, double press, triple press, long press, and press-rotate left/right.
- Editable gesture-to-action bindings.
- Default profile plus per-application profiles selected by the foreground executable name, for example `spotify.exe`.
- Windows audio controls through WASAPI: speaker volume, mute, and microphone mute.
- Media actions: play/pause, next track, and previous track.
- Windows input actions: keyboard shortcuts, short macros, and mouse-wheel scrolling.
- Launch configured applications, files, or URLs.
- LED modes: volume tracking, solid, pulse, flash, and off.
- Configurable click timing, long-press threshold, and rotation sensitivity.
- System tray operation, pause/resume, and optional per-user startup with Windows.
- USB disconnect handling and reconnection attempts while the application remains running.
- Configuration stored in the current Windows user's profile.

## Architecture

```text
Tauri 2 desktop host (Rust)
  ├─ Settings UI (HTML / CSS / JavaScript, hosted by WebView2)
  ├─ System tray and Windows startup integration
  └─ Sidecar process supervision and newline-delimited JSON IPC
       └─ powermate-engine.exe (native C++20)
            ├─ WinUSB device discovery and I/O
            ├─ Gesture recognition
            ├─ WASAPI audio controls
            ├─ Win32 keyboard, mouse, and process actions
            └─ LED control and configuration persistence
```

The native engine runs as a separate process. The Rust host supervises it and exchanges newline-delimited JSON messages over the child process standard input and output. The front end communicates with the host through Tauri commands and events.

The engine uses Windows APIs directly. It does not require the Java runtime, Python, Qt, or a `libusb` runtime DLL.

## Supported device and USB interface

| Property | Value |
|---|---|
| Device | Griffin PowerMate |
| USB vendor ID | `077D` |
| USB product ID | `0410` |
| Input endpoint | Interrupt IN `0x81`, 6-byte report |
| LED endpoint | Interrupt OUT `0x02`, 1-byte write |
| Button state | Bit 0 of report byte 0 |
| Rotation | Signed 8-bit delta in report byte 1 |

The native engine uses the Windows **WinUSB** API. It discovers the device-specific interface GUID registered for the device and opens the interface using overlapped I/O. Idle read timeouts are treated as normal; transfer failures cause the device handle to be closed and the engine to retry the connection.

### Required driver: WinUSB

This application requires the Griffin PowerMate to be bound to **WinUSB**. A previous Java or other utility may have installed `libusb-win32` instead. That driver is not interchangeable with WinUSB for this application.

The project includes a setup helper and the official Zadig 2.9.788 utility is fetched and verified during the Windows build. The helper checks the pinned SHA-256 digest, product version, and Authenticode publisher before launching Zadig. **It does not replace the driver automatically.** The user must review the selected device and confirm the change in Zadig.

To install or repair the driver:

1. Close other applications that may be using the PowerMate.
2. Run the bundled `Install-WinUSB.ps1` helper from an interactive PowerShell session. For an installed per-user copy, the helper is under `%LOCALAPPDATA%\Griffin PowerMate\resources\Install-WinUSB.ps1`.
3. In Zadig, enable **Options → List All Devices**.
4. Select **Griffin PowerMate (`077D:0410`)**. Verify the VID/PID before proceeding.
5. Select **WinUSB** and use **Replace Driver** (or **Install Driver**, depending on the current driver).
6. Reconnect the device and restart Griffin PowerMate Native.

Do not change the driver for a similarly named device. Replacing the driver can prevent older software that expects `libusb-win32` from using the PowerMate until that software's driver is restored.

**Known issue:** the current GUI **Install / repair** launcher may report that Zadig was opened even when its window did not appear. The bundled helper has been verified when launched directly from an interactive PowerShell session. Until the GUI launcher is corrected, use the helper directly as described above and check its output.

## Default bindings

The initial configuration uses these default actions. All bindings can be changed in the UI.

| Gesture | Default action |
|---|---|
| Rotate right | Increase system volume |
| Rotate left | Decrease system volume |
| Press | Toggle speaker mute |
| Double press | Media play/pause |
| Triple press | Next track |
| Long press | Toggle microphone mute |
| Press + rotate right | Scroll down |
| Press + rotate left | Scroll up |

A sample `spotify.exe` profile is also created by default: press sends Space, double press sends `Ctrl+Right`, and triple press sends `Ctrl+Left`.

Supported action types are `volume_up`, `volume_down`, `mute`, `mic_mute_toggle`, `media_play_pause`, `media_next`, `media_prev`, `scroll_up`, `scroll_down`, `key`, `macro`, and `launch`.

## LED modes

- **Volume tracking:** LED level follows the current default audio output volume and fades after a configurable delay.
- **Solid:** fixed brightness.
- **Pulse:** continuously pulses at the configured speed.
- **Flash:** alternates between on and off intervals.
- **Off:** turns the LED off.

The **Test LED** control requests a short LED preview on the connected device. A visible UI log entry means the request was submitted; it is not, by itself, proof that the hardware write succeeded. Confirm the physical LED response when testing.

## Configuration and data

The engine stores user settings at:

```text
%APPDATA%\GriffinPowerMate\config.json
```

The configuration includes profiles, gesture bindings, LED settings, gesture timing, and the Windows startup preference. The engine validates loaded settings and writes updates through a temporary file followed by an atomic replacement. Invalid configuration is preserved with an `.invalid` suffix before defaults are restored.

## Install a Windows build

A Windows x64 NSIS installer is generated by the build process. The installer is per-user and does not require a machine-wide application installation.

The installer uses Microsoft's WebView2 Evergreen bootstrapper mode. An internet connection may be required on a machine where the WebView2 Runtime is not already installed.

The repository's local build script writes the installer and build evidence to:

```text
release/GriffinPowerMate-Setup-x64.exe
release/SHA256.txt
release/engine-dependencies.txt
release/Cargo.lock
release/cargo-metadata.json
```

The installer is currently **not Authenticode-signed**. Verify its SHA-256 against `release/SHA256.txt` before sharing it. A matching hash confirms file integrity relative to that hash record; it does not establish publisher identity.

## Build from source on Windows

### Prerequisites

- Windows 10 or Windows 11, x64.
- Visual Studio 2022 with the MSVC x64 C++ toolchain and Windows SDK.
- CMake 3.28 or newer.
- Rust toolchain `1.100.1` for `x86_64-pc-windows-msvc` (pinned in `rust-toolchain.toml`).
- Internet access for the first dependency downloads and the WebView2 bootstrapper.
- An x64 **Developer PowerShell for Visual Studio** session so `cl`, `msbuild`, and `dumpbin` are available.

Node.js is not required for the static HTML/CSS/JavaScript front end.

### Build the installer

Open **Developer PowerShell for VS 2022**, change to the repository root, and run:

```powershell
Set-ExecutionPolicy -Scope Process Bypass -Force
.\scripts\build-windows.ps1
```

The script:

1. Downloads and verifies the pinned Zadig utility.
2. Configures and builds the C++20 engine and gesture regression tests.
3. Runs CTest.
4. Inspects the native engine import table with `dumpbin /dependents` and rejects selected unexpected runtime dependencies.
5. Stages the engine as the Tauri sidecar.
6. Generates a Cargo lockfile if one is not present, validates dependency metadata, and runs `cargo audit` and `cargo deny`.
7. Builds the Tauri NSIS installer.
8. Writes the installer, SHA-256, engine dependency report, Cargo lockfile, and Cargo metadata to `release/`.

For a reproducible public build, review and commit `src-tauri/Cargo.lock` to the repository. Do not rely on CI to resolve a fresh dependency graph for every release.

### Run the portable gesture tests

The platform-independent gesture core can be built and tested without the Windows-only device engine:

```powershell
cmake -S . -B build/portable -DPOWERMATE_BUILD_TESTS=ON
cmake --build build/portable --config Release
ctest --test-dir build/portable -C Release --output-on-failure
```

On non-Windows platforms, CMake skips the WinUSB/WASAPI sidecar. The complete application and hardware engine require a Windows x64 build.

## GitHub Actions

The workflow at `.github/workflows/windows-build.yml` is configured to run on:

- pushes to `main`;
- pushes of tags matching `v*`;
- manual `workflow_dispatch` runs.

It builds on a GitHub-hosted Windows runner and uploads a 30-day artifact named `GriffinPowerMate-Windows-x64`. The artifact contains the NSIS installer, Cargo lockfile, installer hash, Cargo metadata, and native engine dependency report.

The workflow currently **uploads a build artifact; it does not publish a GitHub Release or sign the installer**. Before using it for a public release, commit the reviewed `Cargo.lock`, ensure the driver helper's pinned Zadig hash matches the build download script, and keep the CI checks aligned with `scripts/build-windows.ps1` so the local and CI release paths cannot drift.

## Validation status

The following have been confirmed during local Windows development:

- MSVC compilation of the native C++ engine.
- C++ gesture regression target: 1/1 CTest target passed (9 gesture regression cases).
- Rust/Tauri desktop host starts after the Shell plugin configuration was corrected.
- The native engine can discover and connect to a physical Griffin PowerMate through WinUSB and return its configuration over IPC.
- The GUI-to-engine event/status path was corrected and the UI and device were subsequently tested together.

The following still require dedicated release validation:

- Complete regression of all eight gestures and all action types.
- Every LED mode and brightness/timing combination.
- Device unplug/replug and USB transfer failure recovery.
- Windows sign-in, tray-only startup, sleep/resume, and shutdown/logoff.
- Clean Windows 10/11 installation tests, including a machine without WebView2.
- Final installer dependency review and a code-signing process.
- Review and disposition of the dependency advisories reported by the most recent local `cargo audit` run.

The project should be treated as a tested development build, not a fully certified or signed production release, until these gates are complete.

## Security notes

- The engine accepts commands from its parent process over inherited standard input; it does not expose a network listener.
- The front end is granted scoped sidecar permissions rather than unrestricted shell execution.
- Driver replacement is an explicit user action in Zadig; the application does not silently change USB drivers.
- Do not commit GitHub personal access tokens, signing keys, or other credentials.
- Review `SECURITY.md` and `docs/THIRD_PARTY_NOTICES.md` before redistributing binaries.

## Third-party components

- [Tauri](https://tauri.app/) and its Rust crates: desktop host, window, tray, and sidecar process integration.
- [nlohmann/json](https://github.com/nlohmann/json): JSON parsing in the C++ engine.
- [Zadig / libwdi](https://github.com/pbatard/libwdi): user-guided WinUSB driver setup.
- Microsoft WebView2 Runtime: front-end rendering.

See [`docs/THIRD_PARTY_NOTICES.md`](docs/THIRD_PARTY_NOTICES.md) for upstream sources and license notices.

## License

The project is distributed under the BSD 3-Clause License. See [`LICENSE`](LICENSE). Third-party components retain their respective licenses and notices.
