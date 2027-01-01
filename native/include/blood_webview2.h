#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Opens a native Win32 window hosting WebView2 and runs its UI message loop.
// Returns 0 on normal close; non-zero is a stable adapter error code.
int32_t bw2_run_demo(void);

#ifdef __cplusplus
}
#endif
