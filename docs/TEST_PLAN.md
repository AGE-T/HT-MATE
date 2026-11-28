# Griffin PowerMate Native validation plan

## A. Portable core

| ID | Test | Expected result |
|---|---|---|
| CORE-001 | Clockwise rotation | `rotate_right`, positive amount |
| CORE-002 | Counter-clockwise rotation | `rotate_left`, positive amount |
| CORE-003 | Single press | One `press` after click window |
| CORE-004 | Double press | One `double_press` |
| CORE-005 | Triple press | One `triple_press` |
| CORE-006 | Long press | One `long_press`, no trailing click |
| CORE-007 | Press and rotate | Directional press-rotate, no click |
| CORE-008 | Disconnect reset | No delayed/ghost gesture after reset |
| CORE-009 | Rotation sensitivity | Fractional delta accumulation works |

Command: `ctest --test-dir build/portable --output-on-failure`.

## B. Windows native build

1. Build x64 Release using the Windows SDK and MSVC.
2. Confirm `/MT`, ASLR, DEP/NX, CFG and CET-compatible link flags.
3. Inspect `powermate-engine.exe` using `dumpbin /dependents`.
4. Fail the release if a non-system runtime DLL is unexpected.
5. Confirm no `libusb*.dll`, `MSVCR100.dll`, Python, Java or Qt dependency exists.

## C. USB driver and protocol

| ID | Scenario | Expected result |
|---|---|---|
| USB-001 | HID driver still installed | GUI opens; engine reports WinUSB driver required; no crash |
| USB-002 | Zadig WinUSB driver installed | Device-specific interface GUID is discovered |
| USB-003 | Read endpoint `0x81` | 6-byte reports decoded; signed rotation correct |
| USB-004 | LED endpoint `0x02` | Single-byte interrupt-OUT works |
| USB-005 | No input for timeout window | Remains connected; not treated as unplug |
| USB-006 | Unplug during idle | Handle closes; reconnect begins |
| USB-007 | Unplug during button press | Gesture state resets; no ghost click |
| USB-008 | Replug | Reconnects without restarting GUI |
| USB-009 | LED write failure | Handle closes; reconnect begins |
| USB-010 | Multiple reconnect cycles | No leaked handles or duplicate worker threads |

## D. Audio and actions

- Volume up/down at minimum and maximum boundaries.
- Mute toggle and microphone mute toggle.
- Media keys, scroll, shortcut and macro.
- Launch local executable, document and URL.
- Foreground process changes and profile inheritance.
- App-specific `none` override explicitly disables an inherited binding.
- Elevated foreground window behavior is documented; SendInput cannot bypass Windows UIPI.

## E. Startup, lifecycle and failure recovery

| ID | Scenario | Expected result |
|---|---|---|
| START-001 | PowerMate present at sign-in | App starts hidden to tray and connects |
| START-002 | PowerMate absent at sign-in | App remains in tray and keeps retrying |
| START-003 | Driver not ready at sign-in | GUI remains available; reconnect retries |
| START-004 | Engine process terminates | Tauri host restarts sidecar |
| START-005 | USB disconnected during app use | GUI remains usable; engine reconnects |
| START-006 | Close settings window | Window hides to tray; engine remains running |
| START-007 | Tray Quit | Host and engine terminate cleanly |
| START-008 | Working directory is `System32` | Config/log path remains under user AppData |
| START-009 | User profile path contains spaces/non-ASCII | Startup and config work |
| START-010 | Sleep/resume | Device state recovers or reports a clear reconnect status |

## F. Security and packaging

- Driver helper accepts only the pinned official Zadig binary with expected SHA-256, Authenticode trust and publisher/product version.
- No credential, PAT, signing key or local secret is present in source or artifacts.
- The Tauri frontend has no arbitrary shell or broad filesystem permission.
- The C++ engine accepts only bounded newline-delimited JSON from its parent process.
- Config size, action names, values and profile names are validated.
- Installer SHA-256 is generated and recorded.
- Rust `Cargo.lock`, `cargo audit`, `cargo deny`, SBOM and license review are archived with the release.
- Test the installer on a clean Windows 10/11 x64 VM with no Python, Java or Qt installed.
