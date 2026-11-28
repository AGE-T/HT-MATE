# Security policy and release gate

## Binary provenance

1. Do not copy DLLs from random download sites, old application folders or the previous Java/Python packages.
2. Prefer Windows APIs over third-party runtime libraries.
3. For every downloaded build dependency, record upstream URL, exact version, SHA-256 and licence.
4. For signed binaries, validate Authenticode signer and certificate chain. SHA-256 alone is integrity evidence, not publisher identity.
5. Never ship a private token, PAT, signing key or credential in source, installer, build logs or CI artifacts.
6. Do not include the user's GitHub token in a repository secret unless the user explicitly asks for a persistent remote automation and the minimum required scope is agreed.

## Native binary policy

- C++ engine is built x64 with `/MT` and `asInvoker` manifest.
- No libusb runtime, Qt runtime, Python runtime, Java runtime or VC redist is part of the package.
- WinUSB, SetupAPI, WASAPI, COM, Shell and User32 are Windows platform components.
- WebView2 is supplied/maintained by Microsoft. The installer uses the Microsoft bootstrapper, not an arbitrary downloaded DLL.
- The C++ engine has no network listener and accepts commands only from its parent process over inherited standard input.
- Tauri shell capability is limited to the packaged sidecar. Do not add general shell execution permissions to the frontend.
- JSON is parsed as data. Arbitrary shell `run` actions are intentionally excluded from the first native baseline.

## Release checks

- Commit and review `Cargo.lock`.
- Run `cargo audit` and `cargo deny` (advisories, licences, duplicate crates and source policy).
- Generate an SBOM for Rust and native build dependencies.
- Verify the nlohmann/json archive hash (CMake `URL_HASH`).
- Verify the bundled Zadig SHA-256, Authenticode chain, publisher and product version before packaging and again before launching.
- Inspect the final binaries with `dumpbin /dependents` and verify there are no unexpected non-system DLL dependencies.
- Verify the installer SHA-256 and code-sign it before public distribution.
- Run clean-VM tests: no device, driver unavailable, unplug/replug, Windows sign-in, sleep/resume, shutdown/logoff.

## Credential handling

GitHub personal access tokens must never be placed in this repository or an artifact. Keep them in a local secret store or environment variable for the exact operation. Revoke a token if it is accidentally committed, logged or exposed in a public artifact.
