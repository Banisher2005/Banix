pub mod hotkeys;
pub mod logger;
pub mod pipe_client;
pub mod shm;

use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::Duration;
use tauri::{Emitter, Manager, PhysicalPosition, PhysicalSize, WindowEvent};

#[derive(Debug, Clone, Serialize, Deserialize)]
struct SavedWindowGeometry {
    width: u32,
    height: u32,
    x: i32,
    y: i32,
}

fn banix_local_data_dir() -> PathBuf {
    if let Ok(local) = std::env::var("LOCALAPPDATA") {
        if !local.trim().is_empty() {
            return PathBuf::from(local).join("Banix");
        }
    }
    std::env::temp_dir().join("Banix")
}

fn window_state_path() -> PathBuf {
    banix_local_data_dir().join("window-state.json")
}

fn load_window_geometry() -> Option<SavedWindowGeometry> {
    let raw = std::fs::read_to_string(window_state_path()).ok()?;
    let g: SavedWindowGeometry = serde_json::from_str(&raw).ok()?;
    if g.width < 960 || g.height < 640 || g.width > 8192 || g.height > 8192 {
        return None;
    }
    Some(g)
}

fn save_window_geometry(window: &tauri::Window) {
    if let (Ok(size), Ok(pos)) = (window.outer_size(), window.outer_position()) {
        if size.width < 960 || size.height < 640 {
            return;
        }
        let geom = SavedWindowGeometry {
            width: size.width,
            height: size.height,
            x: pos.x,
            y: pos.y,
        };
        let path = window_state_path();
        if let Some(parent) = path.parent() {
            let _ = std::fs::create_dir_all(parent);
        }
        if let Ok(json) = serde_json::to_string_pretty(&geom) {
            let _ = std::fs::write(path, json);
        }
    }
}

fn resolve_sibling_exe(name: &str) -> Option<PathBuf> {
    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            let sibling = dir.join(name);
            if sibling.is_file() {
                return Some(sibling);
            }
            let mut ancestor = Some(dir);
            for _ in 0..5 {
                if let Some(a) = ancestor {
                    for sub in ["daemon", "cli"] {
                        for profile in ["release", "debug"] {
                            let cand = a.join("build").join(profile).join(sub).join(name);
                            if cand.is_file() {
                                return Some(cand);
                            }
                        }
                    }
                    ancestor = a.parent();
                }
            }
        }
    }
    None
}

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

#[tauri::command]
fn open_external_url(url: String) -> Result<(), String> {
    let allowed = [
        "https://vb-audio.com/Cable/",
        "https://github.com/Banisher2005/Banix",
    ];
    if !allowed.iter().any(|prefix| url.starts_with(prefix)) {
        return Err("disallowed_url".to_string());
    }
    #[cfg(windows)]
    {
        std::process::Command::new("cmd")
            .args(["/C", "start", "", &url])
            .spawn()
            .map_err(|e| e.to_string())?;
    }
    Ok(())
}

#[tauri::command]
fn open_logs_folder() -> Result<(), String> {
    let dir = banix_local_data_dir().join("logs");
    let _ = std::fs::create_dir_all(&dir);
    #[cfg(windows)]
    {
        std::process::Command::new("explorer.exe")
            .arg(&dir)
            .spawn()
            .map_err(|e| e.to_string())?;
    }
    Ok(())
}

#[tauri::command]
fn get_diagnostics() -> String {
    let pipe = pipe_client::effective_pipe_name();
    let shm = effective_shm_name();
    let state = pipe_client::send_pipe_request(
        &pipe,
        &serde_json::json!({ "v": 1, "id": "diag", "cmd": "GetState" }),
    );
    let meters = shm::read_shm_snapshot(&shm);
    let mut doctor_out = String::new();
    if let Some(ctl) = resolve_sibling_exe("banixctl.exe") {
        let mut cmd = std::process::Command::new(ctl);
        cmd.args(["doctor", "--json"]);
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            cmd.creation_flags(0x0800_0000);
        }
        if let Ok(out) = cmd.output() {
            doctor_out = String::from_utf8_lossy(&out.stdout).trim().to_string();
        }
    }
    serde_json::to_string_pretty(&serde_json::json!({
        "generated_at_unix_ms": std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .map(|d| d.as_millis() as u64)
            .unwrap_or(0),
        "pipe": pipe,
        "shm": shm,
        "daemon_state": state,
        "meters": meters,
        "doctor": serde_json::from_str::<Value>(&doctor_out).unwrap_or(Value::String(doctor_out)),
    }))
    .unwrap_or_else(|_| "{}".to_string())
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
            open_external_url,
            open_logs_folder,
            get_diagnostics,
            start_engine
        ])
        .setup(move |app| {
            if let Some(win) = app.get_webview_window("main") {
                if let Some(geom) = load_window_geometry() {
                    let _ = win.set_size(PhysicalSize::new(geom.width, geom.height));
                    if let Ok(monitors) = win.available_monitors() {
                        let on_screen = monitors.iter().any(|m| {
                            let mp = m.position();
                            let ms = m.size();
                            geom.x >= mp.x - 100
                                && geom.y >= mp.y - 50
                                && geom.x < mp.x + ms.width as i32 - 80
                                && geom.y < mp.y + ms.height as i32 - 80
                        });
                        if on_screen {
                            let _ = win.set_position(PhysicalPosition::new(geom.x, geom.y));
                        }
                    }
                }
            }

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
            if matches!(event, WindowEvent::Moved(_) | WindowEvent::Resized(_)) {
                save_window_geometry(window);
            }
            // Strict ADR-7 lifecycle: UI process fully exits on window close; banixd stays alive.
            if matches!(event, WindowEvent::CloseRequested { .. } | WindowEvent::Destroyed) {
                save_window_geometry(window);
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
