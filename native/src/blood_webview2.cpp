#include "blood_webview2.h"

#include <windows.h>
#include <wrl.h>
#include <WebView2.h>

#include <cstdint>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {
constexpr wchar_t kWindowClass[] = L"BloodWebView2DemoWindow";
constexpr wchar_t kWindowTitle[] = L"Blood WebView2 — minimal example";

constexpr wchar_t kDemoHtml[] = LR"HTML(
<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>Blood WebView2</title>
  <style>
    body { font: 16px/1.5 system-ui, sans-serif; margin: 3rem; color: #172033; }
    main { max-width: 44rem; margin: auto; }
    button { padding: .7rem 1rem; border: 0; border-radius: .5rem; cursor: pointer; }
    #status { min-height: 1.5em; color: #176b45; }
  </style>
</head>
<body>
  <main>
    <h1>Blood WebView2</h1>
    <p>This page is embedded from a local HTML string. It does not need a network connection.</p>
    <button id="send">Send a message to the native host</button>
    <p id="status" role="status">Waiting for interaction.</p>
  </main>
  <script>
    document.getElementById("send").addEventListener("click", () => {
      window.chrome.webview.postMessage("Hello from the Blood WebView2 example");
      document.getElementById("status").textContent = "Message sent to the native host.";
    });
  </script>
</body>
</html>
)HTML";

struct Host {
    ComPtr<ICoreWebView2Environment> environment;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> webview;
    EventRegistrationToken message_token{};
    bool has_message_token = false;
    bool initialization_complete = false;
    bool close_requested = false;
};

void finish_initialization(HWND hwnd, Host& host, bool close_on_failure) {
    host.initialization_complete = true;
    if (host.close_requested || close_on_failure) PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* host = reinterpret_cast<Host*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (message) {
    case WM_SIZE:
        if (host && host->controller) {
            RECT bounds{};
            GetClientRect(hwnd, &bounds);
            host->controller->put_Bounds(bounds);
        }
        return 0;
    case WM_CLOSE:
        // Keep the stack-owned callback context alive until async creation has settled.
        if (host && !host->initialization_complete) {
            host->close_requested = true;
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}
} // namespace

extern "C" int32_t bw2_run_demo(void) try {
    const HRESULT com_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(com_hr)) return 1;

    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.lpszClassName = kWindowClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        CoUninitialize();
        return 2;
    }

    Host host;
    HWND hwnd = CreateWindowExW(
        0, kWindowClass, kWindowTitle, WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 1100, 760,
        nullptr, nullptr, instance, nullptr);
    if (!hwnd) {
        CoUninitialize();
        return 3;
    }
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&host));

    const HRESULT env_hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, nullptr, nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [hwnd, &host](HRESULT result, ICoreWebView2Environment* environment) -> HRESULT {
                if (FAILED(result) || !environment) {
                    finish_initialization(hwnd, host, true);
                    return S_OK;
                }

                host.environment = environment;
                const HRESULT controller_hr = environment->CreateCoreWebView2Controller(
                    hwnd,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [hwnd, &host](HRESULT controller_result, ICoreWebView2Controller* controller) -> HRESULT {
                            if (FAILED(controller_result) || !controller) {
                                finish_initialization(hwnd, host, true);
                                return S_OK;
                            }

                            host.controller = controller;
                            if (FAILED(host.controller->get_CoreWebView2(&host.webview)) || !host.webview) {
                                finish_initialization(hwnd, host, true);
                                return S_OK;
                            }

                            RECT bounds{};
                            GetClientRect(hwnd, &bounds);
                            const HRESULT bounds_hr = host.controller->put_Bounds(bounds);
                            const HRESULT event_hr = host.webview->add_WebMessageReceived(
                                Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                    [hwnd](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                        LPWSTR message = nullptr;
                                        if (SUCCEEDED(args->TryGetWebMessageAsString(&message)) && message) {
                                            SetWindowTextW(hwnd, message);
                                            CoTaskMemFree(message);
                                        }
                                        return S_OK;
                                    }).Get(), &host.message_token);
                            host.has_message_token = SUCCEEDED(event_hr);

                            const HRESULT navigation_hr = host.webview->NavigateToString(kDemoHtml);
                            if (FAILED(bounds_hr) || FAILED(event_hr) || FAILED(navigation_hr)) {
                                SetWindowTextW(hwnd, L"Blood WebView2 — initialization error");
                            }
                            host.controller->put_IsVisible(TRUE);
                            finish_initialization(hwnd, host, false);
                            return S_OK;
                        }).Get());
                if (FAILED(controller_hr)) finish_initialization(hwnd, host, true);
                return S_OK;
            }).Get());

    if (FAILED(env_hr)) {
        host.initialization_complete = true;
        DestroyWindow(hwnd);
        CoUninitialize();
        return 4;
    }

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    MSG message{};
    int message_result = 0;
    while ((message_result = GetMessageW(&message, nullptr, 0, 0)) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    // Release WebView2 COM objects and unregister callbacks on the owning STA thread.
    if (host.has_message_token && host.webview) {
        host.webview->remove_WebMessageReceived(host.message_token);
        host.has_message_token = false;
    }
    host.webview.Reset();
    if (host.controller) {
        host.controller->Close();
        host.controller.Reset();
    }
    host.environment.Reset();
    CoUninitialize();
    return message_result == -1 ? 5 : 0;
} catch (...) {
    return 1;
}
