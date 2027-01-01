#include "blood_webview2.h"
#include "ui_win_host_lease.h"

#ifdef BLOOD_WEBVIEW2_TESTING
extern "C" void blood_ui_win_host_lease_test_fail_next_alloc(void);
#endif

#include <windows.h>
#include <commctrl.h>
#include <objbase.h>
#include <wrl.h>
#include <WebView2.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <unordered_map>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;


namespace {
enum : int32_t {
    kStateEnvironmentPending = 0,
    kStateControllerPending = 1,
    kStateReady = 2,
    kStateFailed = 3,
};

enum : int32_t {
    kOk = 0,
    kInvalidArgument = 1,
    kInvalidHandle = 2,
    kWrongThread = 3,
    kNotSta = 4,
    kHostUnavailable = 5,
    kComFailure = 6,
    kNotReady = 7,
};

constexpr wchar_t kSmokeHtml[] = LR"HTML(
<!doctype html><html><head><meta charset="utf-8"><title>Blood WebView2 pkg/ui smoke</title>
<style>body{font:16px Segoe UI,sans-serif;margin:32px;background:#15191e;color:#dee2e7}
main{padding:24px;border:1px solid #73787f;border-radius:12px}strong{color:#7ccd8e}</style>
</head><body><main><h1>Blood + WebView2</h1>
<p><strong>pkg/ui host attached.</strong></p><p id="state">Local document loaded.</p></main></body></html>
)HTML";

struct View {
    HWND parent = nullptr;                 // borrowed only while host_lease is held
    DWORD owner_thread = 0;
    BloodUiWinHostLease host_lease = 0;
    ComPtr<ICoreWebView2Environment> environment;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> webview;
    EventRegistrationToken navigation_token{};
    bool has_navigation_token = false;
    bool has_parent_subclass = false;
    UINT_PTR parent_subclass_id = 0;
    bool closing = false;
    int32_t state = kStateEnvironmentPending;
    HRESULT error = S_OK;
    uint64_t navigation_count = 0;
    HRESULT navigation_error = E_PENDING;
};

std::mutex g_views_mutex;
std::unordered_map<uint64_t, std::shared_ptr<View>> g_views;
std::atomic<uint64_t> g_next_handle{1};
std::atomic<int32_t> g_pending_callbacks{0};
#ifdef BLOOD_WEBVIEW2_TESTING
std::atomic<bool> g_fail_next_environment_call{false};
std::atomic<bool> g_fail_next_environment_callback{false};
std::atomic<bool> g_fail_next_controller_call{false};
std::atomic<bool> g_fail_next_controller_callback{false};
#endif

struct TestLeaseProbe { HWND hwnd = nullptr; DWORD owner_thread = 0; };
std::mutex g_test_leases_mutex;
std::unordered_map<uint64_t, TestLeaseProbe> g_test_leases;

struct PendingCallback {
    ~PendingCallback() { g_pending_callbacks.fetch_sub(1, std::memory_order_relaxed); }
};

std::shared_ptr<View> find_view(uint64_t handle) {
    if (handle == 0) return {};
    std::lock_guard<std::mutex> lock(g_views_mutex);
    const auto it = g_views.find(handle);
    return it == g_views.end() ? std::shared_ptr<View>{} : it->second;
}

int32_t check_owner(const std::shared_ptr<View>& view) {
    if (!view) return kInvalidHandle;
    return view->owner_thread == GetCurrentThreadId() ? kOk : kWrongThread;
}

void fail_view(const std::shared_ptr<View>& view, HRESULT hr) {
    if (!view || view->closing) return;
    view->error = FAILED(hr) ? hr : E_FAIL;
    view->state = kStateFailed;
}

HRESULT sync_bounds(View& view) {
    if (!view.parent || !view.controller || view.closing || !IsWindow(view.parent)) return E_HANDLE;
    RECT client{};
    if (!GetClientRect(view.parent, &client) ||
        client.right - client.left <= 48 || client.bottom - client.top <= 48) return E_INVALIDARG;
    RECT bounds{24, 24, client.right - 24, client.bottom - 24};
    return view.controller->put_Bounds(bounds);
}

LRESULT CALLBACK parent_subclass_proc(
    HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
    UINT_PTR subclass_id, DWORD_PTR reference) {
    auto* view = reinterpret_cast<View*>(reference);
    if (view && !view->closing && view->controller &&
        (message == WM_SIZE || message == WM_DPICHANGED || message == WM_WINDOWPOSCHANGED)) {
        const HRESULT hr = sync_bounds(*view);
        if (FAILED(hr)) view->error = hr;
    }
    if (message == WM_NCDESTROY) {
        (void)RemoveWindowSubclass(hwnd, parent_subclass_proc, subclass_id);
        if (view) {
            view->has_parent_subclass = false;
            view->parent = nullptr;
            view->error = HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE);
            view->state = kStateFailed;
        }
    }
    return DefSubclassProc(hwnd, message, wparam, lparam);
}

bool close_com_objects(View& view) {
    if (view.has_parent_subclass) {
        if (view.parent && IsWindow(view.parent)) {
            (void)RemoveWindowSubclass(view.parent, parent_subclass_proc, view.parent_subclass_id);
        }
        view.has_parent_subclass = false;
    }
    if (view.has_navigation_token && view.webview) {
        (void)view.webview->remove_NavigationCompleted(view.navigation_token);
        view.has_navigation_token = false;
    }
    if (view.controller) {
        (void)view.controller->Close();
        view.controller.Reset();
    }
    view.webview.Reset();
    view.environment.Reset();
    if (view.host_lease != 0) {
        const BloodUiWinHostLease lease = view.host_lease;
        const BloodUiWinHostLeaseResult result = blood_ui_win_host_lease_release(lease);
        if (result != BLOOD_UI_WIN_HOST_LEASE_OK) {
            view.error = E_UNEXPECTED;
            return false;
        }
        view.host_lease = 0;
        view.parent = nullptr;
    }
    return true;
}
} // namespace

#ifdef BLOOD_WEBVIEW2_TESTING
extern "C" void bw2_ui_test_fail_next_environment_call(void) {
    g_fail_next_environment_call.store(true, std::memory_order_release);
}
extern "C" void bw2_ui_test_fail_next_environment_callback(void) {
    g_fail_next_environment_callback.store(true, std::memory_order_release);
}
extern "C" void bw2_ui_test_fail_next_controller_call(void) {
    g_fail_next_controller_call.store(true, std::memory_order_release);
}
extern "C" void bw2_ui_test_fail_next_controller_callback(void) {
    g_fail_next_controller_callback.store(true, std::memory_order_release);
}
#endif

extern "C" int32_t bw2_ui_view_create(uint64_t ui_host_token, uint64_t* out_view) {
    if (!out_view) return kInvalidArgument;
    *out_view = 0;
    if (ui_host_token == 0) return kInvalidArgument;

    APTTYPE apartment = APTTYPE_CURRENT;
    APTTYPEQUALIFIER qualifier = APTTYPEQUALIFIER_NONE;
    const HRESULT apartment_hr = CoGetApartmentType(&apartment, &qualifier);
    if (FAILED(apartment_hr) ||
        (apartment != APTTYPE_STA && apartment != APTTYPE_MAINSTA)) {
        return kNotSta;
    }

    BloodUiWinHostLease acquired_lease = 0;
    void* borrowed_hwnd = nullptr;
    uint32_t lease_owner_thread = 0;
    const BloodUiWinHostLeaseResult lease_result = blood_ui_win_host_lease_acquire(
        ui_host_token, &acquired_lease, &borrowed_hwnd, &lease_owner_thread);
    if (lease_result == BLOOD_UI_WIN_HOST_LEASE_WRONG_THREAD) return kWrongThread;
    if (lease_result == BLOOD_UI_WIN_HOST_LEASE_INVALID_ARGUMENT) return kInvalidArgument;
    if (lease_result == BLOOD_UI_WIN_HOST_LEASE_OUT_OF_MEMORY) return kComFailure;
    if (lease_result != BLOOD_UI_WIN_HOST_LEASE_OK) return kHostUnavailable;

    HWND parent = static_cast<HWND>(borrowed_hwnd);
    const DWORD owner_thread = static_cast<DWORD>(lease_owner_thread);
    if (!parent || !IsWindow(parent) || owner_thread != GetCurrentThreadId()) {
        (void)blood_ui_win_host_lease_release(acquired_lease);
        return owner_thread != GetCurrentThreadId() ? kWrongThread : kHostUnavailable;
    }

    DWORD process_id = 0;
    const DWORD hwnd_thread = GetWindowThreadProcessId(parent, &process_id);
    if (process_id != GetCurrentProcessId() || hwnd_thread != owner_thread) {
        (void)blood_ui_win_host_lease_release(acquired_lease);
        return kHostUnavailable;
    }

    RECT client{};
    if (!GetClientRect(parent, &client) ||
        client.right <= client.left || client.bottom <= client.top) {
        (void)blood_ui_win_host_lease_release(acquired_lease);
        return kHostUnavailable;
    }

    std::shared_ptr<View> view;
    uint64_t handle = 0;
    bool inserted = false;
    bool pending_counted = false;
    try {
    view = std::make_shared<View>();
    view->parent = parent;
    view->owner_thread = owner_thread;
    view->host_lease = acquired_lease;
    view->parent_subclass_id = reinterpret_cast<UINT_PTR>(view.get());
    acquired_lease = 0;

    handle = g_next_handle.fetch_add(1, std::memory_order_relaxed);
    if (handle == 0) handle = g_next_handle.fetch_add(1, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(g_views_mutex);
        inserted = g_views.emplace(handle, view).second;
    }
    if (!inserted) {
        // Releasing the lease can synchronously finish a deferred Window.close().
        // Never run that teardown while holding the adapter's global view registry lock.
        view->closing = true;
        (void)close_com_objects(*view);
        return kComFailure;
    }

    g_pending_callbacks.fetch_add(1, std::memory_order_relaxed);
    pending_counted = true;
    HRESULT call_hr = E_FAIL;
    bool fail_environment_call = false;
#ifdef BLOOD_WEBVIEW2_TESTING
    fail_environment_call = g_fail_next_environment_call.exchange(false, std::memory_order_acq_rel);
#endif
    if (!fail_environment_call) {
    call_hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, nullptr, nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [view](HRESULT hr, ICoreWebView2Environment* environment) -> HRESULT {
                PendingCallback pending;
                if (view->closing) return S_OK;
#ifdef BLOOD_WEBVIEW2_TESTING
                if (g_fail_next_environment_callback.exchange(false, std::memory_order_acq_rel)) {
                    fail_view(view, E_FAIL);
                    return S_OK;
                }
#endif
                if (!IsWindow(view->parent)) {
                    fail_view(view, HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE));
                    return S_OK;
                }
                if (FAILED(hr) || !environment) {
                    fail_view(view, FAILED(hr) ? hr : E_POINTER);
                    return S_OK;
                }

                view->environment = environment;
                view->state = kStateControllerPending;
                g_pending_callbacks.fetch_add(1, std::memory_order_relaxed);
                HRESULT controller_call = E_FAIL;
                bool fail_controller_call = false;
#ifdef BLOOD_WEBVIEW2_TESTING
                fail_controller_call = g_fail_next_controller_call.exchange(false, std::memory_order_acq_rel);
#endif
                if (!fail_controller_call) {
                controller_call = view->environment->CreateCoreWebView2Controller(
                    view->parent,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [view](HRESULT controller_hr, ICoreWebView2Controller* controller) -> HRESULT {
                            PendingCallback pending;
                            if (view->closing) {
                                if (controller) (void)controller->Close();
                                return S_OK;
                            }
                            if (!IsWindow(view->parent)) {
                                if (controller) (void)controller->Close();
                                fail_view(view, HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE));
                                return S_OK;
                            }
#ifdef BLOOD_WEBVIEW2_TESTING
                            if (g_fail_next_controller_callback.exchange(false, std::memory_order_acq_rel)) {
                                if (controller) (void)controller->Close();
                                fail_view(view, E_FAIL);
                                return S_OK;
                            }
#endif
                            if (FAILED(controller_hr) || !controller) {
                                fail_view(view, FAILED(controller_hr) ? controller_hr : E_POINTER);
                                return S_OK;
                            }

                            view->controller = controller;
                            HWND actual_parent = nullptr;
                            HRESULT hr = view->controller->get_ParentWindow(&actual_parent);
                            if (FAILED(hr) || actual_parent != view->parent) {
                                fail_view(view, FAILED(hr) ? hr : E_UNEXPECTED);
                                close_com_objects(*view);
                                return S_OK;
                            }

                            hr = view->controller->get_CoreWebView2(&view->webview);
                            if (FAILED(hr) || !view->webview) {
                                fail_view(view, FAILED(hr) ? hr : E_POINTER);
                                close_com_objects(*view);
                                return S_OK;
                            }

                            hr = sync_bounds(*view);
                            if (FAILED(hr)) {
                                fail_view(view, hr);
                                close_com_objects(*view);
                                return S_OK;
                            }
                            if (!SetWindowSubclass(
                                    view->parent, parent_subclass_proc, view->parent_subclass_id,
                                    reinterpret_cast<DWORD_PTR>(view.get()))) {
                                fail_view(view, HRESULT_FROM_WIN32(GetLastError()));
                                close_com_objects(*view);
                                return S_OK;
                            }
                            view->has_parent_subclass = true;

                            hr = view->webview->add_NavigationCompleted(
                                Callback<ICoreWebView2NavigationCompletedEventHandler>(
                                    [view](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                                        BOOL success = FALSE;
                                        const HRESULT read_hr = args->get_IsSuccess(&success);
                                        ++view->navigation_count;
                                        view->navigation_error = FAILED(read_hr) ? read_hr : (success ? S_OK : E_FAIL);
                                        return S_OK;
                                    }).Get(), &view->navigation_token);
                            if (FAILED(hr)) {
                                fail_view(view, hr);
                                close_com_objects(*view);
                                return S_OK;
                            }
                            view->has_navigation_token = true;
                            hr = view->controller->put_IsVisible(TRUE);
                            if (FAILED(hr)) {
                                fail_view(view, hr);
                                close_com_objects(*view);
                                return S_OK;
                            }
                            view->state = kStateReady;
                            view->error = S_OK;
                            return S_OK;
                        }).Get());
                }
                if (FAILED(controller_call)) {
                    g_pending_callbacks.fetch_sub(1, std::memory_order_relaxed);
                    fail_view(view, controller_call);
                }
                return S_OK;
            }).Get());
    }

    if (FAILED(call_hr)) {
        g_pending_callbacks.fetch_sub(1, std::memory_order_relaxed);
        pending_counted = false;
        {
            std::lock_guard<std::mutex> lock(g_views_mutex);
            g_views.erase(handle);
            inserted = false;
        }
        view->closing = true;
        (void)close_com_objects(*view);
        return kComFailure;
    }

    *out_view = handle;
    return kOk;
    } catch (...) {
        if (pending_counted) g_pending_callbacks.fetch_sub(1, std::memory_order_relaxed);
        try {
            if (inserted) {
                std::lock_guard<std::mutex> lock(g_views_mutex);
                g_views.erase(handle);
            }
        } catch (...) {}
        try {
            if (view) {
                view->closing = true;
                (void)close_com_objects(*view);
            }
        } catch (...) {}
        if (acquired_lease != 0) {
            (void)blood_ui_win_host_lease_release(acquired_lease);
            acquired_lease = 0;
        }
        *out_view = 0;
        return kComFailure;
    }
}

extern "C" int32_t bw2_ui_view_get_state(
    uint64_t handle, int32_t* out_state, int32_t* out_hresult) try {
    if (!out_state || !out_hresult) return kInvalidArgument;
    auto view = find_view(handle);
    const int32_t owner = check_owner(view);
    if (owner != kOk) return owner;
    *out_state = view->state;
    *out_hresult = static_cast<int32_t>(view->error);
    return kOk;
} catch (...) {
    return kComFailure;
}

extern "C" int32_t bw2_ui_view_resize_to_client(uint64_t handle) try {
    auto view = find_view(handle);
    const int32_t owner = check_owner(view);
    if (owner != kOk) return owner;
    if (view->closing) return kInvalidHandle;
    if (view->state != kStateReady || !view->controller) return kNotReady;
    if (!IsWindow(view->parent)) return kHostUnavailable;
    const HRESULT hr = sync_bounds(*view);
    if (FAILED(hr)) {
        view->error = hr;
        return kComFailure;
    }
    return kOk;
} catch (...) {
    return kComFailure;
}

extern "C" int32_t bw2_ui_view_verify_visible(uint64_t handle) try {
    auto view = find_view(handle);
    const int32_t owner = check_owner(view);
    if (owner != kOk) return owner;
    if (view->closing) return kInvalidHandle;
    if (view->state != kStateReady || !view->controller) return kNotReady;
    BOOL controller_visible = FALSE;
    const HRESULT hr = view->controller->get_IsVisible(&controller_visible);
    if (FAILED(hr)) return kComFailure;
    return IsWindow(view->parent) && IsWindowVisible(view->parent) && controller_visible
        ? kOk : kHostUnavailable;
} catch (...) {
    return kComFailure;
}

extern "C" int32_t bw2_ui_view_test_dpi(uint64_t handle) try {
    auto view = find_view(handle);
    const int32_t owner = check_owner(view);
    if (owner != kOk) return owner;
    if (view->state != kStateReady || !view->controller || !view->parent) return kNotReady;
    const UINT dpi = GetDpiForWindow(view->parent);
    if (dpi == 0) return kHostUnavailable;
    RECT suggested{};
    if (!GetWindowRect(view->parent, &suggested)) return kHostUnavailable;
    (void)SendMessageW(
        view->parent, WM_DPICHANGED, MAKELONG(dpi, dpi),
        reinterpret_cast<LPARAM>(&suggested));
    return bw2_ui_view_verify_bounds(handle);
} catch (...) {
    return kComFailure;
}

extern "C" int32_t bw2_ui_view_verify_bounds(uint64_t handle) try {
    auto view = find_view(handle);
    const int32_t owner = check_owner(view);
    if (owner != kOk) return owner;
    if (view->closing) return kInvalidHandle;
    if (view->state != kStateReady || !view->controller) return kNotReady;
    RECT client{}, actual{};
    if (!GetClientRect(view->parent, &client) ||
        client.right - client.left <= 48 || client.bottom - client.top <= 48) return kHostUnavailable;
    RECT expected{24, 24, client.right - 24, client.bottom - 24};
    const HRESULT hr = view->controller->get_Bounds(&actual);
    if (FAILED(hr)) return kComFailure;
    return actual.left == expected.left && actual.top == expected.top &&
        actual.right == expected.right && actual.bottom == expected.bottom
        ? kOk : kHostUnavailable;
} catch (...) {
    return kComFailure;
}

extern "C" int32_t bw2_ui_view_navigate_smoke(uint64_t handle) try {
    auto view = find_view(handle);
    const int32_t owner = check_owner(view);
    if (owner != kOk) return owner;
    if (view->closing) return kInvalidHandle;
    if (view->state != kStateReady || !view->webview) return kNotReady;
    view->navigation_error = E_PENDING;
    const HRESULT hr = view->webview->NavigateToString(kSmokeHtml);
    if (FAILED(hr)) {
        view->navigation_error = hr;
        return kComFailure;
    }
    return kOk;
} catch (...) {
    return kComFailure;
}

extern "C" int32_t bw2_ui_view_get_navigation(
    uint64_t handle, uint64_t* out_count, int32_t* out_hresult) try {
    if (!out_count || !out_hresult) return kInvalidArgument;
    auto view = find_view(handle);
    const int32_t owner = check_owner(view);
    if (owner != kOk) return owner;
    *out_count = view->navigation_count;
    *out_hresult = static_cast<int32_t>(view->navigation_error);
    return kOk;
} catch (...) {
    return kComFailure;
}

extern "C" int32_t bw2_ui_view_close(uint64_t handle) try {
    if (handle == 0) return kInvalidArgument;
    std::shared_ptr<View> view;
    {
        std::lock_guard<std::mutex> lock(g_views_mutex);
        const auto it = g_views.find(handle);
        if (it == g_views.end()) return kInvalidHandle;
        view = it->second;
        if (view->owner_thread != GetCurrentThreadId()) return kWrongThread;
        g_views.erase(it);
    }
    view->closing = true;
    if (!close_com_objects(*view)) {
        std::lock_guard<std::mutex> lock(g_views_mutex);
        g_views.emplace(handle, view);
        return kComFailure;
    }
    view->state = kStateFailed;
    view->error = HRESULT_FROM_WIN32(ERROR_CANCELLED);
    view->parent = nullptr;
    return kOk;
} catch (...) {
    return kComFailure;
}

extern "C" int32_t bw2_ui_pending_callbacks(void) {
    return g_pending_callbacks.load(std::memory_order_relaxed);
}

extern "C" void bw2_ui_test_record(uint32_t test_id, int32_t passed) {
    static const char* labels[] = {
        "pkg/ui window creation and opaque host token",
        "reject null and stale pkg/ui host tokens",
        "reject non-owner STA and MTA calls",
        "cancel async initialization and drain callbacks",
        "create WebView2 controller on pkg/ui STA",
        "visible child controller in pkg/ui HWND",
        "resize child bounds to pkg/ui client area",
        "deliver local navigation completion on pkg/ui message pump",
        "reject cross-thread close without destroying controller",
        "detach WebView2 before pkg/ui destroys parent HWND",
        "headless pkg/ui windows expose no attachable HWND",
        "WebView2 child bounds remain synchronized through WM_DPICHANGED",
        "repeated pkg/ui WebView2 attach/resize/detach cycles",
        "public pkg/ui lease: allocation failure, foreign-thread acquire/release, multi-lease, duplicate/stale rejection and 256-cycle stress",
        "deferred pkg/ui parent close waits for final independent lease release",
        "WebView2 host lease pins parent through async attach and inert late callback after parent close",
        "two simultaneous WebView2 views retain independent leases and survive sibling close",
        "reused pkg/ui host slot increments generation and rejects prior token",
        "synchronous and asynchronous environment/controller failures release leases and drain callbacks"
    };
    if (test_id >= sizeof(labels) / sizeof(labels[0])) return;
    std::printf("[pkg/ui %s] %s\n", passed ? "PASS" : "FAIL", labels[test_id]);
    std::fflush(stdout);
}


namespace {
struct LeaseReleaseProbe {
    BloodUiWinHostLease lease = 0;
    BloodUiWinHostLeaseResult result = BLOOD_UI_WIN_HOST_LEASE_INVALID_LEASE;
};
struct LeaseAcquireProbe {
    uint64_t host_token = 0;
    BloodUiWinHostLease lease = 0;
    void* hwnd = nullptr;
    uint32_t owner_thread = 0;
    BloodUiWinHostLeaseResult result = BLOOD_UI_WIN_HOST_LEASE_INVALID_HOST;
};

DWORD WINAPI lease_release_probe_proc(void* raw) {
    auto* probe = static_cast<LeaseReleaseProbe*>(raw);
    probe->result = blood_ui_win_host_lease_release(probe->lease);
    return 0;
}
DWORD WINAPI lease_acquire_probe_proc(void* raw) {
    auto* probe = static_cast<LeaseAcquireProbe*>(raw);
    probe->result = blood_ui_win_host_lease_acquire(
        probe->host_token, &probe->lease, &probe->hwnd, &probe->owner_thread);
    return 0;
}
} // namespace

extern "C" int32_t bw2_ui_test_host_lease_contract(uint64_t host_token) try {
    if (host_token == 0) return kInvalidArgument;

    BloodUiWinHostLease zeroed_lease = 99;
    void* zeroed_hwnd = reinterpret_cast<void*>(static_cast<uintptr_t>(1));
    uint32_t zeroed_tid = 99;
    const auto zero_result = blood_ui_win_host_lease_acquire(
        0, &zeroed_lease, &zeroed_hwnd, &zeroed_tid);
    if (zero_result != BLOOD_UI_WIN_HOST_LEASE_INVALID_HOST ||
        zeroed_lease != 0 || zeroed_hwnd != nullptr || zeroed_tid != 0) return kComFailure;
    if (blood_ui_win_host_lease_acquire(host_token, nullptr, &zeroed_hwnd, &zeroed_tid)
            != BLOOD_UI_WIN_HOST_LEASE_INVALID_ARGUMENT ||
        zeroed_hwnd != nullptr || zeroed_tid != 0) return kComFailure;
    zeroed_lease = 99;
    zeroed_tid = 99;
    if (blood_ui_win_host_lease_acquire(host_token, &zeroed_lease, nullptr, &zeroed_tid)
            != BLOOD_UI_WIN_HOST_LEASE_INVALID_ARGUMENT ||
        zeroed_lease != 0 || zeroed_tid != 0) return kComFailure;
    zeroed_lease = 99;
    zeroed_hwnd = reinterpret_cast<void*>(static_cast<uintptr_t>(1));
    if (blood_ui_win_host_lease_acquire(host_token, &zeroed_lease, &zeroed_hwnd, nullptr)
            != BLOOD_UI_WIN_HOST_LEASE_INVALID_ARGUMENT ||
        zeroed_lease != 0 || zeroed_hwnd != nullptr) return kComFailure;
    if (blood_ui_win_host_lease_release(0) != BLOOD_UI_WIN_HOST_LEASE_INVALID_LEASE)
        return kComFailure;

#ifdef BLOOD_WEBVIEW2_TESTING
    blood_ui_win_host_lease_test_fail_next_alloc();
    BloodUiWinHostLease allocation_lease = 99;
    void* allocation_hwnd = reinterpret_cast<void*>(static_cast<uintptr_t>(1));
    uint32_t allocation_tid = 99;
    const auto allocation_result = blood_ui_win_host_lease_acquire(
        host_token, &allocation_lease, &allocation_hwnd, &allocation_tid);
    if (allocation_result != BLOOD_UI_WIN_HOST_LEASE_OUT_OF_MEMORY ||
        allocation_lease != 0 || allocation_hwnd != nullptr || allocation_tid != 0)
        return kComFailure;
#endif

    BloodUiWinHostLease first = 0, second = 0;
    void* first_hwnd = nullptr;
    void* second_hwnd = nullptr;
    uint32_t first_tid = 0, second_tid = 0;
    if (blood_ui_win_host_lease_acquire(host_token, &first, &first_hwnd, &first_tid)
            != BLOOD_UI_WIN_HOST_LEASE_OK ||
        blood_ui_win_host_lease_acquire(host_token, &second, &second_hwnd, &second_tid)
            != BLOOD_UI_WIN_HOST_LEASE_OK) {
        if (first) (void)blood_ui_win_host_lease_release(first);
        if (second) (void)blood_ui_win_host_lease_release(second);
        return kComFailure;
    }
    if (first == 0 || second == 0 || first == second ||
        first_hwnd == nullptr || first_hwnd != second_hwnd ||
        first_tid != GetCurrentThreadId() || second_tid != first_tid ||
        !IsWindow(static_cast<HWND>(first_hwnd))) {
        (void)blood_ui_win_host_lease_release(second);
        (void)blood_ui_win_host_lease_release(first);
        return kComFailure;
    }

    LeaseAcquireProbe acquire_probe{};
    acquire_probe.host_token = host_token;
    HANDLE acquire_thread = CreateThread(nullptr, 0, lease_acquire_probe_proc, &acquire_probe, 0, nullptr);
    if (!acquire_thread) {
        (void)blood_ui_win_host_lease_release(second);
        (void)blood_ui_win_host_lease_release(first);
        return kComFailure;
    }
    DWORD acquire_wait = WaitForSingleObject(acquire_thread, 5000);
    if (acquire_wait == WAIT_TIMEOUT) acquire_wait = WaitForSingleObject(acquire_thread, INFINITE);
    CloseHandle(acquire_thread);
    if (acquire_wait != WAIT_OBJECT_0 ||
        acquire_probe.result != BLOOD_UI_WIN_HOST_LEASE_WRONG_THREAD ||
        acquire_probe.lease != 0 || acquire_probe.hwnd != nullptr ||
        acquire_probe.owner_thread != 0) {
        (void)blood_ui_win_host_lease_release(second);
        (void)blood_ui_win_host_lease_release(first);
        return kComFailure;
    }

    LeaseReleaseProbe probe{first};
    HANDLE thread = CreateThread(nullptr, 0, lease_release_probe_proc, &probe, 0, nullptr);
    if (!thread) {
        (void)blood_ui_win_host_lease_release(second);
        (void)blood_ui_win_host_lease_release(first);
        return kComFailure;
    }
    DWORD wait = WaitForSingleObject(thread, 5000);
    if (wait == WAIT_TIMEOUT) wait = WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    if (wait != WAIT_OBJECT_0 || probe.result != BLOOD_UI_WIN_HOST_LEASE_WRONG_THREAD) {
        (void)blood_ui_win_host_lease_release(second);
        (void)blood_ui_win_host_lease_release(first);
        return kComFailure;
    }

    if (blood_ui_win_host_lease_release(first) != BLOOD_UI_WIN_HOST_LEASE_OK ||
        blood_ui_win_host_lease_release(first) != BLOOD_UI_WIN_HOST_LEASE_INVALID_LEASE ||
        !IsWindow(static_cast<HWND>(second_hwnd))) {
        (void)blood_ui_win_host_lease_release(second);
        return kComFailure;
    }
    if (blood_ui_win_host_lease_release(second) != BLOOD_UI_WIN_HOST_LEASE_OK ||
        bw2_ui_host_is_live(host_token) != 1) return kComFailure;

    // Repeated acquire/release exercises registry insertion/removal and host-table
    // borrower accounting without retaining any HWND beyond its matching lease.
    for (uint32_t i = 0; i < 256u; ++i) {
        BloodUiWinHostLease stress_lease = 0;
        void* stress_hwnd = nullptr;
        uint32_t stress_tid = 0;
        if (blood_ui_win_host_lease_acquire(
                host_token, &stress_lease, &stress_hwnd, &stress_tid)
                != BLOOD_UI_WIN_HOST_LEASE_OK) return kComFailure;
        if (!stress_hwnd || stress_tid != GetCurrentThreadId()) {
            (void)blood_ui_win_host_lease_release(stress_lease);
            return kComFailure;
        }
        if (blood_ui_win_host_lease_release(stress_lease)
            != BLOOD_UI_WIN_HOST_LEASE_OK) return kComFailure;
    }

    BloodUiWinHostLease stale = 0;
    void* stale_hwnd = nullptr;
    uint32_t stale_tid = 0;
    const auto stale_result = blood_ui_win_host_lease_acquire(
        0xFFFFFFFFFFFFFFFFull, &stale, &stale_hwnd, &stale_tid);
    if (stale_result != BLOOD_UI_WIN_HOST_LEASE_INVALID_HOST ||
        stale != 0 || stale_hwnd != nullptr || stale_tid != 0) return kComFailure;

    return kOk;
} catch (...) {
    return kComFailure;
}


extern "C" int32_t bw2_ui_test_host_token_same_slot(uint64_t old_token, uint64_t new_token) {
    if (old_token == 0uLL || new_token == 0uLL || old_token == new_token) return 0;
    return (old_token & 0xFFFFFFFFuLL) == (new_token & 0xFFFFFFFFuLL) ? 1 : 0;
}

extern "C" int32_t bw2_ui_test_host_lease_status(uint64_t host_token) try {
    BloodUiWinHostLease lease = 0;
    void* hwnd = nullptr;
    uint32_t owner_thread = 0;
    const auto result = blood_ui_win_host_lease_acquire(
        host_token, &lease, &hwnd, &owner_thread);
    if (result == BLOOD_UI_WIN_HOST_LEASE_OK) {
        const auto released = blood_ui_win_host_lease_release(lease);
        if (released != BLOOD_UI_WIN_HOST_LEASE_OK)
            return static_cast<int32_t>(released);
    }
    return static_cast<int32_t>(result);
} catch (...) {
    return static_cast<int32_t>(BLOOD_UI_WIN_HOST_LEASE_OUT_OF_MEMORY);
}

extern "C" int32_t bw2_ui_test_lease_acquire(uint64_t host_token, uint64_t* out_lease) try {
    if (!out_lease) return kInvalidArgument;
    *out_lease = 0;
    BloodUiWinHostLease lease = 0;
    void* hwnd = nullptr;
    uint32_t owner_thread = 0;
    const auto result = blood_ui_win_host_lease_acquire(
        host_token, &lease, &hwnd, &owner_thread);
    if (result == BLOOD_UI_WIN_HOST_LEASE_WRONG_THREAD) return kWrongThread;
    if (result == BLOOD_UI_WIN_HOST_LEASE_OUT_OF_MEMORY) return kComFailure;
    if (result != BLOOD_UI_WIN_HOST_LEASE_OK) return kHostUnavailable;
    if (!hwnd || owner_thread != GetCurrentThreadId()) {
        (void)blood_ui_win_host_lease_release(lease);
        return kHostUnavailable;
    }
    bool inserted = false;
    try {
        {
            std::lock_guard<std::mutex> lock(g_test_leases_mutex);
            inserted = g_test_leases.emplace(
                lease, TestLeaseProbe{static_cast<HWND>(hwnd), static_cast<DWORD>(owner_thread)}).second;
        }
    } catch (...) {
        (void)blood_ui_win_host_lease_release(lease);
        return kComFailure;
    }
    if (!inserted) {
        // The final lease release may synchronously destroy the pkg/ui host.
        // Keep it outside the test registry lock just like production teardown.
        (void)blood_ui_win_host_lease_release(lease);
        return kComFailure;
    }
    *out_lease = lease;
    return kOk;
} catch (...) {
    return kComFailure;
}

extern "C" int32_t bw2_ui_test_lease_is_live(uint64_t lease) try {
    if (lease == 0) return 0;
    // The probe map is test-only and never returns the raw HWND through Blood FFI.
    std::lock_guard<std::mutex> lock(g_test_leases_mutex);
    const auto it = g_test_leases.find(lease);
    if (it == g_test_leases.end() || it->second.owner_thread != GetCurrentThreadId()) return 0;
    return it->second.hwnd && IsWindow(it->second.hwnd) ? 1 : 0;
} catch (...) {
    return 0;
}

extern "C" int32_t bw2_ui_test_lease_release(uint64_t lease) try {
    {
        std::lock_guard<std::mutex> lock(g_test_leases_mutex);
        const auto it = g_test_leases.find(lease);
        if (it == g_test_leases.end()) return kInvalidHandle;
        if (it->second.owner_thread != GetCurrentThreadId()) return kWrongThread;
    }
    const auto result = blood_ui_win_host_lease_release(lease);
    if (result == BLOOD_UI_WIN_HOST_LEASE_OK) {
        std::lock_guard<std::mutex> lock(g_test_leases_mutex);
        g_test_leases.erase(lease);
        return kOk;
    }
    if (result == BLOOD_UI_WIN_HOST_LEASE_WRONG_THREAD) return kWrongThread;
    return kInvalidHandle;
} catch (...) {
    return kComFailure;
}

extern "C" int32_t bw2_ui_host_is_live(uint64_t host_token) {
    if (host_token == 0) return 0;
    BloodUiWinHostLease lease = 0;
    void* raw_hwnd = nullptr;
    uint32_t owner_thread = 0;
    if (blood_ui_win_host_lease_acquire(host_token, &lease, &raw_hwnd, &owner_thread)
        != BLOOD_UI_WIN_HOST_LEASE_OK) return 0;
    const BOOL live = raw_hwnd && IsWindow(static_cast<HWND>(raw_hwnd));
    const BloodUiWinHostLeaseResult released = blood_ui_win_host_lease_release(lease);
    return live && released == BLOOD_UI_WIN_HOST_LEASE_OK ? 1 : 0;
}
