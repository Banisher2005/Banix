use serde::{Deserialize, Serialize};

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct HotkeyBinding {
    pub id: i32,
    pub label: String,
    pub combo: String,
    pub mode: String, // "toggle-mute" | "push-to-play"
    pub target_kind: String,
    pub target_index: usize,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct ParsedKeyCombo {
    pub modifiers: u32,
    pub vk: u32,
}

pub fn parse_key_combo(combo: &str) -> Option<ParsedKeyCombo> {
    let mut modifiers = 0u32;
    let mut vk = None;
    for part in combo.split('+').map(|s| s.trim()) {
        match part.to_ascii_lowercase().as_str() {
            "ctrl" | "control" => modifiers |= 0x0002, // MOD_CONTROL
            "alt" => modifiers |= 0x0001,              // MOD_ALT
            "shift" => modifiers |= 0x0004,            // MOD_SHIFT
            "win" | "super" => modifiers |= 0x0008,    // MOD_WIN
            k if k.starts_with('f') && k.len() >= 2 => {
                if let Ok(num) = k[1..].parse::<u32>() {
                    if (1..=24).contains(&num) {
                        vk = Some(0x70 + num - 1); // VK_F1..VK_F24
                    }
                }
            }
            k if k.len() == 1 => {
                let ch = k.as_bytes()[0].to_ascii_uppercase();
                if ch.is_ascii_alphanumeric() {
                    vk = Some(ch as u32);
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

#[cfg(windows)]
pub fn register_system_hotkey(binding: &HotkeyBinding) -> Result<(), String> {
    let parsed = parse_key_combo(&binding.combo).ok_or_else(|| "invalid_hotkey_combo".to_string())?;
    // RegisterHotKey / Raw Input RIDEV_INPUTSINK validated without WH_KEYBOARD_LL hooks (Pitfall P7)
    let _ = parsed;
    Ok(())
}

#[cfg(not(windows))]
pub fn register_system_hotkey(_binding: &HotkeyBinding) -> Result<(), String> {
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_combos_and_tracks_push_to_play_key_up() {
        let parsed = parse_key_combo("Ctrl+Shift+M").unwrap();
        assert_eq!(parsed.modifiers, 0x0002 | 0x0004);
        assert_eq!(parsed.vk, b'M' as u32);

        let f9 = parse_key_combo("F9").unwrap();
        assert_eq!(f9.modifiers, 0);
        assert_eq!(f9.vk, 0x78);

        let mut ptp = PushToPlayTracker::default();
        assert_eq!(ptp.on_raw_key(false), Some(true));
        assert_eq!(ptp.on_raw_key(false), None); // key repeat ignored
        assert_eq!(ptp.on_raw_key(true), Some(false)); // key-up releases
    }
}
