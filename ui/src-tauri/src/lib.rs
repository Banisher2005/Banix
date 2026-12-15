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
    #[serde(default)]
    maximized: bool,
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
    if g.width < 900 || g.height < 600 || g.width > 8192 || g.height > 8192 {
        return None;
    }
    Some(g)
}

fn write_window_geometry(geom: &SavedWindowGeometry) {
    let path = window_state_path();
    if let Some(parent) = path.parent() {
        let _ = std::fs::create_dir_all(parent);
    }
    if let Ok(json) = serde_json::to_string_pretty(geom) {
        let _ = std::fs::write(path, json);
    }
}

fn save_window_geometry(window: &tauri::Window) {
    if window.is_minimized().unwrap_or(false) || window.is_fullscreen().unwrap_or(false) {
        return;
    }
    if window.is_maximized().unwrap_or(false) {
        let mut geom = load_window_geometry().unwrap_or(SavedWindowGeometry {
            width: 1180,
            height: 760,
            x: 100,
            y: 100,
            maximized: true,
        });
        geom.maximized = true;
        write_window_geometry(&geom);
        return;
    }
    if let (Ok(size), Ok(pos)) = (window.inner_size(), window.outer_position()) {
        if size.width < 900 || size.height < 600 {
            return;
        }
        let mut width = size.width;
        let mut height = size.height;
        let mut x = pos.x;
        let mut y = pos.y;
        if let Ok(Some(monitor)) = window.current_monitor() {
            let mp = monitor.position();
            let ms = monitor.size();
            width = width.min(ms.width).max(900);
            height = height.min(ms.height).max(600);
            let max_x = (mp.x + ms.width as i32 - 80).max(mp.x);
            let max_y = (mp.y + ms.height as i32 - 80).max(mp.y);
            x = x.clamp(mp.x - 100, max_x);
            y = y.clamp(mp.y - 50, max_y);
        }
        let geom = SavedWindowGeometry {
            width,
            height,
            x,
            y,
            maximized: false,
        };
        write_window_geometry(&geom);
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
fn register_hotkey(
    binding: hotkeys::HotkeyBinding,
    mgr: tauri::State<'_, Arc<hotkeys::HotkeyManager>>,
) -> Result<(), String> {
    mgr.register(binding)
}

#[tauri::command]
fn unregister_hotkey(
    id: String,
    mgr: tauri::State<'_, Arc<hotkeys::HotkeyManager>>,
) -> Result<(), String> {
    mgr.unregister(&id)
}

#[tauri::command]
fn list_hotkeys(mgr: tauri::State<'_, Arc<hotkeys::HotkeyManager>>) -> Vec<hotkeys::HotkeyBinding> {
    mgr.list()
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
fn open_sound_settings() -> Result<(), String> {
    #[cfg(windows)]
    {
        std::process::Command::new("cmd")
            .args(["/C", "start", "", "ms-settings:sound"])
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

fn get_diagnostics_inner() -> String {
    logger::log_line("INFO", "diag", "get_diagnostics step 1: pipe GetState");
    let pipe = pipe_client::effective_pipe_name();
    let shm = effective_shm_name();
    let state = pipe_client::send_pipe_request(
        &pipe,
        &serde_json::json!({ "v": 1, "id": "diag", "cmd": "GetState" }),
    );
    let meters = shm::read_shm_snapshot(&shm);
    logger::log_line("INFO", "diag", "get_diagnostics step 2: spawning banixctl doctor");
    let mut doctor_out = String::new();
    if let Some(ctl) = resolve_sibling_exe("banixctl.exe") {
        static DOC_SEQ: std::sync::atomic::AtomicU64 = std::sync::atomic::AtomicU64::new(1);
        let seq = DOC_SEQ.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
        let logs_dir = banix_local_data_dir().join("logs");
        let _ = std::fs::create_dir_all(&logs_dir);
        let tmp_out = logs_dir.join(format!("doctor-{}-{seq}.tmp", std::process::id()));
        if let Ok(file) = std::fs::File::create(&tmp_out) {
            let mut cmd = std::process::Command::new(ctl);
            cmd.args(["doctor", "--json"]);
            cmd.stdin(std::process::Stdio::null());
            cmd.stdout(std::process::Stdio::from(file));
            cmd.stderr(std::process::Stdio::null());
            #[cfg(windows)]
            {
                use std::os::windows::process::CommandExt;
                cmd.creation_flags(0x0800_0000);
            }
            if let Ok(mut child) = cmd.spawn() {
                for _ in 0..50 {
                    if let Ok(Some(_)) = child.try_wait() {
                        break;
                    }
                    std::thread::sleep(Duration::from_millis(80));
                }
                if let Ok(None) = child.try_wait() {
                    logger::log_line("WARN", "diag", "banixctl doctor timed out after 4s; killing");
                    let _ = child.kill();
                    let _ = child.wait();
                }
                doctor_out = std::fs::read_to_string(&tmp_out).unwrap_or_default().trim().to_string();
            }
            let _ = std::fs::remove_file(&tmp_out);
        }
    }
    logger::log_line("INFO", "diag", "get_diagnostics step 3: serializing");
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

#[tauri::command]
fn get_diagnostics() -> String {
    let out = get_diagnostics_inner();
    logger::log_line("INFO", "diag", &format!("get_diagnostics resolving len={}", out.len()));
    out
}

fn crc32_ieee(data: &[u8]) -> u32 {
    let mut crc = 0xFFFF_FFFFu32;
    for &b in data {
        crc ^= u32::from(b);
        for _ in 0..8 {
            let mask = (crc & 1).wrapping_neg();
            crc = (crc >> 1) ^ (0xEDB8_8320u32 & mask);
        }
    }
    !crc
}

pub fn write_store_zip(dest: &std::path::Path, entries: &[(&str, &[u8])]) -> Result<(), String> {
    if let Some(parent) = dest.parent() {
        std::fs::create_dir_all(parent).map_err(|e| e.to_string())?;
    }
    let mut buf = Vec::new();
    let mut central = Vec::new();
    for &(name, data) in entries {
        let name_bytes = name.as_bytes();
        let crc = crc32_ieee(data);
        let size = data.len() as u32;
        let offset = buf.len() as u32;

        // Local file header (Store method = 0)
        buf.extend_from_slice(&0x0403_4B50u32.to_le_bytes());
        buf.extend_from_slice(&20u16.to_le_bytes());
        buf.extend_from_slice(&0u16.to_le_bytes());
        buf.extend_from_slice(&0u16.to_le_bytes());
        buf.extend_from_slice(&0u16.to_le_bytes());
        buf.extend_from_slice(&0u16.to_le_bytes());
        buf.extend_from_slice(&crc.to_le_bytes());
        buf.extend_from_slice(&size.to_le_bytes());
        buf.extend_from_slice(&size.to_le_bytes());
        buf.extend_from_slice(&(name_bytes.len() as u16).to_le_bytes());
        buf.extend_from_slice(&0u16.to_le_bytes());
        buf.extend_from_slice(name_bytes);
        buf.extend_from_slice(data);

        // Central directory header
        central.extend_from_slice(&0x0201_4B50u32.to_le_bytes());
        central.extend_from_slice(&20u16.to_le_bytes());
        central.extend_from_slice(&20u16.to_le_bytes());
        central.extend_from_slice(&0u16.to_le_bytes());
        central.extend_from_slice(&0u16.to_le_bytes());
        central.extend_from_slice(&0u16.to_le_bytes());
        central.extend_from_slice(&0u16.to_le_bytes());
        central.extend_from_slice(&crc.to_le_bytes());
        central.extend_from_slice(&size.to_le_bytes());
        central.extend_from_slice(&size.to_le_bytes());
        central.extend_from_slice(&(name_bytes.len() as u16).to_le_bytes());
        central.extend_from_slice(&0u16.to_le_bytes());
        central.extend_from_slice(&0u16.to_le_bytes());
        central.extend_from_slice(&0u16.to_le_bytes());
        central.extend_from_slice(&0u16.to_le_bytes());
        central.extend_from_slice(&0u32.to_le_bytes());
        central.extend_from_slice(&offset.to_le_bytes());
        central.extend_from_slice(name_bytes);
    }

    let cd_offset = buf.len() as u32;
    let cd_size = central.len() as u32;
    let count = entries.len() as u16;
    buf.extend_from_slice(&central);

    // End of central directory record
    buf.extend_from_slice(&0x0605_4B50u32.to_le_bytes());
    buf.extend_from_slice(&0u16.to_le_bytes());
    buf.extend_from_slice(&0u16.to_le_bytes());
    buf.extend_from_slice(&count.to_le_bytes());
    buf.extend_from_slice(&count.to_le_bytes());
    buf.extend_from_slice(&cd_size.to_le_bytes());
    buf.extend_from_slice(&cd_offset.to_le_bytes());
    buf.extend_from_slice(&0u16.to_le_bytes());

    std::fs::write(dest, &buf).map_err(|e| e.to_string())
}

fn redact_pii(text: &str) -> String {
    let mut out = text.to_string();
    for var in ["USERNAME", "USER", "USERPROFILE"] {
        if let Ok(val) = std::env::var(var) {
            let trimmed = val.trim();
            if trimmed.len() >= 2 {
                out = out.replace(trimmed, if var == "USERPROFILE" { "%USERPROFILE%" } else { "%USER%" });
            }
        }
    }
    out
}

fn read_tail_redacted(path: &std::path::Path, max_bytes: usize) -> Vec<u8> {
    let Ok(raw) = std::fs::read(path) else {
        return Vec::new();
    };
    let slice = if raw.len() > max_bytes {
        &raw[raw.len() - max_bytes..]
    } else {
        &raw[..]
    };
    redact_pii(&String::from_utf8_lossy(slice)).into_bytes()
}

pub fn export_problem_report_to(reports_dir: &std::path::Path) -> Result<String, String> {
    logger::log_line("INFO", "diag", "export_problem_report starting");
    let ts = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0);
    let zip_path = reports_dir.join(format!("Banix-Problem-Report-{ts}.zip"));
    let diag_bytes = redact_pii(&get_diagnostics_inner()).into_bytes();
    let logs_dir = banix_local_data_dir().join("logs");
    let d_log = read_tail_redacted(&logs_dir.join("banixd.log"), 512 * 1024);
    let ui_log = read_tail_redacted(&logs_dir.join("banix-ui.log"), 256 * 1024);
    let ctl_log = read_tail_redacted(&logs_dir.join("banixctl.log"), 128 * 1024);
    let wd_log = read_tail_redacted(&logs_dir.join("banix-watchdog.log"), 128 * 1024);

    let mut entries: Vec<(&str, &[u8])> = vec![("diagnostics.json", &diag_bytes)];
    if !d_log.is_empty() { entries.push(("logs/banixd.log", &d_log)); }
    if !ui_log.is_empty() { entries.push(("logs/banix-ui.log", &ui_log)); }
    if !ctl_log.is_empty() { entries.push(("logs/banixctl.log", &ctl_log)); }
    if !wd_log.is_empty() { entries.push(("logs/banix-watchdog.log", &wd_log)); }

    write_store_zip(&zip_path, &entries)?;
    logger::log_line("INFO", "diag", &format!("export_problem_report saved {}", zip_path.display()));
    Ok(zip_path.to_string_lossy().to_string())
}

#[tauri::command]
fn export_problem_report() -> Result<String, String> {
    let reports_dir = banix_local_data_dir().join("reports");
    let path = export_problem_report_to(&reports_dir)?;
    #[cfg(windows)]
    if std::env::var("BANIX_NO_EXPLORER").ok().as_deref() != Some("1") {
        let _ = std::process::Command::new("explorer.exe")
            .args(["/select,", &path])
            .spawn();
    }
    logger::log_line("INFO", "diag", &format!("export_problem_report resolving path={path}"));
    Ok(path)
}

fn keep_running_flag_path() -> PathBuf {
    banix_local_data_dir().join("keep-running.flag")
}

fn is_keep_running_enabled() -> bool {
    std::fs::read_to_string(keep_running_flag_path())
        .map(|s| s.trim() == "1")
        .unwrap_or(false)
}

#[tauri::command]
fn get_keep_running() -> bool {
    is_keep_running_enabled()
}

#[tauri::command]
fn set_keep_running(enabled: bool) -> Result<(), String> {
    let path = keep_running_flag_path();
    if let Some(parent) = path.parent() {
        let _ = std::fs::create_dir_all(parent);
    }
    std::fs::write(path, if enabled { "1" } else { "0" }).map_err(|e| e.to_string())
}

#[tauri::command]
fn toggle_fullscreen(window: tauri::WebviewWindow) -> Result<bool, String> {
    let cur = window.is_fullscreen().map_err(|e| e.to_string())?;
    let next = !cur;
    window.set_fullscreen(next).map_err(|e| e.to_string())?;
    Ok(next)
}

#[tauri::command]
fn is_fullscreen(window: tauri::WebviewWindow) -> Result<bool, String> {
    window.is_fullscreen().map_err(|e| e.to_string())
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
            unregister_hotkey,
            list_hotkeys,
            open_mic_privacy,
            open_sound_settings,
            open_external_url,
            open_logs_folder,
            get_diagnostics,
            export_problem_report,
            start_engine,
            get_keep_running,
            set_keep_running,
            toggle_fullscreen,
            is_fullscreen
        ])
        .setup(move |app| {
            let hotkey_emit_handle = app.handle().clone();
            let hotkey_mgr = Arc::new(hotkeys::HotkeyManager::new(Some(Arc::new(move |ev| {
                let _ = hotkey_emit_handle.emit("banix://hotkey-triggered", ev);
            }))));
            app.manage(hotkey_mgr);
            if let Some(win) = app.get_webview_window("main") {
                if let Some(geom) = load_window_geometry() {
                    let mut restore_w = geom.width;
                    let mut restore_h = geom.height;
                    let mut on_screen = false;
                    if let Ok(monitors) = win.available_monitors() {
                        if let Some(mon) = monitors.iter().find(|m| {
                            let mp = m.position();
                            let ms = m.size();
                            geom.x >= mp.x - 100
                                && geom.y >= mp.y - 50
                                && geom.x < mp.x + ms.width as i32 - 80
                                && geom.y < mp.y + ms.height as i32 - 80
                        }) {
                            let ms = mon.size();
                            restore_w = restore_w.min(ms.width).max(900);
                            restore_h = restore_h.min(ms.height).max(600);
                            on_screen = true;
                        }
                    }
                    let _ = win.set_size(PhysicalSize::new(restore_w, restore_h));
                    if on_screen {
                        let _ = win.set_position(PhysicalPosition::new(geom.x, geom.y));
                    }
                    if geom.maximized {
                        let _ = win.maximize();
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
            if matches!(event, WindowEvent::CloseRequested { .. }) {
                save_window_geometry(window);
                logger::log_line("INFO", "app", "banix-ui clean close requested");
                stop_for_events.store(true, Ordering::Release);
                if let Some(hk) = window.app_handle().try_state::<Arc<hotkeys::HotkeyManager>>() {
                    hk.shutdown();
                }
                if !is_keep_running_enabled() {
                    let pipe = pipe_client::effective_pipe_name();
                    if pipe_client::probe_daemon(&pipe) {
                        let _ = pipe_client::send_pipe_request(
                            &pipe,
                            &serde_json::json!({ "v": 1, "id": "exit-btn", "cmd": "BackToNormal" }),
                        );
                        let _ = pipe_client::send_pipe_request(
                            &pipe,
                            &serde_json::json!({ "v": 1, "id": "exit-shut", "cmd": "Shutdown" }),
                        );
                    }
                }
                window.app_handle().exit(0);
            } else if matches!(event, WindowEvent::Destroyed) {
                stop_for_events.store(true, Ordering::Release);
                if let Some(hk) = window.app_handle().try_state::<Arc<hotkeys::HotkeyManager>>() {
                    hk.shutdown();
                }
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

    #[test]
    fn write_store_zip_produces_valid_archive_header_and_eocd() {
        let dir = std::env::temp_dir().join("banix_zip_unit_test");
        let _ = std::fs::remove_dir_all(&dir);
        let zip_path = dir.join("report.zip");
        write_store_zip(
            &zip_path,
            &[("diagnostics.json", br#"{"ok":true}"#), ("logs/a.log", b"hello")],
        )
        .unwrap();
        let bytes = std::fs::read(&zip_path).unwrap();
        assert_eq!(&bytes[0..4], b"PK\x03\x04");
        assert!(bytes.windows(4).any(|w| w == b"PK\x05\x06"));
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn saved_window_geometry_defaults_maximized_false_and_roundtrips() {
        let legacy: SavedWindowGeometry =
            serde_json::from_str(r#"{"width":1180,"height":760,"x":40,"y":50}"#).unwrap();
        assert!(!legacy.maximized);
        assert_eq!(legacy.width, 1180);
        assert_eq!(legacy.height, 760);

        let maxed = SavedWindowGeometry {
            width: 1280,
            height: 800,
            x: 10,
            y: 20,
            maximized: true,
        };
        let encoded = serde_json::to_string(&maxed).unwrap();
        let decoded: SavedWindowGeometry = serde_json::from_str(&encoded).unwrap();
        assert!(decoded.maximized);
        assert_eq!(decoded.width, 1280);
        assert_eq!(decoded.height, 800);
    }
}
