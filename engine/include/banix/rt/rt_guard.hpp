#pragma once

#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <avrt.h>
#  if defined(_MSC_VER)
#    pragma comment(lib, "avrt.lib")
#  endif
#endif

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
#  include <pmmintrin.h>
#  include <xmmintrin.h>
#  define BANIX_HAS_SSE_MXCSR 1
#else
#  define BANIX_HAS_SSE_MXCSR 0
#endif

namespace banix::rt {

// RAII: MMCSS "Pro Audio" + flush-to-zero/denormals-are-zero for the current thread.
class RtThreadScope {
public:
  RtThreadScope() noexcept {
#if defined(_WIN32)
    DWORD task = 0;
    handle_ = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
    if (handle_) {
      AvSetMmThreadPriority(handle_, AVRT_PRIORITY_HIGH);
    }
#endif
#if BANIX_HAS_SSE_MXCSR
    oldMxcsr_ = _mm_getcsr();
    _mm_setcsr(oldMxcsr_ | 0x8040u);  // FTZ (bit 15) | DAZ (bit 6)
#endif
  }

  ~RtThreadScope() noexcept {
#if BANIX_HAS_SSE_MXCSR
    _mm_setcsr(oldMxcsr_);
#endif
#if defined(_WIN32)
    if (handle_) {
      AvRevertMmThreadCharacteristics(handle_);
    }
#endif
  }

  RtThreadScope(const RtThreadScope&) = delete;
  RtThreadScope& operator=(const RtThreadScope&) = delete;

  bool mmcssActive() const noexcept {
#if defined(_WIN32)
    return handle_ != nullptr;
#else
    return false;
#endif
  }

private:
#if defined(_WIN32)
  HANDLE handle_{nullptr};
#endif
#if BANIX_HAS_SSE_MXCSR
  unsigned oldMxcsr_{0};
#endif
};

}  // namespace banix::rt
