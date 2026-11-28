#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use std::sync::{
    atomic::{AtomicBool, Ordering},
    Mutex,
};
use std::time::Duration;
use std::process::Command;
use serde_json::Value;
use tauri::{
    AppHandle, Emitter, Manager, Runtime,
    menu::{Menu, MenuItem},
    tray::TrayIconBuilder,
};
use tauri_plugin_autostart::ManagerExt as AutostartManagerExt;
use tauri_plugin_shell::{
    ShellExt,
    process::{CommandChild, CommandEvent},
};

#[derive(Default)]
struct EngineState {
    child: Mutex<Option<CommandChild>>,
    stopping: AtomicBool,
}

#[tauri::command]
fn engine_send(state: tauri::State<'_, EngineState>, message: String) -> Result<(), String> {
    let mut child = state.child.lock().map_err(|_| "Engine lock poisoned")?;
    let child = child.as_mut().ok_or_else(|| "Native engine is not running".to_string())?;
    let mut line = message;
    if !line.ends_with('\n') { line.push('\n'); }
    child.write(line.as_bytes()).map_err(|e| format!("Engine IPC write failed: {e}"))
}

#[tauri::command]
fn set_startup_enabled(app: AppHandle, enabled: bool) -> Result<(), String> {
    let manager = app.autolaunch();
    if enabled { manager.enable() } else { manager.disable() }
        .map_err(|e| format!("Could not update Windows startup setting: {e}"))
}

#[tauri::command]
fn is_startup_enabled(app: AppHandle) -> Result<bool, String> {
    app.autolaunch().is_enabled().map_err(|e| format!("Could not read Windows startup setting: {e}"))
}

#[tauri::command]
fn launch_driver_setup(app: AppHandle) -> Result<(), String> {
    let script = app.path().resource_dir()
        .map_err(|e| format!("Could not resolve application resources: {e}"))?
        .join("resources")
        .join("Install-WinUSB.ps1");
    if !script.is_file() {
        return Err("Bundled WinUSB setup helper is missing".to_string());
    }
    let windows = std::env::var_os("WINDIR").ok_or_else(|| "Windows folder is unavailable".to_string())?;
    let powershell = std::path::PathBuf::from(windows)
        .join("System32")
        .join("WindowsPowerShell")
        .join("v1.0")
        .join("powershell.exe");
    let mut command = Command::new(powershell);
    command.args(["-NoLogo", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File"])
        .arg(script);
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        command.creation_flags(0x08000000); // CREATE_NO_WINDOW
    }
    command.spawn().map_err(|e| format!("Could not start WinUSB setup helper: {e}"))?;
    Ok(())
}

fn emit_engine_line<R: Runtime>(app: &AppHandle<R>, line: &str) {
    let trimmed = line.trim();
    if trimmed.is_empty() { return; }
    match serde_json::from_str::<Value>(trimmed) {
        Ok(value) => { let _ = app.emit("engine-event", value); }
        Err(_) => { let _ = app.emit("engine-log", trimmed.to_string()); }
    }
}

fn append_engine_stdout<R: Runtime>(app: &AppHandle<R>, pending: &mut String, bytes: &[u8], flush: bool) {
    if !bytes.is_empty() {
        pending.push_str(&String::from_utf8_lossy(bytes));
    }
    while let Some(index) = pending.find('\n') {
        let mut line: String = pending.drain(..=index).collect();
        if line.ends_with('\n') { line.pop(); }
        if line.ends_with('\r') { line.pop(); }
        emit_engine_line(app, &line);
    }
    if pending.len() > 1024 * 1024 {
        pending.clear();
        let _ = app.emit("engine-log", "Native engine emitted an oversized IPC line".to_string());
    }
    if flush && !pending.is_empty() {
        emit_engine_line(app, pending);
        pending.clear();
    }
}

fn start_engine_supervisor<R: Runtime>(app: AppHandle<R>) {
    tauri::async_runtime::spawn(async move {
        loop {
            if app.state::<EngineState>().stopping.load(Ordering::SeqCst) { break; }

            let spawn_result = app.shell().sidecar("powermate-engine").and_then(|command| command.spawn());
            let (mut receiver, mut child) = match spawn_result {
                Ok(result) => result,
                Err(error) => {
                    let _ = app.emit("engine-event", serde_json::json!({
                        "type": "status", "state": "engine_start_failed", "message": error.to_string()
                    }));
                    tokio::time::sleep(Duration::from_secs(2)).await;
                    continue;
                }
            };

            // Ask for configuration immediately. The frontend also retries on startup,
            // but this removes the common host/UI initialization race.
            let _ = child.write(b"{\"type\":\"get_config\"}\n");
            if let Ok(mut slot) = app.state::<EngineState>().child.lock() {
                *slot = Some(child);
            }
            let _ = app.emit("engine-event", serde_json::json!({"type":"host","state":"engine_started"}));
            let mut stdout_pending = String::new();

            while let Some(event) = receiver.recv().await {
                match event {
                    CommandEvent::Stdout(bytes) => {
                        append_engine_stdout(&app, &mut stdout_pending, &bytes, false);
                    }
                    CommandEvent::Stderr(bytes) => {
                        let line = String::from_utf8_lossy(&bytes).trim().to_string();
                        if !line.is_empty() { let _ = app.emit("engine-log", line); }
                    }
                    CommandEvent::Error(error) => {
                        let _ = app.emit("engine-log", error);
                    }
                    CommandEvent::Terminated(payload) => {
                        append_engine_stdout(&app, &mut stdout_pending, &[], true);
                        let _ = app.emit("engine-event", serde_json::json!({
                            "type":"status", "state":"engine_stopped", "code":payload.code
                        }));
                        break;
                    }
                    _ => {}
                }
            }

            if let Ok(mut slot) = app.state::<EngineState>().child.lock() { *slot = None; }
            if app.state::<EngineState>().stopping.load(Ordering::SeqCst) { break; }
            tokio::time::sleep(Duration::from_secs(1)).await;
        }
    });
}

fn setup_tray<R: Runtime>(app: &tauri::App<R>) -> tauri::Result<()> {
    let open = MenuItem::with_id(app, "open", "Open settings", true, None::<&str>)?;
    let pause = MenuItem::with_id(app, "pause", "Pause / Resume", true, None::<&str>)?;
    let quit = MenuItem::with_id(app, "quit", "Quit", true, None::<&str>)?;
    let menu = Menu::with_items(app, &[&open, &pause, &quit])?;
    let icon = app.default_window_icon().cloned();

    let builder = TrayIconBuilder::new().menu(&menu).tooltip("Griffin PowerMate")
        .on_menu_event(|app, event| match event.id().as_ref() {
            "open" => {
                if let Some(window) = app.get_webview_window("main") {
                    let _ = window.show();
                    let _ = window.set_focus();
                }
            }
            "pause" => { let _ = app.emit("tray-action", "toggle-pause"); }
            "quit" => app.exit(0),
            _ => {}
        });
    if let Some(icon) = icon { builder.icon(icon).build(app)?; }
    else { builder.build(app)?; }
    Ok(())
}

fn main() {
    let app = tauri::Builder::default()
        .plugin(tauri_plugin_shell::init())
        .plugin(tauri_plugin_autostart::Builder::new()
            .app_name("GriffinPowerMate")
            .args(["--background"])
            .build())
        .manage(EngineState::default())
        .invoke_handler(tauri::generate_handler![engine_send, set_startup_enabled, is_startup_enabled, launch_driver_setup])
        .on_window_event(|window, event| {
            if let tauri::WindowEvent::CloseRequested { api, .. } = event {
                api.prevent_close();
                let _ = window.hide();
            }
        })
        .setup(|app| {
            setup_tray(app)?;
            start_engine_supervisor(app.handle().clone());
            if let Some(window) = app.get_webview_window("main") {
                if std::env::args().any(|arg| arg == "--background") {
                    let _ = window.hide();
                } else {
                    let _ = window.show();
                }
            }
            Ok(())
        })
        .build(tauri::generate_context!())
        .expect("failed to build Griffin PowerMate host");

    app.run(|handle, event| {
        if let tauri::RunEvent::Exit = event {
            if let Some(state) = handle.try_state::<EngineState>() {
                state.stopping.store(true, Ordering::SeqCst);
                if let Ok(mut child) = state.child.lock() {
                    if let Some(child) = child.take() { let _ = child.kill(); }
                }
            }
        }
    });
}
