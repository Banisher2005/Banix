#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct BanixRnnoise BanixRnnoise;

size_t banix_rnnoise_frame_size(void);
BanixRnnoise* banix_rnnoise_create(void);
void banix_rnnoise_destroy(BanixRnnoise* ptr);
float banix_rnnoise_process_frame(BanixRnnoise* ptr, float* out_480, const float* in_480);

#ifdef __cplusplus
}
#endif
