pub mod hotkeys;
pub mod logger;
pub mod pipe_client;
pub mod shm;

use serde_json::Value;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::Duration;
use tauri::{Emitter, Manager, WindowEvent};

#[tauri::command]
fn ipc_command(payload: Value) -> Value {
    let cmd = payload
        .get("cmd")
        .and_then(|v| v.as_str())
        .unwrap_or("unknown");
    let resp = pipe_client::send_pipe_request(pipe_client::BANIX_PIPE_DEFAULT_NAME, &payload);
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
    shm::read_shm_snapshot(shm::BANIX_SHM_DEFAULT_NAME)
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
            open_mic_privacy
        ])
        .setup(move |app| {
            let handle = app.handle().clone();
            let flag = Arc::clone(&stop_for_setup);
            std::thread::spawn(move || {
                while !flag.load(Ordering::Acquire) {
                    let snap = shm::read_shm_snapshot(shm::BANIX_SHM_DEFAULT_NAME);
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
