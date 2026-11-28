# Third-party notices

## nlohmann/json 3.12.0

- Upstream: https://github.com/nlohmann/json
- Source release: https://github.com/nlohmann/json/releases/tag/v3.12.0
- License: MIT
- Build method: CMake FetchContent from the upstream release archive with a pinned SHA-256 digest. It is header-only and is not shipped as a runtime DLL.

## Tauri and Rust crates

Tauri and its Rust dependencies are resolved from crates.io using exact direct dependency pins. A reviewed `Cargo.lock`, `cargo audit`, `cargo deny` report and Cargo metadata inventory are mandatory before a public release. Each crate retains its upstream license; the dependency inventory is generated during the Windows release workflow.

## WebView2

The application uses the Microsoft WebView2 Evergreen Runtime supplied and serviced by Microsoft. The installer uses the WebView2 bootstrapper mode and does not redistribute copied WebView2 DLLs.

## Zadig 2.9.788

- Upstream project: https://github.com/pbatard/libwdi
- Official release asset: https://github.com/pbatard/libwdi/releases/download/v1.5.1/zadig-2.9.exe
- Official project site: https://zadig.akeo.ie/
- Product version: 2.9.788
- SHA-256: `4ecaa95df3da3621486a043ae8b3050b8bafe7c901402871e816229ef82039b` (pinned build input; Authenticode is also verified)
- Publisher signature expected: Akeo Consulting
- License: GNU GPL version 3 or later; libwdi components are LGPL version 3 or later. Copies of GPL-3.0 and LGPL-3.0 are bundled at `resources/third_party/GPL-3.0.txt` and `resources/third_party/LGPL-3.0.txt`.
- Corresponding source: https://github.com/pbatard/libwdi/archive/refs/tags/v1.5.1.zip

Zadig is bundled in the installer after the Windows build verifies the pinned SHA-256 digest, Authenticode chain, signer and product version. The runtime setup helper repeats those checks before launching it. Include the corresponding GPLv3+ notice and retain the upstream source link. The end user must explicitly select Griffin PowerMate `077D:0410` and WinUSB in Zadig; the application never silently replaces a device driver.
