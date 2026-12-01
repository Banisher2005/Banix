use core::slice;
use nnnoiseless::DenoiseState;

#[repr(C)]
pub struct BanixRnnoise {
    state: Box<DenoiseState<'static>>,
}

#[no_mangle]
pub extern "C" fn banix_rnnoise_frame_size() -> usize {
    DenoiseState::FRAME_SIZE
}

#[no_mangle]
pub extern "C" fn banix_rnnoise_create() -> *mut BanixRnnoise {
    let st = Box::new(BanixRnnoise {
        state: DenoiseState::new(),
    });
    Box::into_raw(st)
}

#[no_mangle]
pub unsafe extern "C" fn banix_rnnoise_destroy(ptr: *mut BanixRnnoise) {
    if !ptr.is_null() {
        drop(Box::from_raw(ptr));
    }
}

/// Processes exactly 480 float samples scaled to 16-bit range [-32768, 32767].
/// Returns VAD probability in [0, 1]. Zero allocations on call.
#[no_mangle]
pub unsafe extern "C" fn banix_rnnoise_process_frame(
    ptr: *mut BanixRnnoise,
    out_480: *mut f32,
    in_480: *const f32,
) -> f32 {
    if ptr.is_null() || out_480.is_null() || in_480.is_null() {
        return 0.0;
    }
    let inst = &mut *ptr;
    let out_s = slice::from_raw_parts_mut(out_480, DenoiseState::FRAME_SIZE);
    let in_s = slice::from_raw_parts(in_480, DenoiseState::FRAME_SIZE);
    inst.state.process_frame(out_s, in_s)
}
