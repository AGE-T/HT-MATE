# Build status — 2026-11-28

## Source scaffold

The Tauri 2 + C++ architecture is staged in this directory. The previous Java and Python implementations are not runtime dependencies.

## Verified here

- CMake 3.31.6 configured the portable C++20 core.
- GCC 14.2 compiled `powermate_core` and `gesture_tests`.
- CTest: 1/1 test target passed; the executable reports 9 gesture regression cases.
- The JavaScript frontend passes `node --check`.
- Tauri configuration, capability JSON and project metadata pass JSON parsing.

## Not verified here

- This environment does not have MSVC, the Windows SDK, Rust/Cargo or PowerShell.
- Windows-only WinUSB/WASAPI code has not been compiled here.
- Tauri Rust host and NSIS installer have not been built here.
- No physical PowerMate was available for the native engine unplug/replug validation.

## Latest source review

- Tauri bundle resources now map from the repository-level `resources/` folder to the installed `$RESOURCE/resources/` path expected by the driver setup command.
- The main window is created hidden and shown only for interactive launches; Windows autostart uses `--background` without a visible startup flash.
- Release scripts now require a pinned version of `cargo-audit` and `cargo-deny`, and the Windows build performs a `dumpbin /dependents` check against unexpected third-party engine runtimes.

## WinUSB review note

The WinUSB implementation uses the device-specific `DeviceInterfaceGUIDs` registered by Zadig/libwdi, not the generic USB device-interface GUID. It opens the file with `FILE_FLAG_OVERLAPPED` as required by `WinUsb_Initialize`, and waits for or cancels each overlapped transfer before releasing its storage. This is an important source-level correction, but it still requires Windows/MSVC and hardware validation.

## Credential / remote-build note

The supplied GitHub credential was not copied into the project, source archive, command logs or build scripts. The current execution environment could not resolve `api.github.com`, so a remote GitHub build or push could not be performed here. A Windows GitHub Actions workflow is included for a repository the user selects and authorizes.

See `TEST_RESULTS.md` for the current pass/fail matrix and the Windows-only validation gates.
