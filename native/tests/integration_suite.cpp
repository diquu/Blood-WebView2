#include "blood_webview2.h"
#include "ui_win_host_lease.h"

#include <windows.h>
#include <wrl.h>
#include <WebView2.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kTestWindowClass[] = L"BloodWebView2IntegrationWindow";

void pump_messages() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

LRESULT CALLBACK test_window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_CLOSE) {
        DestroyWindow(hwnd);
        return 0;
    }
    if (message == WM_DESTROY) return 0;
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

class IntegrationSuite {
public:
    int run() {
        std::printf("Blood WebView2 dynamic integration suite\n");
        if (!initialize_com()) { cleanup(); return finish(); }
        if (!create_host_window()) { cleanup(); return finish(); }
        if (!create_environment()) { cleanup(); return finish(); }
        if (!create_controller()) { cleanup(); return finish(); }

        test_navigation_and_script_matrix();
        test_web_message_roundtrips();
        test_controller_state_matrix();
        test_failure_contracts();
        test_reload_and_navigation_stress();
        test_event_unregistration();
        test_controller_lifecycle_stress();
        test_borrowed_hwnd_lifecycle();
        test_environment_lifecycle_stress();

        cleanup();
        return finish();
    }

private:
    int passed_ = 0;
    int failed_ = 0;
    bool com_initialized_ = false;
    HWND hwnd_ = nullptr;
    ComPtr<ICoreWebView2Environment> environment_;
    ComPtr<ICoreWebView2Controller> controller_;
    ComPtr<ICoreWebView2> webview_;
    EventRegistrationToken navigation_token_{};
    EventRegistrationToken navigation_starting_token_{};
    EventRegistrationToken content_loading_token_{};
    EventRegistrationToken message_token_{};
    bool has_navigation_token_ = false;
    bool has_navigation_starting_token_ = false;
    bool has_content_loading_token_ = false;
    bool has_message_token_ = false;
    int navigation_count_ = 0;
    int navigation_starting_count_ = 0;
    int content_loading_count_ = 0;
    HRESULT navigation_result_ = E_PENDING;
    std::vector<std::wstring> messages_;
    std::wstring last_message_source_;
    bool async_done_ = false;
    HRESULT async_result_ = E_PENDING;
    bool script_done_ = false;
    HRESULT script_result_hr_ = E_PENDING;
    std::wstring script_result_text_;

    void pump_for(DWORD duration_ms) {
        const auto deadline = std::chrono::steady_clock::now() +
            std::chrono::milliseconds(duration_ms);
        while (std::chrono::steady_clock::now() < deadline) {
            pump_messages();
            MsgWaitForMultipleObjectsEx(0, nullptr, 10, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
        pump_messages();
    }

    template <typename Predicate>
    bool wait_for(Predicate predicate, DWORD timeout_ms = 15000) {
        const auto deadline = std::chrono::steady_clock::now() +
            std::chrono::milliseconds(timeout_ms);
        while (std::chrono::steady_clock::now() < deadline) {
            pump_messages();
            if (predicate()) return true;
            MsgWaitForMultipleObjectsEx(0, nullptr, 10, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
        pump_messages();
        return predicate();
    }

    void record(const char* name, bool ok) {
        if (ok) {
            ++passed_;
            std::printf("[PASS] %s\n", name);
        } else {
            ++failed_;
            std::printf("[FAIL] %s\n", name);
        }
    }

    bool initialize_com() {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (FAILED(hr)) {
            record("STA COM initialization", false);
            return false;
        }
        com_initialized_ = true;
        record("STA COM initialization", true);
        return true;
    }

    bool create_host_window() {
        HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSW wc{};
        wc.lpfnWndProc = test_window_proc;
        wc.hInstance = instance;
        wc.lpszClassName = kTestWindowClass;
        RegisterClassW(&wc);
        hwnd_ = CreateWindowExW(
            0, kTestWindowClass, L"Blood WebView2 integration tests",
            WS_OVERLAPPEDWINDOW, 80, 80, 960, 720,
            nullptr, nullptr, instance, nullptr);
        record("Create hidden native host HWND", hwnd_ != nullptr);
        return hwnd_ != nullptr;
    }

    bool create_environment() {
        async_done_ = false;
        async_result_ = E_PENDING;
        const HRESULT call = CreateCoreWebView2EnvironmentWithOptions(
            nullptr, nullptr, nullptr,
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
                [this](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
                    async_result_ = hr;
                    if (SUCCEEDED(hr) && env) environment_ = env;
                    async_done_ = true;
                    return S_OK;
                }).Get());
        const bool ready = SUCCEEDED(call) && wait_for([this] { return async_done_; }, 30000);
        const bool ok = ready && SUCCEEDED(async_result_) && environment_.Get() != nullptr;
        record("Create WebView2 environment asynchronously", ok);
        if (ok) {
            LPWSTR runtime_version = nullptr;
            if (SUCCEEDED(environment_->get_BrowserVersionString(&runtime_version)) && runtime_version) {
                std::printf("WebView2 Runtime: %ls\n", runtime_version);
                CoTaskMemFree(runtime_version);
            }
        }
        return ok;
    }

    bool create_controller() {
        async_done_ = false;
        async_result_ = E_PENDING;
        const HRESULT call = environment_->CreateCoreWebView2Controller(
            hwnd_,
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [this](HRESULT hr, ICoreWebView2Controller* controller) -> HRESULT {
                    async_result_ = hr;
                    if (SUCCEEDED(hr) && controller) {
                        controller_ = controller;
                        controller_->get_CoreWebView2(&webview_);
                    }
                    async_done_ = true;
                    return S_OK;
                }).Get());
        const bool ready = SUCCEEDED(call) && wait_for([this] { return async_done_; }, 30000);
        const bool ok = ready && SUCCEEDED(async_result_) &&
            controller_.Get() != nullptr && webview_.Get() != nullptr;
        record("Create WebView2 controller and CoreWebView2", ok);
        if (!ok) return false;

        RECT bounds{0, 0, 960, 720};
        const bool bounds_ok = SUCCEEDED(controller_->put_Bounds(bounds));
        record("Set initial controller bounds", bounds_ok);

        const HRESULT nav_hr = webview_->add_NavigationCompleted(
            Callback<ICoreWebView2NavigationCompletedEventHandler>(
                [this](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                    BOOL success = FALSE;
                    args->get_IsSuccess(&success);
                    navigation_result_ = success ? S_OK : E_FAIL;
                    ++navigation_count_;
                    return S_OK;
                }).Get(), &navigation_token_);
        has_navigation_token_ = SUCCEEDED(nav_hr);

        const HRESULT starting_hr = webview_->add_NavigationStarting(
            Callback<ICoreWebView2NavigationStartingEventHandler>(
                [this](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*) -> HRESULT {
                    ++navigation_starting_count_;
                    return S_OK;
                }).Get(), &navigation_starting_token_);
        has_navigation_starting_token_ = SUCCEEDED(starting_hr);

        const HRESULT content_hr = webview_->add_ContentLoading(
            Callback<ICoreWebView2ContentLoadingEventHandler>(
                [this](ICoreWebView2*, ICoreWebView2ContentLoadingEventArgs*) -> HRESULT {
                    ++content_loading_count_;
                    return S_OK;
                }).Get(), &content_loading_token_);
        has_content_loading_token_ = SUCCEEDED(content_hr);

        const HRESULT msg_hr = webview_->add_WebMessageReceived(
            Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                [this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                    LPWSTR raw = nullptr;
                    const HRESULT string_hr = args->TryGetWebMessageAsString(&raw);
                    if (SUCCEEDED(string_hr) && raw) {
                        messages_.emplace_back(raw);
                        CoTaskMemFree(raw);
                    } else {
                        LPWSTR json = nullptr;
                        if (SUCCEEDED(args->get_WebMessageAsJson(&json)) && json) {
                            messages_.emplace_back(json);
                            CoTaskMemFree(json);
                        }
                    }
                    LPWSTR source = nullptr;
                    if (SUCCEEDED(args->get_Source(&source)) && source) {
                        last_message_source_ = source;
                        CoTaskMemFree(source);
                    }
                    return S_OK;
                }).Get(), &message_token_);
        has_message_token_ = SUCCEEDED(msg_hr);
        const bool events_ok = has_navigation_token_ && has_navigation_starting_token_ &&
            has_content_loading_token_ && has_message_token_;
        record("Register NavigationStarting, ContentLoading, NavigationCompleted and WebMessageReceived", events_ok);
        return bounds_ok && events_ok;
    }

    bool navigate_html(const std::wstring& html, int expected_increment = 1) {
        const int before = navigation_count_;
        const HRESULT hr = webview_->NavigateToString(html.c_str());
        if (FAILED(hr)) return false;
        return wait_for([&] { return navigation_count_ >= before + expected_increment; }) &&
            SUCCEEDED(navigation_result_);
    }

    bool execute_script(const std::wstring& script, std::wstring& result_text) {
        script_done_ = false;
        script_result_hr_ = E_PENDING;
        script_result_text_.clear();
        const HRESULT call = webview_->ExecuteScript(
            script.c_str(),
            Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
                [this](HRESULT hr, LPCWSTR json) -> HRESULT {
                    script_result_hr_ = hr;
                    script_result_text_ = json ? json : L"";
                    script_done_ = true;
                    return S_OK;
                }).Get());
        const bool completed = SUCCEEDED(call) && wait_for([this] { return script_done_; });
        if (!completed || FAILED(script_result_hr_)) return false;
        result_text = script_result_text_;
        return true;
    }

    bool wait_for_message(std::size_t old_count, const std::wstring& expected) {
        return wait_for([&] {
            if (messages_.size() <= old_count) return false;
            return std::find(messages_.begin() + static_cast<std::ptrdiff_t>(old_count),
                messages_.end(), expected) != messages_.end();
        });
    }

    void test_navigation_and_script_matrix() {
        const std::wstring bridge =
            L"<html><head><title>Blood WebView2 test</title></head>"
            L"<body><main id='app' data-case='initial'>ready</main>"
            L"<script>window.chrome.webview.addEventListener('message',"
            L"e=>window.chrome.webview.postMessage(String(e.data)));</script>"
            L"</body></html>";
        const int starting_before = navigation_starting_count_;
        const int content_before = content_loading_count_;
        const bool first_navigation = navigate_html(bridge);
        record("NavigateToString and receive NavigationCompleted", first_navigation);
        record("NavigationStarting and ContentLoading event delivery",
            first_navigation && navigation_starting_count_ > starting_before &&
            content_loading_count_ > content_before);

        UINT32 browser_pid = 0;
        LPWSTR source = nullptr;
        LPWSTR document_title = nullptr;
        const bool metadata_ok =
            SUCCEEDED(webview_->get_BrowserProcessId(&browser_pid)) && browser_pid != 0 &&
            SUCCEEDED(webview_->get_Source(&source)) && source != nullptr &&
            SUCCEEDED(webview_->get_DocumentTitle(&document_title)) && document_title != nullptr &&
            std::wstring(document_title) == L"Blood WebView2 test";
        if (source) CoTaskMemFree(source);
        if (document_title) CoTaskMemFree(document_title);
        record("Read browser process ID, source URI and document title", metadata_ok);

        struct ScriptCase { const char* name; const wchar_t* script; const wchar_t* expected; };
        const ScriptCase cases[] = {
            { "document title", L"document.title", L"\"Blood WebView2 test\"" },
            { "DOM text", L"document.getElementById('app').textContent", L"\"ready\"" },
            { "DOM dataset", L"document.getElementById('app').dataset.case", L"\"initial\"" },
            { "JavaScript arithmetic", L"6 * 7", L"42" },
            { "JavaScript Unicode", L"'Blood-λ-世界-🚀'", L"\"Blood-λ-世界-🚀\"" },
            { "JavaScript JSON value", L"JSON.stringify({ok:true,n:3})", L"\"{\\\"ok\\\":true,\\\"n\\\":3}\"" }
        };

        for (const auto& item : cases) {
            std::wstring value;
            const bool executed = execute_script(item.script, value);
            record(item.name, executed && value == item.expected);
        }

        bool all_dynamic_pages = true;
        for (int i = 0; i < 8; ++i) {
            const std::wstring marker = L"cycle-" + std::to_wstring(i);
            const std::wstring html =
                L"<html><head><title>" + marker +
                L"</title></head><body data-cycle='" + std::to_wstring(i) +
                L"'>" + marker + L"</body></html>";
            if (!navigate_html(html)) {
                all_dynamic_pages = false;
                break;
            }
            std::wstring title;
            if (!execute_script(L"document.title", title) ||
                title != L"\"" + marker + L"\"") {
                all_dynamic_pages = false;
                break;
            }
        }
        record("Eight dynamic HTML navigation and DOM verification cycles", all_dynamic_pages);

        bool script_matrix_ok = true;
        for (int i = 1; i <= 32; ++i) {
            const std::wstring n = std::to_wstring(i);
            const std::wstring script = L"String((" + n + L") * (" + n + L"))";
            const std::wstring expected = L"\"" + std::to_wstring(i * i) + L"\"";
            std::wstring value;
            if (!execute_script(script, value) || value != expected) {
                script_matrix_ok = false;
                break;
            }
        }
        record("Thirty-two parameterized JavaScript evaluation cases", script_matrix_ok);

        const std::wstring large_body(128 * 1024, L'z');
        const std::wstring large_html =
            L"<html><body><pre id='bulk'>" + large_body + L"</pre></body></html>";
        std::wstring large_length;
        const bool large_document_ok = navigate_html(large_html) &&
            execute_script(L"String(document.getElementById('bulk').textContent.length)", large_length) &&
            large_length == L"\"131072\"";
        record("Navigate and inspect a 128-Ki-character local HTML document", large_document_ok);
    }

    void test_web_message_roundtrips() {
        const std::wstring html =
            L"<html><body><script>"
            L"window.chrome.webview.addEventListener('message',e=>"
            L"window.chrome.webview.postMessage(String(e.data)));"
            L"</script>message bridge</body></html>";
        const bool page_ready = navigate_html(html);
        record("Prepare local page for bidirectional messaging", page_ready);
        if (!page_ready) return;

        const std::vector<std::wstring> payloads = {
            L"", L"x", L"short-message", L"unicode-λ-世界-🚀",
            std::wstring(32, L'a'), std::wstring(1024, L'b'), std::wstring(16384, L'c')
        };
        bool all_roundtrips = true;
        for (const auto& payload : payloads) {
            const std::size_t before = messages_.size();
            if (FAILED(webview_->PostWebMessageAsString(payload.c_str())) ||
                !wait_for_message(before, payload)) {
                all_roundtrips = false;
                break;
            }
        }
        record("Seven host-to-page-to-host message roundtrips (empty, short, Unicode, 32 B, 1 KiB, 16 KiB)", all_roundtrips);

        const std::size_t before = messages_.size();
        std::wstring script_result;
        const bool sent = execute_script(
            L"window.chrome.webview.postMessage('page-to-host-dynamic')", script_result);
        const bool received = sent && wait_for_message(before, L"page-to-host-dynamic");
        record("Page-to-host message delivery from ExecuteScript", received);

        const std::size_t json_before = messages_.size();
        std::wstring json_script_result;
        const bool json_response_script = execute_script(
            L"window.chrome.webview.addEventListener('message',e=>{"
            L"if(typeof e.data==='object' && e.data.kind==='json'){"
            L"window.chrome.webview.postMessage('json:'+String(e.data.value));}});"
            L"true", json_script_result);
        const bool json_sent = json_response_script &&
            SUCCEEDED(webview_->PostWebMessageAsJson(L"{\"kind\":\"json\",\"value\":27}"));
        const bool json_roundtrip = json_sent && wait_for_message(json_before, L"json:27");
        record("JSON object host-to-page message and typed page response", json_roundtrip);

        const std::size_t burst_before = messages_.size();
        bool burst_sent = true;
        constexpr int kBurstMessages = 48;
        for (int i = 0; i < kBurstMessages; ++i) {
            const std::wstring value = L"burst-" + std::to_wstring(i);
            if (FAILED(webview_->PostWebMessageAsString(value.c_str()))) {
                burst_sent = false;
                break;
            }
        }
        const bool burst_received = burst_sent && wait_for([&] {
            return messages_.size() >= burst_before + kBurstMessages;
        }, 15000);
        bool burst_ordered = burst_received;
        if (burst_ordered) {
            for (int i = 0; i < kBurstMessages; ++i) {
                if (messages_[burst_before + static_cast<std::size_t>(i)] !=
                    L"burst-" + std::to_wstring(i)) {
                    burst_ordered = false;
                    break;
                }
            }
        }
        record("Forty-eight ordered host/page/host messages without loss", burst_ordered);

        bool source_available = !last_message_source_.empty();
        record("WebMessageReceived exposes message source URI", source_available);
    }

    void test_controller_state_matrix() {
        bool visibility_ok = true;
        for (int i = 0; i < 6; ++i) {
            const BOOL wanted = (i % 2) ? TRUE : FALSE;
            BOOL actual = !wanted;
            if (FAILED(controller_->put_IsVisible(wanted)) ||
                FAILED(controller_->get_IsVisible(&actual)) || actual != wanted) {
                visibility_ok = false;
                break;
            }
        }
        record("Six visibility transitions with read-back verification", visibility_ok);
        controller_->put_IsVisible(TRUE);

        bool bounds_ok = true;
        for (int i = 0; i < 6; ++i) {
            const LONG width = 640 + i * 73;
            const LONG height = 480 + i * 41;
            RECT wanted{0, 0, width, height};
            RECT actual{};
            if (FAILED(controller_->put_Bounds(wanted)) ||
                FAILED(controller_->get_Bounds(&actual)) ||
                actual.left != wanted.left || actual.top != wanted.top ||
                actual.right != wanted.right || actual.bottom != wanted.bottom) {
                bounds_ok = false;
                break;
            }
        }
        record("Six controller bounds changes with exact read-back", bounds_ok);

        bool zoom_ok = true;
        const double zooms[] = {0.8, 1.0, 1.25, 1.5, 2.0};
        for (double wanted : zooms) {
            double actual = 0.0;
            if (FAILED(controller_->put_ZoomFactor(wanted)) ||
                FAILED(controller_->get_ZoomFactor(&actual)) ||
                std::fabs(actual - wanted) > 0.001) {
                zoom_ok = false;
                break;
            }
        }
        record("Five zoom-factor changes with read-back verification", zoom_ok);
        controller_->put_ZoomFactor(1.0);
    }

    void test_failure_contracts() {
        const HRESULT null_html = webview_->NavigateToString(nullptr);
        record("Reject null HTML navigation input", null_html == E_INVALIDARG);

        const HRESULT zero_zoom = controller_->put_ZoomFactor(0.0);
        record("Reject non-positive zoom factor", zero_zoom == E_INVALIDARG);
        controller_->put_ZoomFactor(1.0);
    }

    void test_reload_and_navigation_stress() {
        const bool initial = navigate_html(
            L"<html><head><title>reload-test</title></head><body>stable</body></html>");
        bool reload_ok = initial;
        for (int i = 0; i < 3 && reload_ok; ++i) {
            const int before = navigation_count_;
            const HRESULT hr = webview_->Reload();
            reload_ok = SUCCEEDED(hr) &&
                wait_for([&] { return navigation_count_ > before; }) &&
                SUCCEEDED(navigation_result_);
        }
        record("Three WebView2 reload operations with completion events", reload_ok);

        bool navigation_ok = true;
        for (int i = 0; i < 5; ++i) {
            const std::wstring marker = L"stress-" + std::to_wstring(i);
            const std::wstring html = L"<html><head><title>" + marker +
                L"</title></head><body>" + marker + L"</body></html>";
            std::wstring title;
            if (!navigate_html(html) || !execute_script(L"document.title", title) ||
                title != L"\"" + marker + L"\"") {
                navigation_ok = false;
                break;
            }
        }
        record("Five additional navigation/script stress iterations", navigation_ok);
    }

    void test_event_unregistration() {
        if (!has_message_token_) {
            record("Remove WebMessageReceived event handler", false);
            return;
        }
        const HRESULT remove_hr = webview_->remove_WebMessageReceived(message_token_);
        has_message_token_ = false;
        const std::size_t before = messages_.size();
        std::wstring script_result;
        const bool execute_ok = execute_script(
            L"window.chrome.webview.postMessage('must-not-reach-removed-handler')",
            script_result);
        pump_for(250);
        const bool ok = SUCCEEDED(remove_hr) && execute_ok && messages_.size() == before;
        record("Unregister WebMessageReceived and verify no further callback", ok);
    }

    void close_controller() {
        if (has_message_token_ && webview_) {
            webview_->remove_WebMessageReceived(message_token_);
        }
        has_message_token_ = false;
        if (has_navigation_starting_token_ && webview_) {
            webview_->remove_NavigationStarting(navigation_starting_token_);
        }
        has_navigation_starting_token_ = false;
        if (has_content_loading_token_ && webview_) {
            webview_->remove_ContentLoading(content_loading_token_);
        }
        has_content_loading_token_ = false;
        if (has_navigation_token_ && webview_) {
            webview_->remove_NavigationCompleted(navigation_token_);
        }
        has_navigation_token_ = false;
        webview_.Reset();
        if (controller_) controller_->Close();
        controller_.Reset();
    }

    bool create_controller_silent() {
        async_done_ = false;
        async_result_ = E_PENDING;
        const HRESULT call = environment_->CreateCoreWebView2Controller(
            hwnd_,
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [this](HRESULT hr, ICoreWebView2Controller* controller) -> HRESULT {
                    async_result_ = hr;
                    if (SUCCEEDED(hr) && controller) {
                        controller_ = controller;
                        controller_->get_CoreWebView2(&webview_);
                    }
                    async_done_ = true;
                    return S_OK;
                }).Get());
        return SUCCEEDED(call) && wait_for([this] { return async_done_; }, 30000) &&
            SUCCEEDED(async_result_) && controller_.Get() != nullptr &&
            webview_.Get() != nullptr;
    }

    void test_controller_lifecycle_stress() {
        close_controller();
        bool cycles_ok = true;
        for (int i = 0; i < 4; ++i) {
            if (!create_controller_silent()) {
                cycles_ok = false;
                break;
            }
            EventRegistrationToken token{};
            const int nav_before = navigation_count_;
            const HRESULT event_hr = webview_->add_NavigationCompleted(
                Callback<ICoreWebView2NavigationCompletedEventHandler>(
                    [this](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                        BOOL success = FALSE;
                        args->get_IsSuccess(&success);
                        navigation_result_ = success ? S_OK : E_FAIL;
                        ++navigation_count_;
                        return S_OK;
                    }).Get(), &token);
                std::wstring html = L"<html><head><title>lifecycle-" +
                std::to_wstring(i) + L"</title></head><body>iteration</body></html>";
            const bool nav_started = SUCCEEDED(event_hr) &&
                SUCCEEDED(webview_->NavigateToString(html.c_str()));
            const bool nav_ok = nav_started &&
                wait_for([this, nav_before] { return navigation_count_ > nav_before; }, 15000) &&
                SUCCEEDED(navigation_result_);
            if (SUCCEEDED(event_hr)) webview_->remove_NavigationCompleted(token);
            if (!nav_ok) cycles_ok = false;
            close_controller();
            if (!cycles_ok) break;
        }
        record("Four controller create/navigate/close lifecycle cycles on one environment", cycles_ok);
    }


    void test_borrowed_hwnd_lifecycle() {
        // The host window belongs to this test (the caller), not WebView2.
        close_controller();

        HWND borrowed = CreateWindowExW(
            0, kTestWindowClass, L"Caller-owned borrowed WebView2 host",
            WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
            12, 18, 520, 360, hwnd_, nullptr, GetModuleHandleW(nullptr), nullptr);
        const bool created = borrowed != nullptr && IsWindow(borrowed);
        record("Create caller-owned child HWND for borrowed-host attachment", created);
        if (!created) {
            if (borrowed && IsWindow(borrowed)) DestroyWindow(borrowed);
            return;
        }

        DWORD host_process = 0;
        const DWORD host_thread = GetWindowThreadProcessId(borrowed, &host_process);
        const bool same_thread = host_thread == GetCurrentThreadId() &&
            host_process == GetCurrentProcessId();
        record("Borrowed HWND belongs to the current UI thread and process", same_thread);

        async_done_ = false;
        async_result_ = E_PENDING;
        const HRESULT create_call = environment_->CreateCoreWebView2Controller(
            borrowed,
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [this](HRESULT hr, ICoreWebView2Controller* controller) -> HRESULT {
                    async_result_ = hr;
                    if (SUCCEEDED(hr) && controller) {
                        controller_ = controller;
                        controller_->get_CoreWebView2(&webview_);
                    }
                    async_done_ = true;
                    return S_OK;
                }).Get());
        const bool created_controller = SUCCEEDED(create_call) &&
            wait_for([this] { return async_done_; }, 30000) &&
            SUCCEEDED(async_result_) && controller_ && webview_;
        record("Attach WebView2 controller to caller-owned HWND asynchronously", created_controller);

        bool bounds_ok = false;
        bool navigation_ok = false;
        EventRegistrationToken local_navigation_token{};
        bool has_local_navigation_token = false;
        if (created_controller) {
            RECT client{};
            GetClientRect(borrowed, &client);
            bounds_ok = SUCCEEDED(controller_->put_Bounds(client));
            RECT actual{};
            bounds_ok = bounds_ok && SUCCEEDED(controller_->get_Bounds(&actual)) &&
                actual.left == client.left && actual.top == client.top &&
                actual.right == client.right && actual.bottom == client.bottom;

            const HRESULT event_hr = webview_->add_NavigationCompleted(
                Callback<ICoreWebView2NavigationCompletedEventHandler>(
                    [this](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                        BOOL success = FALSE;
                        args->get_IsSuccess(&success);
                        navigation_result_ = success ? S_OK : E_FAIL;
                        ++navigation_count_;
                        return S_OK;
                    }).Get(), &local_navigation_token);
            has_local_navigation_token = SUCCEEDED(event_hr);
            const int before = navigation_count_;
            const HRESULT nav_hr = has_local_navigation_token
                ? webview_->NavigateToString(
                    L"<html><body><main id='borrowed-host'>attached</main></body></html>")
                : E_FAIL;
            navigation_ok = SUCCEEDED(nav_hr) &&
                wait_for([this, before] { return navigation_count_ > before; }, 15000) &&
                SUCCEEDED(navigation_result_);
            if (has_local_navigation_token) {
                webview_->remove_NavigationCompleted(local_navigation_token);
                has_local_navigation_token = false;
            }
        }
        record("Set and read back bounds relative to borrowed HWND client area", bounds_ok);
        record("Navigate local content inside borrowed HWND host", navigation_ok);

        close_controller();
        const bool survived = IsWindow(borrowed) != FALSE;
        record("WebView2 controller teardown leaves caller-owned HWND alive", survived);

        if (survived) {
            const bool caller_resize = SetWindowPos(
                borrowed, nullptr, 12, 18, 713, 427,
                SWP_NOZORDER | SWP_NOACTIVATE) != FALSE;
            RECT actual_client{};
            GetClientRect(borrowed, &actual_client);
            const bool resize_ok = caller_resize &&
                actual_client.right == 713 && actual_client.bottom == 427;
            record("Caller can resize borrowed HWND after WebView2 detach", resize_ok);
        } else {
            record("Caller can resize borrowed HWND after WebView2 detach", false);
        }

        // Only the caller destroys the borrowed host window.
        const bool caller_destroyed = DestroyWindow(borrowed) != FALSE;
        record("Caller remains responsible for borrowed HWND destruction", caller_destroyed);
    }

    void test_environment_lifecycle_stress() {
        bool cycles_ok = true;
        for (int i = 0; i < 2; ++i) {
            close_controller();
            environment_.Reset();
            if (!create_environment() || !create_controller_silent()) {
                cycles_ok = false;
                break;
            }
            EventRegistrationToken token{};
            const int nav_before = navigation_count_;
            const HRESULT event_hr = webview_->add_NavigationCompleted(
                Callback<ICoreWebView2NavigationCompletedEventHandler>(
                    [this](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                        BOOL success = FALSE;
                        args->get_IsSuccess(&success);
                        navigation_result_ = success ? S_OK : E_FAIL;
                        ++navigation_count_;
                        return S_OK;
                    }).Get(), &token);
            const std::wstring html = L"<html><body>environment-cycle-" +
                std::to_wstring(i) + L"</body></html>";
            const bool nav_ok = SUCCEEDED(event_hr) &&
                SUCCEEDED(webview_->NavigateToString(html.c_str())) &&
                wait_for([this, nav_before] { return navigation_count_ > nav_before; }, 15000) &&
                SUCCEEDED(navigation_result_);
            if (SUCCEEDED(event_hr)) webview_->remove_NavigationCompleted(token);
            close_controller();
            if (!nav_ok) {
                cycles_ok = false;
                break;
            }
        }
        record("Two WebView2 environment create/controller/navigate/dispose cycles", cycles_ok);
    }

    void cleanup() {
        close_controller();
        environment_.Reset();
        if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
        hwnd_ = nullptr;
        if (com_initialized_) {
            CoUninitialize();
            com_initialized_ = false;
        }
    }

    int finish() {
        std::printf("RESULT: %d passed, %d failed\n", passed_, failed_);
        return failed_ == 0 && passed_ > 0 ? 0 : 1;
    }
};

} // namespace

extern "C" int32_t bw2_run_integration_tests(void) try {
    // Keep callback context alive for the process lifetime even if a timed-out
    // WebView2 async operation completes during shutdown.
    static IntegrationSuite suite;
    return static_cast<int32_t>(suite.run());
} catch (...) {
    return 1;
}

namespace {
struct WrongThreadProbe {
    uint64_t host_token = 0;
    uint64_t view_handle = 0;
    int32_t result = BW2_E_COM_FAILURE;
    uint64_t returned_view = 0;
    bool use_mta = false;
    bool close_view = false;
};

DWORD WINAPI wrong_thread_probe_proc(void* raw) {
    auto* probe = static_cast<WrongThreadProbe*>(raw);
    const HRESULT init_hr = CoInitializeEx(
        nullptr, probe->use_mta ? COINIT_MULTITHREADED : COINIT_APARTMENTTHREADED);
    if (FAILED(init_hr)) {
        probe->result = BW2_E_NOT_STA;
        return 0;
    }
    probe->result = probe->close_view
        ? bw2_ui_view_close(probe->view_handle)
        : bw2_ui_view_create(probe->host_token, &probe->returned_view);
    if (probe->returned_view != 0) (void)bw2_ui_view_close(probe->returned_view);
    CoUninitialize();
    return 0;
}

int32_t run_wrong_thread_probe(WrongThreadProbe& probe) {
    HANDLE thread = CreateThread(nullptr, 0, wrong_thread_probe_proc, &probe, 0, nullptr);
    if (!thread) return BW2_E_COM_FAILURE;
    const DWORD wait = WaitForSingleObject(thread, 5000);
    CloseHandle(thread);
    if (wait != WAIT_OBJECT_0) return BW2_E_COM_FAILURE;
    return probe.result;
}
} // namespace

extern "C" int32_t bw2_test_ui_wrong_thread(uint64_t host_token) {
    if (host_token == 0) return BW2_E_INVALID_ARGUMENT;
    static WrongThreadProbe probe{};
    probe = WrongThreadProbe{host_token};
    const int32_t result = run_wrong_thread_probe(probe);
    return result == BW2_E_WRONG_THREAD && probe.returned_view == 0
        ? BW2_OK : BW2_E_COM_FAILURE;
}

extern "C" int32_t bw2_test_ui_wrong_thread_close(uint64_t view_handle) {
    if (view_handle == 0) return BW2_E_INVALID_ARGUMENT;
    static WrongThreadProbe probe{};
    probe = WrongThreadProbe{};
    probe.view_handle = view_handle;
    probe.close_view = true;
    const int32_t result = run_wrong_thread_probe(probe);
    return result == BW2_E_WRONG_THREAD ? BW2_OK : BW2_E_COM_FAILURE;
}

extern "C" int32_t bw2_test_ui_reject_mta(uint64_t host_token) {
    if (host_token == 0) return BW2_E_INVALID_ARGUMENT;
    static WrongThreadProbe probe{};
    probe = WrongThreadProbe{host_token};
    probe.use_mta = true;
    const int32_t result = run_wrong_thread_probe(probe);
    return result == BW2_E_NOT_STA && probe.returned_view == 0
        ? BW2_OK : BW2_E_COM_FAILURE;
}

extern "C" int32_t bw2_test_ui_reject_headless(uint64_t host_token) {
    if (host_token == 0) return BW2_E_INVALID_ARGUMENT;
    const HRESULT init_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(init_hr)) return BW2_E_NOT_STA;
    BloodUiWinHostLease lease = 0xABCDu;
    void* hwnd = reinterpret_cast<void*>(static_cast<uintptr_t>(1));
    uint32_t owner_thread = 99;
    const auto lease_result = blood_ui_win_host_lease_acquire(
        host_token, &lease, &hwnd, &owner_thread);
    uint64_t view_handle = 0xABCDu;
    const int32_t adapter_result = bw2_ui_view_create(host_token, &view_handle);
    CoUninitialize();
    return lease_result == BLOOD_UI_WIN_HOST_LEASE_HEADLESS &&
        lease == 0 && hwnd == nullptr && owner_thread == 0 &&
        adapter_result == BW2_E_HOST_UNAVAILABLE && view_handle == 0
        ? BW2_OK : BW2_E_COM_FAILURE;
}
