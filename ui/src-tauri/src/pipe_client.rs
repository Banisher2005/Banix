use serde_json::Value;

pub const BANIX_PIPE_DEFAULT_NAME: &str = r"\\.\pipe\banix-control";
pub const MAX_FRAME_BYTES: usize = 1024 * 1024;

pub fn effective_pipe_name() -> String {
    std::env::var("BANIX_PIPE")
        .ok()
        .filter(|s| !s.trim().is_empty())
        .unwrap_or_else(|| BANIX_PIPE_DEFAULT_NAME.to_string())
}

pub fn probe_daemon(pipe_name: &str) -> bool {
    let ping = serde_json::json!({ "v": 1, "id": "probe", "cmd": "Ping" });
    let resp = send_pipe_request(pipe_name, &ping);
    resp.get("ok").and_then(|v| v.as_bool()).unwrap_or(false)
}

pub fn encode_frame(val: &Value) -> Result<Vec<u8>, String> {
    let payload = rmp_serde::to_vec_named(val).map_err(|e| format!("msgpack encode: {e}"))?;
    if payload.len() > MAX_FRAME_BYTES {
        return Err("frame too large".to_string());
    }
    let len = payload.len() as u32;
    let mut out = Vec::with_capacity(4 + payload.len());
    out.extend_from_slice(&len.to_le_bytes());
    out.extend_from_slice(&payload);
    Ok(out)
}

pub fn decode_payload(bytes: &[u8]) -> Result<Value, String> {
    if bytes.is_empty() || bytes.len() > MAX_FRAME_BYTES {
        return Err("invalid response frame size".to_string());
    }
    rmp_serde::from_slice::<Value>(bytes).map_err(|e| format!("msgpack decode: {e}"))
}

#[cfg(windows)]
pub fn send_pipe_request(pipe_name: &str, req: &Value) -> Value {
    use std::fs::OpenOptions;
    use std::io::{Read, Write};

    let frame = match encode_frame(req) {
        Ok(f) => f,
        Err(e) => return serde_json::json!({ "ok": false, "error": e }),
    };

    let mut opened = None;
    for attempt in 0..12 {
        match OpenOptions::new().read(true).write(true).open(pipe_name) {
            Ok(f) => {
                opened = Some(f);
                break;
            }
            Err(e) if e.raw_os_error() == Some(231) && attempt < 11 => {
                // ERROR_PIPE_BUSY: brief backoff while banixd recycles pipe instance.
                std::thread::sleep(std::time::Duration::from_millis(15));
            }
            Err(_) => {
                return serde_json::json!({ "ok": false, "error": "banixd_not_running" });
            }
        }
    }
    let mut file = match opened {
        Some(f) => f,
        None => return serde_json::json!({ "ok": false, "error": "banixd_not_running" }),
    };

    if file.write_all(&frame).is_err() || file.flush().is_err() {
        return serde_json::json!({ "ok": false, "error": "pipe_write_failed" });
    }

    let mut len_buf = [0u8; 4];
    if file.read_exact(&mut len_buf).is_err() {
        return serde_json::json!({ "ok": false, "error": "pipe_read_len_failed" });
    }
    let resp_len = u32::from_le_bytes(len_buf) as usize;
    if resp_len == 0 || resp_len > MAX_FRAME_BYTES {
        return serde_json::json!({ "ok": false, "error": "invalid_resp_len" });
    }
    let mut resp_buf = vec![0u8; resp_len];
    if file.read_exact(&mut resp_buf).is_err() {
        return serde_json::json!({ "ok": false, "error": "pipe_read_body_failed" });
    }

    match decode_payload(&resp_buf) {
        Ok(v) => v,
        Err(e) => serde_json::json!({ "ok": false, "error": e }),
    }
}

#[cfg(not(windows))]
pub fn send_pipe_request(_pipe_name: &str, _req: &Value) -> Value {
    serde_json::json!({ "ok": false, "error": "unsupported_os" })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn frame_encode_decode_round_trip() {
        let msg = serde_json::json!({ "v": 1, "id": "test", "cmd": "Ping" });
        let frame = encode_frame(&msg).unwrap();
        let len = u32::from_le_bytes([frame[0], frame[1], frame[2], frame[3]]) as usize;
        assert_eq!(len, frame.len() - 4);
        let decoded = decode_payload(&frame[4..]).unwrap();
        assert_eq!(decoded["v"], 1);
        assert_eq!(decoded["cmd"], "Ping");
    }
}
