use serde::Serialize;

pub const BANIX_SHM_DEFAULT_NAME: &str = "Local\\banix-meters";
pub const BANIX_SHM_MAGIC: u32 = 0x424E_584D;
pub const BANIX_SHM_VERSION: u32 = 3;
pub const BANIX_SHM_MAX_SOURCES: usize = 12;
pub const BANIX_SHM_MAX_BUSES: usize = 16;
pub const BANIX_SHM_MIC_BANDS: usize = 32;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct BanixShmMeters {
    pub magic: u32,
    pub version: u32,
    pub seq: u64,
    pub source_count: u32,
    pub bus_count: u32,
    pub callbacks: u64,
    pub total_frames: u64,
    pub xruns: u64,
    pub vad_prob: f32,
    pub mic_gate_gain: f32,
    pub mic_gr_db: f32,
    pub bus_clip_mask: u32,
    pub source_peak: [f32; BANIX_SHM_MAX_SOURCES],
    pub source_rms: [f32; BANIX_SHM_MAX_SOURCES],
    pub source_drift_ppm: [f64; BANIX_SHM_MAX_SOURCES],
    pub source_underruns: [u64; BANIX_SHM_MAX_SOURCES],
    pub bus_peak: [f32; BANIX_SHM_MAX_BUSES],
    pub bus_rms: [f32; BANIX_SHM_MAX_BUSES],
    pub updated_unix_ms: u64,
    pub state_gen: u64,
    pub mic_raw_level: f32,
    pub mic_bands_count: u32,
    pub mic_bands: [f32; BANIX_SHM_MIC_BANDS],
    pub auto_duck_gain: f32,
    pub pad1: [u8; 4],
}

const _: () = {
    assert!(std::mem::size_of::<BanixShmMeters>() == 640);
    assert!(std::mem::offset_of!(BanixShmMeters, magic) == 0);
    assert!(std::mem::offset_of!(BanixShmMeters, seq) == 8);
    assert!(std::mem::offset_of!(BanixShmMeters, callbacks) == 24);
    assert!(std::mem::offset_of!(BanixShmMeters, vad_prob) == 48);
    assert!(std::mem::offset_of!(BanixShmMeters, source_peak) == 64);
    assert!(std::mem::offset_of!(BanixShmMeters, source_rms) == 112);
    assert!(std::mem::offset_of!(BanixShmMeters, source_drift_ppm) == 160);
    assert!(std::mem::offset_of!(BanixShmMeters, source_underruns) == 256);
    assert!(std::mem::offset_of!(BanixShmMeters, bus_peak) == 352);
    assert!(std::mem::offset_of!(BanixShmMeters, bus_rms) == 416);
    assert!(std::mem::offset_of!(BanixShmMeters, updated_unix_ms) == 480);
    assert!(std::mem::offset_of!(BanixShmMeters, state_gen) == 488);
    assert!(std::mem::offset_of!(BanixShmMeters, mic_raw_level) == 496);
    assert!(std::mem::offset_of!(BanixShmMeters, mic_bands) == 504);
};

#[derive(Clone, Debug, Serialize)]
pub struct MetersEventPayload {
    pub connected: bool,
    pub seq: u64,
    pub state_gen: u64,
    pub callbacks: u64,
    pub xruns: u64,
    pub vad_prob: f32,
    pub mic_gate_gain: f32,
    pub mic_gr_db: f32,
    pub mic_raw_level: f32,
    pub mic_bands: Vec<f32>,
    pub source_peak: Vec<f32>,
    pub source_rms: Vec<f32>,
    pub bus_peak: Vec<f32>,
    pub bus_rms: Vec<f32>,
    pub bus_clip_mask: u32,
    pub auto_duck_gain: f32,
}

impl MetersEventPayload {
    pub fn disconnected() -> Self {
        Self {
            connected: false,
            seq: 0,
            state_gen: 0,
            callbacks: 0,
            xruns: 0,
            vad_prob: 0.0,
            mic_gate_gain: 1.0,
            mic_gr_db: 0.0,
            mic_raw_level: 0.0,
            mic_bands: vec![0.0; BANIX_SHM_MIC_BANDS],
            source_peak: vec![0.0; BANIX_SHM_MAX_SOURCES],
            source_rms: vec![0.0; BANIX_SHM_MAX_SOURCES],
            bus_peak: vec![0.0; BANIX_SHM_MAX_BUSES],
            bus_rms: vec![0.0; BANIX_SHM_MAX_BUSES],
            bus_clip_mask: 0,
            auto_duck_gain: 1.0,
        }
    }
}

#[cfg(windows)]
pub fn read_shm_snapshot(shm_name: &str) -> MetersEventPayload {
    use std::ffi::OsStr;
    use std::os::windows::ffi::OsStrExt;
    use windows_sys::Win32::Foundation::CloseHandle;
    use windows_sys::Win32::System::Memory::{
        MapViewOfFile, OpenFileMappingW, UnmapViewOfFile, FILE_MAP_READ,
    };

    let wide: Vec<u16> = OsStr::new(shm_name).encode_wide().chain(Some(0)).collect();
    // SAFETY: Calling Win32 OpenFileMappingW / MapViewOfFile with FILE_MAP_READ against a null-
    // terminated UTF-16 name; checks handles for null before volatile-reading POD BanixShmMeters
    // of exact mapped byte size and immediately unmaps + closes handles before returning.
    unsafe {
        let handle = OpenFileMappingW(FILE_MAP_READ, 0, wide.as_ptr());
        if handle.is_null() {
            return MetersEventPayload::disconnected();
        }
        let view = MapViewOfFile(handle, FILE_MAP_READ, 0, 0, std::mem::size_of::<BanixShmMeters>());
        if view.Value.is_null() {
            CloseHandle(handle);
            return MetersEventPayload::disconnected();
        }
        let raw = std::ptr::read_volatile(view.Value as *const BanixShmMeters);
        UnmapViewOfFile(view);
        CloseHandle(handle);

        if raw.magic != BANIX_SHM_MAGIC || raw.version != BANIX_SHM_VERSION {
            return MetersEventPayload::disconnected();
        }

        MetersEventPayload {
            connected: true,
            seq: raw.seq,
            state_gen: raw.state_gen,
            callbacks: raw.callbacks,
            xruns: raw.xruns,
            vad_prob: raw.vad_prob,
            mic_gate_gain: raw.mic_gate_gain,
            mic_gr_db: raw.mic_gr_db,
            mic_raw_level: raw.mic_raw_level,
            mic_bands: raw.mic_bands.to_vec(),
            source_peak: raw.source_peak.to_vec(),
            source_rms: raw.source_rms.to_vec(),
            bus_peak: raw.bus_peak.to_vec(),
            bus_rms: raw.bus_rms.to_vec(),
            bus_clip_mask: raw.bus_clip_mask,
            auto_duck_gain: if raw.auto_duck_gain > 0.0 { raw.auto_duck_gain } else { 1.0 },
        }
    }
}

#[cfg(not(windows))]
pub fn read_shm_snapshot(_shm_name: &str) -> MetersEventPayload {
    MetersEventPayload::disconnected()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn shm_v3_layout_and_default_payload_match_spec() {
        assert_eq!(BANIX_SHM_VERSION, 3);
        assert_eq!(BANIX_SHM_MAX_SOURCES, 12);
        assert_eq!(BANIX_SHM_MAX_BUSES, 16);
        assert_eq!(std::mem::size_of::<BanixShmMeters>(), 640);
        let d = MetersEventPayload::disconnected();
        assert_eq!(d.source_peak.len(), 12);
        assert_eq!(d.source_rms.len(), 12);
        assert_eq!(d.bus_peak.len(), 16);
        assert_eq!(d.bus_rms.len(), 16);
        assert_eq!(d.mic_bands.len(), 32);
        assert_eq!(d.mic_gate_gain, 1.0);
        assert_eq!(d.mic_gr_db, 0.0);
    }
}
