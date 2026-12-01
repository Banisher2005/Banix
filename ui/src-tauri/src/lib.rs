pub mod hotkeys;
pub mod logger;
pub mod pipe_client;
pub mod shm;

use serde_json::Value;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::Duration;
use tauri::{Emitter, Manager, WindowEvent};

fn effective_shm_name() -> String {
    std::env::var("BANIX_SHM")
        .ok()
        .filter(|s| !s.trim().is_empty())
        .unwrap_or_else(|| shm::BANIX_SHM_DEFAULT_NAME.to_string())
}

pub fn resolve_banixd_path() -> Option<PathBuf> {
    if let Ok(explicit) = std::env::var("BANIXD_PATH") {
        let p = PathBuf::from(explicit.trim());
        if p.is_file() {
            return Some(p);
        }
    }
    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            let sibling = dir.join("banixd.exe");
            if sibling.is_file() {
                return Some(sibling);
            }
            // Dev fallback when launching ui/src-tauri/target/{debug,release}/banix-ui.exe
            let mut ancestor = Some(dir);
            for _ in 0..5 {
                if let Some(a) = ancestor {
                    for cand in [
                        a.join("build").join("release").join("daemon").join("banixd.exe"),
                        a.join("build").join("debug").join("daemon").join("banixd.exe"),
                    ] {
                        if cand.is_file() {
                            return Some(cand);
                        }
                    }
                    ancestor = a.parent();
                }
            }
        }
    }
    None
}

pub fn ensure_banixd_running_impl() -> Value {
    let pipe = pipe_client::effective_pipe_name();
    if pipe_client::probe_daemon(&pipe) {
        return serde_json::json!({ "ok": true, "already_running": true });
    }

    let Some(daemon_exe) = resolve_banixd_path() else {
        logger::log_line("ERROR", "daemon", "banixd.exe not found beside banix-ui.exe");
        return serde_json::json!({
            "ok": false,
            "error": "banixd_binary_not_found"
        });
    };

    let shm = effective_shm_name();
    let mut cmd = std::process::Command::new(&daemon_exe);
    cmd.args(["--pipe", &pipe, "--shm", &shm]);
    if let Ok(preset_dir) = std::env::var("BANIX_PRESET_DIR") {
        if !preset_dir.trim().is_empty() {
            cmd.args(["--preset-dir", preset_dir.trim()]);
        }
    }
    if std::env::var("BANIX_DAEMON_HEADLESS").ok().as_deref() == Some("1") {
        cmd.arg("--headless");
    }
    if std::env::var("BANIX_DAEMON_SYNTHETIC").ok().as_deref() == Some("1") {
        cmd.arg("--synthetic");
    }
    if std::env::var("BANIX_DAEMON_NO_AUTO_DEVICES").ok().as_deref() == Some("1") {
        cmd.arg("--no-auto-devices");
    }

    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        const CREATE_NO_WINDOW: u32 = 0x0800_0000;
        const DETACHED_PROCESS: u32 = 0x0000_0008;
        cmd.creation_flags(CREATE_NO_WINDOW | DETACHED_PROCESS);
    }

    logger::log_line(
        "INFO",
        "daemon",
        &format!("auto-launching {}", daemon_exe.display()),
    );
    if let Err(e) = cmd.spawn() {
        logger::log_line("ERROR", "daemon", &format!("failed spawning banixd.exe: {e}"));
        return serde_json::json!({
            "ok": false,
            "error": format!("spawn_failed: {e}")
        });
    }

    for _ in 0..50 {
        if pipe_client::probe_daemon(&pipe) {
            logger::log_line("INFO", "daemon", "banixd pipe ready after auto-launch");
            return serde_json::json!({ "ok": true, "started": true });
        }
        std::thread::sleep(Duration::from_millis(100));
    }

    logger::log_line("WARN", "daemon", "banixd spawned but pipe did not become ready within 5s");
    serde_json::json!({
        "ok": false,
        "error": "banixd_start_timeout"
    })
}

#[tauri::command]
fn start_engine() -> Value {
    ensure_banixd_running_impl()
}

#[tauri::command]
fn ipc_command(payload: Value) -> Value {
    let cmd = payload
        .get("cmd")
        .and_then(|v| v.as_str())
        .unwrap_or("unknown");
    let pipe = pipe_client::effective_pipe_name();
    let resp = pipe_client::send_pipe_request(&pipe, &payload);
    if !resp.get("ok").and_then(|v| v.as_bool()).unwrap_or(false) {
        let err = resp
            .get("error")
            .and_then(|v| v.as_str())
            .unwrap_or("unknown");
        logger::log_line("WARN", "ipc", &format!("cmd={cmd} failed error={err}"));
    }
    resp
}

#[tauri::command]
fn get_meters_snapshot() -> shm::MetersEventPayload {
    shm::read_shm_snapshot(&effective_shm_name())
}

#[tauri::command]
fn register_hotkey(binding: hotkeys::HotkeyBinding) -> Result<(), String> {
    hotkeys::register_system_hotkey(&binding)
}

#[tauri::command]
fn open_mic_privacy() -> Result<(), String> {
    #[cfg(windows)]
    {
        std::process::Command::new("cmd")
            .args(["/C", "start", "", "ms-settings:privacy-microphone"])
            .spawn()
            .map_err(|e| e.to_string())?;
    }
    Ok(())
}

pub fn run() {
    logger::log_line("INFO", "app", "banix-ui starting");
    let stop_flag = Arc::new(AtomicBool::new(false));
    let stop_for_setup = Arc::clone(&stop_flag);
    let stop_for_events = Arc::clone(&stop_flag);

    tauri::Builder::default()
        .invoke_handler(tauri::generate_handler![
            ipc_command,
            get_meters_snapshot,
            register_hotkey,
            open_mic_privacy,
            start_engine
        ])
        .setup(move |app| {
            let start_handle = app.handle().clone();
            std::thread::spawn(move || {
                let res = ensure_banixd_running_impl();
                let _ = start_handle.emit("banix://engine-ready", res);
            });

            let handle = app.handle().clone();
            let flag = Arc::clone(&stop_for_setup);
            let shm_name = effective_shm_name();
            std::thread::spawn(move || {
                while !flag.load(Ordering::Acquire) {
                    let snap = shm::read_shm_snapshot(&shm_name);
                    let _ = handle.emit("banix://meters", snap);
                    std::thread::sleep(Duration::from_millis(33)); // ~30 Hz UI update (ADR-8)
                }
            });
            Ok(())
        })
        .on_window_event(move |window, event| {
            // Strict ADR-7 lifecycle: UI process fully exits on window close; banixd stays alive.
            if matches!(event, WindowEvent::CloseRequested { .. } | WindowEvent::Destroyed) {
                logger::log_line("INFO", "app", "banix-ui window closing; exiting UI cleanly");
                stop_for_events.store(true, Ordering::Release);
                window.app_handle().exit(0);
            }
        })
        .run(tauri::generate_context!())
        .expect("error while running banix-ui");
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn resolve_banixd_honors_explicit_existing_env_path() {
        let exe = std::env::current_exe().unwrap();
        std::env::set_var("BANIXD_PATH", exe.to_string_lossy().to_string());
        let resolved = resolve_banixd_path();
        std::env::remove_var("BANIXD_PATH");
        assert_eq!(resolved.as_deref(), Some(exe.as_path()));
    }
}
