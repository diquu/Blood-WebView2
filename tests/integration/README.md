# Dynamic WebView2 integration tests

This package is a Blood executable that invokes the adapter's integration harness through the same C ABI used by the library. It is intended to run on a real Windows x64 desktop runner with the WebView2 Runtime installed.

The suite creates a real STA thread, Win32 host HWND, WebView2 environment, controller and CoreWebView2 instance. It loads deterministic HTML with `NavigateToString`; no test depends on public websites or external network access after the Runtime is installed.

Coverage includes:

- COM STA initialization and asynchronous environment/controller creation.
- NavigationStarting, ContentLoading and NavigationCompleted event delivery.
- Navigation completion, DOM inspection and 32 parameterized JavaScript evaluations (including Unicode and JSON).
- A 128-Ki-character local HTML document and eight unique-document navigation cycles.
- Repeated unique-document navigation.
- Host-to-page-to-host WebMessage round trips with empty, short, Unicode, 32-byte, 1-KiB and 16-KiB payloads, plus a 48-message ordered burst.
- Page-to-host message delivery, including source URI observation.
- Visibility transitions, bounds changes and zoom-factor changes with read-back checks.
- Reload cycles, navigation stress and deterministic event unregistration.
- Invalid-input contracts for null HTML and non-positive zoom.
- Four controller create/navigate/close cycles against one environment, followed by two environment/controller recreation cycles.
- A separate Actions artifact containing the per-case test report.

Every case emits an individual `[PASS]` or `[FAIL]` line. Every asynchronous wait has a timeout; a failed assertion causes a non-zero process exit code.

These are integration tests, not unit tests and not a claim of complete WebView2 API coverage. Interactive keyboard, focus, accessibility, drag/drop, popup, permission and download tests need a separate interactive UI test layer.
