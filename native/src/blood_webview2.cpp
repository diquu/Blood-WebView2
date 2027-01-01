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

struct Host {
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> webview;
};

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
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

} // namespace

extern "C" int32_t bw2_run_demo(void) {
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
                    PostMessageW(hwnd, WM_CLOSE, 0, 0);
                    return S_OK;
                }
                environment->CreateCoreWebView2Controller(
                    hwnd,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [hwnd, &host](HRESULT controller_result, ICoreWebView2Controller* controller) -> HRESULT {
                            if (FAILED(controller_result) || !controller) {
                                PostMessageW(hwnd, WM_CLOSE, 0, 0);
                                return S_OK;
                            }
                            host.controller = controller;
                            host.controller->get_CoreWebView2(&host.webview);
                            RECT bounds{};
                            GetClientRect(hwnd, &bounds);
                            host.controller->put_Bounds(bounds);
                            if (host.webview) {
                                host.webview->Navigate(L"https://example.com");
                            }
                            return S_OK;
                        }).Get());
                return S_OK;
            }).Get());
    if (FAILED(env_hr)) {
        DestroyWindow(hwnd);
        CoUninitialize();
        return 4;
    }

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    // Release WebView2 COM objects while still on the owning STA thread.
    host.webview.Reset();
    if (host.controller) {
        host.controller->Close();
        host.controller.Reset();
    }
    CoUninitialize();
    return 0;
}
