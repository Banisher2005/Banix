use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::collections::HashMap;
use std::sync::{Arc, Mutex};

fn deserialize_id<'de, D>(deserializer: D) -> Result<String, D::Error>
where
    D: serde::Deserializer<'de>,
{
    #[derive(Deserialize)]
    #[serde(untagged)]
    enum StringOrInt {
        Str(String),
        Int(i64),
    }
    match StringOrInt::deserialize(deserializer)? {
        StringOrInt::Str(s) => Ok(s),
        StringOrInt::Int(i) => Ok(i.to_string()),
    }
}

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct HotkeyBinding {
    #[serde(deserialize_with = "deserialize_id")]
    pub id: String,
    #[serde(default)]
    pub label: String,
    pub combo: String,
    #[serde(default)]
    pub action: String, // "mute_mic" | "stop_all_app_to_mic" | "toggle_voice_clarity" | "mute_source" | "mute_bus" | "back_to_normal"
    #[serde(default)]
    pub mode: String, // legacy optional: "toggle-mute" | "push-to-play"
    #[serde(default, alias = "target_kind")]
    pub target_kind: String, // legacy optional: "source" | "bus"
    #[serde(default, alias = "target_index")]
    pub target_index: usize,
}

impl HotkeyBinding {
    pub fn effective_action(&self) -> &str {
        if !self.action.trim().is_empty() {
            return self.action.trim();
        }
        match self.target_kind.as_str() {
            "bus" => "mute_bus",
            "source" if self.target_index == 0 => "mute_mic",
            _ => "mute_source",
        }
    }
}

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq, Eq)]
pub struct HotkeyTriggeredEvent {
    pub id: String,
    pub action: String,
    pub target_index: usize,
    pub combo: String,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct ParsedKeyCombo {
    pub modifiers: u32,
    pub vk: u32,
}

pub fn parse_key_combo(combo: &str) -> Option<ParsedKeyCombo> {
    let trimmed = combo.trim();
    if trimmed.is_empty() {
        return None;
    }
    let mut modifiers = 0u32;
    let mut vk: Option<u32> = None;
    for raw_part in trimmed.split('+') {
        let part = raw_part.trim();
        if part.is_empty() {
            return None;
        }
        let lower = part.to_ascii_lowercase();
        match lower.as_str() {
            "ctrl" | "control" => modifiers |= 0x0002, // MOD_CONTROL
            "alt" => modifiers |= 0x0001,              // MOD_ALT
            "shift" => modifiers |= 0x0004,            // MOD_SHIFT
            "win" | "super" => modifiers |= 0x0008,    // MOD_WIN
            "space" => {
                if vk.is_some() {
                    return None;
                }
                vk = Some(0x20); // VK_SPACE
            }
            "esc" | "escape" => {
                if vk.is_some() {
                    return None;
                }
                vk = Some(0x1B); // VK_ESCAPE
            }
            "pause" => {
                if vk.is_some() {
                    return None;
                }
                vk = Some(0x13); // VK_PAUSE
            }
            "ins" | "insert" => {
                if vk.is_some() {
                    return None;
                }
                vk = Some(0x2D); // VK_INSERT
            }
            "del" | "delete" => {
                if vk.is_some() {
                    return None;
                }
                vk = Some(0x2E); // VK_DELETE
            }
            "home" => {
                if vk.is_some() {
                    return None;
                }
                vk = Some(0x24); // VK_HOME
            }
            "end" => {
                if vk.is_some() {
                    return None;
                }
                vk = Some(0x23); // VK_END
            }
            "pgup" | "pageup" => {
                if vk.is_some() {
                    return None;
                }
                vk = Some(0x21); // VK_PRIOR
            }
            "pgdn" | "pagedown" => {
                if vk.is_some() {
                    return None;
                }
                vk = Some(0x22); // VK_NEXT
            }
            k if k.starts_with("numpad") && k.len() == 7 => {
                if vk.is_some() {
                    return None;
                }
                let digit = k.as_bytes()[6];
                if digit.is_ascii_digit() {
                    vk = Some(0x60 + (digit - b'0') as u32); // VK_NUMPAD0..VK_NUMPAD9
                } else {
                    return None;
                }
            }
            k if k.starts_with('f') && k.len() >= 2 => {
                if vk.is_some() {
                    return None;
                }
                let num = k[1..].parse::<u32>().ok()?;
                if (1..=24).contains(&num) {
                    vk = Some(0x70 + num - 1); // VK_F1..VK_F24
                } else {
                    return None;
                }
            }
            k if k.len() == 1 => {
                if vk.is_some() {
                    return None;
                }
                let ch = k.as_bytes()[0].to_ascii_uppercase();
                if ch.is_ascii_alphanumeric() {
                    vk = Some(ch as u32);
                } else {
                    return None;
                }
            }
            _ => return None,
        }
    }
    vk.map(|code| ParsedKeyCombo { modifiers, vk: code })
}

// Push-to-play state helper used with Raw Input WM_INPUT key-down / RI_KEY_BREAK key-up (Pitfall P7: no WH_KEYBOARD_LL).
#[derive(Default)]
pub struct PushToPlayTracker {
    active: bool,
}

impl PushToPlayTracker {
    pub fn on_raw_key(&mut self, is_break: bool) -> Option<bool> {
        if !is_break && !self.active {
            self.active = true;
            return Some(true);
        }
        if is_break && self.active {
            self.active = false;
            return Some(false);
        }
        None
    }
}

/// Executes the daemon IPC command corresponding to a triggered global hotkey.
/// Runs synchronously on a background action thread so global hotkeys work even when
/// Banix is minimized or unfocused (e.g., in-game inside Valorant).
pub fn execute_hotkey_action(pipe_name: &str, binding: &HotkeyBinding) -> Value {
    let action = binding.effective_action();
    match action {
        "mute_mic" => {
            let cur_muted = query_source_muted(pipe_name, 0).unwrap_or(false);
            crate::pipe_client::send_pipe_request(
                pipe_name,
                &serde_json::json!({
                    "v": 1,
                    "id": format!("hk-{}", binding.id),
                    "cmd": "SetMute",
                    "target": "source",
                    "index": 0,
                    "muted": !cur_muted,
                }),
            )
        }
        "stop_all_app_to_mic" => crate::pipe_client::send_pipe_request(
            pipe_name,
            &serde_json::json!({
                "v": 1,
                "id": format!("hk-{}", binding.id),
                "cmd": "StopAllAppToMic",
            }),
        ),
        "toggle_voice_clarity" => {
            let cur_rnnoise = query_rnnoise_enabled(pipe_name).unwrap_or(true);
            crate::pipe_client::send_pipe_request(
                pipe_name,
                &serde_json::json!({
                    "v": 1,
                    "id": format!("hk-{}", binding.id),
                    "cmd": "SetMicChain",
                    "rnnoise_enabled": !cur_rnnoise,
                }),
            )
        }
        "mute_source" => {
            let idx = binding.target_index;
            let cur_muted = query_source_muted(pipe_name, idx).unwrap_or(false);
            crate::pipe_client::send_pipe_request(
                pipe_name,
                &serde_json::json!({
                    "v": 1,
                    "id": format!("hk-{}", binding.id),
                    "cmd": "SetMute",
                    "target": "source",
                    "index": idx,
                    "muted": !cur_muted,
                }),
            )
        }
        "mute_bus" => {
            let idx = binding.target_index;
            let cur_muted = query_bus_muted(pipe_name, idx).unwrap_or(false);
            crate::pipe_client::send_pipe_request(
                pipe_name,
                &serde_json::json!({
                    "v": 1,
                    "id": format!("hk-{}", binding.id),
                    "cmd": "SetMute",
                    "target": "bus",
                    "index": idx,
                    "muted": !cur_muted,
                }),
            )
        }
        "back_to_normal" => crate::pipe_client::send_pipe_request(
            pipe_name,
            &serde_json::json!({
                "v": 1,
                "id": format!("hk-{}", binding.id),
                "cmd": "BackToNormal",
            }),
        ),
        other => serde_json::json!({
            "ok": false,
            "error": format!("unknown_hotkey_action:{other}"),
        }),
    }
}

fn query_state(pipe_name: &str) -> Option<Value> {
    let resp = crate::pipe_client::send_pipe_request(
        pipe_name,
        &serde_json::json!({ "v": 1, "id": "hk-state", "cmd": "GetState" }),
    );
    if resp.get("ok").and_then(|v| v.as_bool()) == Some(true) {
        resp.get("data").cloned()
    } else {
        None
    }
}

fn query_source_muted(pipe_name: &str, idx: usize) -> Option<bool> {
    let data = query_state(pipe_name)?;
    data.get("sources")?
        .as_array()?
        .iter()
        .find(|s| s.get("index").and_then(|v| v.as_u64()) == Some(idx as u64))?
        .get("muted")?
        .as_bool()
}

fn query_bus_muted(pipe_name: &str, idx: usize) -> Option<bool> {
    let data = query_state(pipe_name)?;
    data.get("buses")?
        .as_array()?
        .iter()
        .find(|b| b.get("index").and_then(|v| v.as_u64()) == Some(idx as u64))?
        .get("muted")?
        .as_bool()
}

fn query_rnnoise_enabled(pipe_name: &str) -> Option<bool> {
    let data = query_state(pipe_name)?;
    data.get("mic_chain")?
        .get("rnnoise_enabled")?
        .as_bool()
}

pub type TriggerCallback = Arc<dyn Fn(HotkeyTriggeredEvent) + Send + Sync + 'static>;

#[cfg(windows)]
mod win_impl {
    use super::*;
    use std::collections::VecDeque;
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::mpsc;
    use std::thread::{self, JoinHandle};
    use windows_sys::Win32::Foundation::GetLastError;
    use windows_sys::Win32::System::Threading::GetCurrentThreadId;
    use windows_sys::Win32::UI::Input::KeyboardAndMouse::{
        RegisterHotKey, UnregisterHotKey, MOD_NOREPEAT,
    };
    use windows_sys::Win32::UI::WindowsAndMessaging::{
        GetMessageW, PeekMessageW, PostThreadMessageW, MSG, PM_NOREMOVE, WM_APP, WM_HOTKEY,
        WM_QUIT,
    };

    const WM_HOTKEY_CMD: u32 = WM_APP + 1;

    struct RegisteredEntry {
        os_id: i32,
        parsed: ParsedKeyCombo,
        binding: HotkeyBinding,
    }

    enum ManagerCmd {
        Register {
            binding: HotkeyBinding,
            parsed: ParsedKeyCombo,
            reply: mpsc::SyncSender<Result<(), String>>,
        },
        Unregister {
            id: String,
            reply: mpsc::SyncSender<Result<(), String>>,
        },
        List {
            reply: mpsc::SyncSender<Vec<HotkeyBinding>>,
        },
        Shutdown,
    }

    /// P7 anti-cheat safe global hotkey manager backed purely by Win32 RegisterHotKey /
    /// UnregisterHotKey on a dedicated message-loop thread (no WH_KEYBOARD_LL hooks).
    pub struct HotkeyManager {
        thread_id: u32,
        queue: Arc<Mutex<VecDeque<ManagerCmd>>>,
        stopped: Arc<AtomicBool>,
        msg_thread: Mutex<Option<JoinHandle<()>>>,
        action_tx: Mutex<Option<mpsc::Sender<HotkeyBinding>>>,
        action_thread: Mutex<Option<JoinHandle<()>>>,
    }

    impl HotkeyManager {
        pub fn new(on_trigger: Option<TriggerCallback>) -> Self {
            let queue: Arc<Mutex<VecDeque<ManagerCmd>>> = Arc::new(Mutex::new(VecDeque::new()));
            let stopped = Arc::new(AtomicBool::new(false));
            let (tid_tx, tid_rx) = mpsc::sync_channel::<u32>(1);
            let (action_tx, action_rx) = mpsc::channel::<HotkeyBinding>();

            let action_cb = on_trigger.clone();
            let action_thread = thread::Builder::new()
                .name("banix-hotkey-actions".to_string())
                .spawn(move || {
                    while let Ok(binding) = action_rx.recv() {
                        let ev = HotkeyTriggeredEvent {
                            id: binding.id.clone(),
                            action: binding.effective_action().to_string(),
                            target_index: binding.target_index,
                            combo: binding.combo.clone(),
                        };
                        crate::logger::log_line(
                            "INFO",
                            "hotkeys",
                            &format!(
                                "triggered id={} action={} combo={}",
                                ev.id, ev.action, ev.combo
                            ),
                        );
                        let pipe = crate::pipe_client::effective_pipe_name();
                        let resp = execute_hotkey_action(&pipe, &binding);
                        if !resp.get("ok").and_then(|v| v.as_bool()).unwrap_or(false) {
                            let err = resp
                                .get("error")
                                .and_then(|v| v.as_str())
                                .unwrap_or("unknown");
                            crate::logger::log_line(
                                "WARN",
                                "hotkeys",
                                &format!("action={} pipe failed error={err}", ev.action),
                            );
                        }
                        if let Some(cb) = &action_cb {
                            cb(ev);
                        }
                    }
                })
                .expect("failed to spawn hotkey action thread");

            let q_for_thread = Arc::clone(&queue);
            let stopped_for_thread = Arc::clone(&stopped);
            let action_tx_for_msg = action_tx.clone();

            let msg_thread = thread::Builder::new()
                .name("banix-hotkey-win32".to_string())
                .spawn(move || unsafe {
                    // Force creation of this thread's Win32 message queue before publishing thread ID.
                    let mut msg: MSG = std::mem::zeroed();
                    PeekMessageW(&mut msg, std::ptr::null_mut(), 0, 0, PM_NOREMOVE);
                    let tid = GetCurrentThreadId();
                    let _ = tid_tx.send(tid);

                    let mut by_id: HashMap<String, RegisteredEntry> = HashMap::new();
                    let mut by_os_id: HashMap<i32, String> = HashMap::new();
                    let mut next_os_id: i32 = 1;

                    let alloc_os_id = |used: &HashMap<i32, String>, cursor: &mut i32| -> Option<i32> {
                        for _ in 0..0xBFFF {
                            let candidate = *cursor;
                            *cursor += 1;
                            if *cursor > 0xBFFF {
                                *cursor = 1;
                            }
                            if !used.contains_key(&candidate) {
                                return Some(candidate);
                            }
                        }
                        None
                    };

                    loop {
                        let gm = GetMessageW(&mut msg, std::ptr::null_mut(), 0, 0);
                        if gm <= 0 {
                            break;
                        }
                        if msg.message == WM_HOTKEY {
                            let os_id = msg.wParam as i32;
                            if let Some(id_key) = by_os_id.get(&os_id) {
                                if let Some(entry) = by_id.get(id_key) {
                                    let _ = action_tx_for_msg.send(entry.binding.clone());
                                }
                            }
                        } else if msg.message == WM_HOTKEY_CMD {
                            let mut should_exit = false;
                            loop {
                                let next_cmd = {
                                    let mut guard = match q_for_thread.lock() {
                                        Ok(g) => g,
                                        Err(p) => p.into_inner(),
                                    };
                                    guard.pop_front()
                                };
                                let Some(cmd) = next_cmd else {
                                    break;
                                };
                                match cmd {
                                    ManagerCmd::Register {
                                        binding,
                                        parsed,
                                        reply,
                                    } => {
                                        let prev = by_id.remove(&binding.id);
                                        if let Some(ref old) = prev {
                                            UnregisterHotKey(std::ptr::null_mut(), old.os_id);
                                            by_os_id.remove(&old.os_id);
                                        }
                                        let os_id = match prev.as_ref().map(|o| o.os_id) {
                                            Some(id) => Some(id),
                                            None => alloc_os_id(&by_os_id, &mut next_os_id),
                                        };
                                        let Some(os_id) = os_id else {
                                            let _ = reply.send(Err("hotkey_slots_exhausted".to_string()));
                                            continue;
                                        };
                                        let ok = RegisterHotKey(
                                            std::ptr::null_mut(),
                                            os_id,
                                            parsed.modifiers | MOD_NOREPEAT,
                                            parsed.vk,
                                        );
                                        if ok != 0 {
                                            by_os_id.insert(os_id, binding.id.clone());
                                            by_id.insert(
                                                binding.id.clone(),
                                                RegisteredEntry {
                                                    os_id,
                                                    parsed,
                                                    binding,
                                                },
                                            );
                                            let _ = reply.send(Ok(()));
                                        } else {
                                            let err = GetLastError();
                                            // Restore previous binding on failure if replacing an existing ID.
                                            if let Some(old) = prev {
                                                if RegisterHotKey(
                                                    std::ptr::null_mut(),
                                                    old.os_id,
                                                    old.parsed.modifiers | MOD_NOREPEAT,
                                                    old.parsed.vk,
                                                ) != 0
                                                {
                                                    by_os_id.insert(old.os_id, old.binding.id.clone());
                                                    by_id.insert(old.binding.id.clone(), old);
                                                }
                                            }
                                            let _ = reply.send(Err(format!(
                                                "hotkey_register_failed:{err}"
                                            )));
                                        }
                                    }
                                    ManagerCmd::Unregister { id, reply } => {
                                        if let Some(entry) = by_id.remove(&id) {
                                            UnregisterHotKey(std::ptr::null_mut(), entry.os_id);
                                            by_os_id.remove(&entry.os_id);
                                        }
                                        let _ = reply.send(Ok(()));
                                    }
                                    ManagerCmd::List { reply } => {
                                        let mut out: Vec<HotkeyBinding> =
                                            by_id.values().map(|e| e.binding.clone()).collect();
                                        out.sort_by(|a, b| a.id.cmp(&b.id));
                                        let _ = reply.send(out);
                                    }
                                    ManagerCmd::Shutdown => {
                                        should_exit = true;
                                        break;
                                    }
                                }
                            }
                            if should_exit {
                                break;
                            }
                        }
                    }

                    // Cleanly unregister all OS hotkeys before exiting thread.
                    for entry in by_id.values() {
                        UnregisterHotKey(std::ptr::null_mut(), entry.os_id);
                    }
                    stopped_for_thread.store(true, Ordering::Release);
                })
                .expect("failed to spawn hotkey Win32 message thread");

            let thread_id = tid_rx.recv().unwrap_or(0);
            Self {
                thread_id,
                queue,
                stopped,
                msg_thread: Mutex::new(Some(msg_thread)),
                action_tx: Mutex::new(Some(action_tx)),
                action_thread: Mutex::new(Some(action_thread)),
            }
        }

        fn push_cmd(&self, cmd: ManagerCmd) -> Result<(), String> {
            if self.stopped.load(Ordering::Acquire) || self.thread_id == 0 {
                return Err("hotkey_manager_stopped".to_string());
            }
            {
                let mut guard = match self.queue.lock() {
                    Ok(g) => g,
                    Err(p) => p.into_inner(),
                };
                guard.push_back(cmd);
            }
            let posted = unsafe { PostThreadMessageW(self.thread_id, WM_HOTKEY_CMD, 0, 0) };
            if posted == 0 {
                return Err("hotkey_thread_unreachable".to_string());
            }
            Ok(())
        }

        pub fn register(&self, binding: HotkeyBinding) -> Result<(), String> {
            if binding.id.trim().is_empty() {
                return Err("invalid_hotkey_id".to_string());
            }
            let parsed =
                parse_key_combo(&binding.combo).ok_or_else(|| "invalid_hotkey_combo".to_string())?;
            let (tx, rx) = mpsc::sync_channel(1);
            self.push_cmd(ManagerCmd::Register {
                binding,
                parsed,
                reply: tx,
            })?;
            rx.recv()
                .map_err(|_| "hotkey_thread_disconnected".to_string())?
        }

        pub fn unregister(&self, id: &str) -> Result<(), String> {
            if id.trim().is_empty() {
                return Err("invalid_hotkey_id".to_string());
            }
            let (tx, rx) = mpsc::sync_channel(1);
            self.push_cmd(ManagerCmd::Unregister {
                id: id.to_string(),
                reply: tx,
            })?;
            rx.recv()
                .map_err(|_| "hotkey_thread_disconnected".to_string())?
        }

        pub fn list(&self) -> Vec<HotkeyBinding> {
            let (tx, rx) = mpsc::sync_channel(1);
            if self.push_cmd(ManagerCmd::List { reply: tx }).is_err() {
                return Vec::new();
            }
            rx.recv().unwrap_or_default()
        }

        pub fn shutdown(&self) {
            if !self.stopped.swap(true, Ordering::AcqRel) && self.thread_id != 0 {
                {
                    let mut guard = match self.queue.lock() {
                        Ok(g) => g,
                        Err(p) => p.into_inner(),
                    };
                    guard.push_back(ManagerCmd::Shutdown);
                }
                unsafe {
                    PostThreadMessageW(self.thread_id, WM_HOTKEY_CMD, 0, 0);
                    PostThreadMessageW(self.thread_id, WM_QUIT, 0, 0);
                }
            }
            if let Ok(mut guard) = self.msg_thread.lock() {
                if let Some(handle) = guard.take() {
                    let _ = handle.join();
                }
            }
            if let Ok(mut guard) = self.action_tx.lock() {
                guard.take();
            }
            if let Ok(mut guard) = self.action_thread.lock() {
                if let Some(handle) = guard.take() {
                    let _ = handle.join();
                }
            }
        }
    }

    impl Drop for HotkeyManager {
        fn drop(&mut self) {
            self.shutdown();
        }
    }
}

#[cfg(not(windows))]
mod non_win_impl {
    use super::*;

    pub struct HotkeyManager {
        bindings: Mutex<HashMap<String, HotkeyBinding>>,
    }

    impl HotkeyManager {
        pub fn new(_on_trigger: Option<TriggerCallback>) -> Self {
            Self {
                bindings: Mutex::new(HashMap::new()),
            }
        }

        pub fn register(&self, binding: HotkeyBinding) -> Result<(), String> {
            if binding.id.trim().is_empty() {
                return Err("invalid_hotkey_id".to_string());
            }
            let _ = parse_key_combo(&binding.combo)
                .ok_or_else(|| "invalid_hotkey_combo".to_string())?;
            let mut guard = self.bindings.lock().unwrap();
            guard.insert(binding.id.clone(), binding);
            Ok(())
        }

        pub fn unregister(&self, id: &str) -> Result<(), String> {
            if id.trim().is_empty() {
                return Err("invalid_hotkey_id".to_string());
            }
            let mut guard = self.bindings.lock().unwrap();
            guard.remove(id);
            Ok(())
        }

        pub fn list(&self) -> Vec<HotkeyBinding> {
            let guard = self.bindings.lock().unwrap();
            let mut out: Vec<HotkeyBinding> = guard.values().cloned().collect();
            out.sort_by(|a, b| a.id.cmp(&b.id));
            out
        }

        pub fn shutdown(&self) {
            if let Ok(mut guard) = self.bindings.lock() {
                guard.clear();
            }
        }
    }
}

#[cfg(windows)]
pub use win_impl::HotkeyManager;
#[cfg(not(windows))]
pub use non_win_impl::HotkeyManager;

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_combos_and_tracks_push_to_play_key_up() {
        let parsed = parse_key_combo("Ctrl+Shift+M").unwrap();
        assert_eq!(parsed.modifiers, 0x0002 | 0x0004);
        assert_eq!(parsed.vk, b'M' as u32);

        let alt_f8 = parse_key_combo("Alt+F8").unwrap();
        assert_eq!(alt_f8.modifiers, 0x0001);
        assert_eq!(alt_f8.vk, 0x77); // VK_F8

        let f9 = parse_key_combo("F9").unwrap();
        assert_eq!(f9.modifiers, 0);
        assert_eq!(f9.vk, 0x78); // VK_F9

        let win_space = parse_key_combo("Win+Shift+Space").unwrap();
        assert_eq!(win_space.modifiers, 0x0008 | 0x0004);
        assert_eq!(win_space.vk, 0x20);

        assert!(parse_key_combo("").is_none());
        assert!(parse_key_combo("Ctrl+Shift").is_none());
        assert!(parse_key_combo("Ctrl+NotAKey").is_none());
        assert!(parse_key_combo("Ctrl+A+B").is_none());

        let mut ptp = PushToPlayTracker::default();
        assert_eq!(ptp.on_raw_key(false), Some(true));
        assert_eq!(ptp.on_raw_key(false), None); // key repeat ignored
        assert_eq!(ptp.on_raw_key(true), Some(false)); // key-up releases
    }

    #[test]
    fn deserializes_string_and_legacy_numeric_hotkey_ids() {
        let modern: HotkeyBinding = serde_json::from_value(serde_json::json!({
            "id": "panic-stop",
            "label": "Stop All App-to-Mic",
            "combo": "Alt+F8",
            "action": "stop_all_app_to_mic",
            "targetIndex": 0
        }))
        .unwrap();
        assert_eq!(modern.id, "panic-stop");
        assert_eq!(modern.effective_action(), "stop_all_app_to_mic");

        let legacy: HotkeyBinding = serde_json::from_value(serde_json::json!({
            "id": 1,
            "label": "Toggle mic mute",
            "combo": "Ctrl+Shift+M",
            "mode": "toggle-mute",
            "targetKind": "source",
            "targetIndex": 0
        }))
        .unwrap();
        assert_eq!(legacy.id, "1");
        assert_eq!(legacy.effective_action(), "mute_mic");
    }

    #[test]
    fn manager_registers_replaces_duplicate_id_and_unregisters() {
        let mgr = HotkeyManager::new(None);
        assert!(mgr.list().is_empty());

        let b1 = HotkeyBinding {
            id: "mic-mute".to_string(),
            label: "Mute Mic".to_string(),
            combo: "Ctrl+Alt+Shift+F13".to_string(),
            action: "mute_mic".to_string(),
            mode: String::new(),
            target_kind: "source".to_string(),
            target_index: 0,
        };
        mgr.register(b1.clone()).expect("register F13 hotkey");
        let list1 = mgr.list();
        assert_eq!(list1.len(), 1);
        assert_eq!(list1[0].combo, "Ctrl+Alt+Shift+F13");

        // Replace same ID with a new combo -> still 1 entry, old combo freed, new combo active
        let b1_updated = HotkeyBinding {
            combo: "Ctrl+Alt+Shift+F14".to_string(),
            ..b1
        };
        mgr.register(b1_updated).expect("replace existing hotkey id");
        let list2 = mgr.list();
        assert_eq!(list2.len(), 1);
        assert_eq!(list2[0].id, "mic-mute");
        assert_eq!(list2[0].combo, "Ctrl+Alt+Shift+F14");

        // Invalid combo must fail cleanly without dropping existing valid binding
        let bad = HotkeyBinding {
            id: "mic-mute".to_string(),
            label: "Bad".to_string(),
            combo: "Ctrl+Shift".to_string(),
            action: "mute_mic".to_string(),
            mode: String::new(),
            target_kind: String::new(),
            target_index: 0,
        };
        assert!(mgr.register(bad).is_err());
        assert_eq!(mgr.list().len(), 1);
        assert_eq!(mgr.list()[0].combo, "Ctrl+Alt+Shift+F14");

        // Unregister removes the hotkey and is idempotent
        mgr.unregister("mic-mute").expect("unregister hotkey");
        assert!(mgr.list().is_empty());
        mgr.unregister("mic-mute").expect("idempotent second unregister");

        mgr.shutdown();
    }
}
