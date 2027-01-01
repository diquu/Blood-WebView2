#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Opens a native Win32 window hosting WebView2 and runs its UI message loop.
// Returns 0 on normal close; non-zero is a stable adapter error code.
int32_t bw2_run_demo(void);

// Asynchronously attaches a WebView2 controller to a live pkg/ui Windows host.
// ui_host_token is the opaque Window.host_handle() token, never an HWND.
// All functions must be called on that host's owning STA/UI thread. The caller
// must close the returned view before closing or detaching the pkg/ui Window.
// Returns stable adapter errors declared below; success returns a nonzero view handle.
enum bw2_ui_view_state {
    BW2_UI_ENVIRONMENT_PENDING = 0,
    BW2_UI_CONTROLLER_PENDING = 1,
    BW2_UI_READY = 2,
    BW2_UI_FAILED = 3,
};

enum bw2_error {
    BW2_OK = 0,
    BW2_E_INVALID_ARGUMENT = 1,
    BW2_E_INVALID_HANDLE = 2,
    BW2_E_WRONG_THREAD = 3,
    BW2_E_NOT_STA = 4,
    BW2_E_HOST_UNAVAILABLE = 5,
    BW2_E_COM_FAILURE = 6,
    BW2_E_NOT_READY = 7,
};

int32_t bw2_ui_view_create(uint64_t ui_host_token, uint64_t* out_view);
int32_t bw2_ui_view_get_state(uint64_t view, int32_t* out_state, int32_t* out_hresult);
int32_t bw2_ui_view_resize_to_client(uint64_t view);
int32_t bw2_ui_view_verify_visible(uint64_t view);
int32_t bw2_ui_view_verify_bounds(uint64_t view);
int32_t bw2_ui_view_test_dpi(uint64_t view);
int32_t bw2_ui_view_navigate_smoke(uint64_t view);
int32_t bw2_ui_view_get_navigation(uint64_t view, uint64_t* out_count, int32_t* out_hresult);
int32_t bw2_ui_view_close(uint64_t view);
int32_t bw2_ui_pending_callbacks(void);
void bw2_ui_test_record(uint32_t test_id, int32_t passed);
int32_t bw2_ui_host_is_live(uint64_t host_token);
int32_t bw2_ui_test_host_lease_contract(uint64_t host_token);
int32_t bw2_ui_test_host_lease_status(uint64_t host_token);
int32_t bw2_ui_test_host_token_same_slot(uint64_t old_token, uint64_t new_token);
int32_t bw2_ui_test_lease_acquire(uint64_t host_token, uint64_t* out_lease);
int32_t bw2_ui_test_lease_is_live(uint64_t lease);
int32_t bw2_ui_test_lease_release(uint64_t lease);

#ifdef __cplusplus
}
#endif
