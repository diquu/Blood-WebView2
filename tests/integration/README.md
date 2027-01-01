# Dynamic WebView2 integration tests

This Blood package runs two complementary Windows x64 integration layers through the same Blood entry point.

## Standalone native runtime suite

The native suite creates a real STA thread, a hidden native Win32 host HWND, a WebView2 environment, controller and CoreWebView2 instance. It loads deterministic HTML with NavigateToString; no test depends on public websites or external network access after the Runtime is installed.

Coverage includes:

- COM STA initialization and asynchronous environment/controller creation.
- NavigationStarting, ContentLoading and NavigationCompleted event delivery.
- Navigation completion, DOM inspection and 32 parameterized JavaScript evaluations (including Unicode and JSON).
- A 128-Ki-character local HTML document and eight unique-document navigation cycles.
- Host-to-page-to-host WebMessage round trips with empty, short, Unicode, 32-byte, 1-KiB and 16-KiB payloads, plus a 48-message ordered burst.
- Page-to-host message delivery, including source URI observation.
- Visibility transitions, bounds changes and zoom-factor changes with read-back checks.
- Reload cycles, navigation stress and deterministic event unregistration.
- Invalid-input contracts for null HTML and non-positive zoom.
- Four controller create/navigate/close cycles against one environment, followed by two environment/controller recreation cycles.
- Borrowed-HWND ownership checks in an independent native host.

The latest verified run reports **44 passed, 0 failed** for this layer.

## Real pkg/ui attachment and lease suite

After the standalone suite, the same Blood executable:

- Opens a headless pkg/ui host and confirms the bridge rejects it.
- Opens a real ui.Window in SurfaceMode.Standard and obtains its opaque host token.
- Checks zero/stale token rejection and verifies that a preinitialized MTA and a foreign STA thread cannot attach or close the view.
- Cancels an environment creation while pending and pumps Window.poll until the retained callback context drains.
- Creates WebView2 asynchronously on the pkg/ui owner STA and verifies the parent and controller visibility.
- Changes the window's logical size and verifies the child controller bounds follow automatically through the parent subclass.
- Navigates local content and observes NavigationCompleted through the existing Window.poll loop.
- Detaches WebView2 before closing the parent window and verifies that the host token is no longer live and no callbacks remain.

This layer reports **19 passed** assertions. It uses the maintained downstream `blood_ui_win_host_lease_acquire/release` contract applied to the real Blood 0.0.29 `pkg/ui` source at commit `e81cbcb1b714fe58b5f7105029795fb684385674`. The production adapter and package FFI list no longer reference `blood_win_hwnd_for_host` or `ui_win_hwnd_for_host`.

Additional lease coverage verifies null/invalid outputs, allocation failure, owner-thread acquire/release, foreign-thread rejection without consuming the lease, duplicate/stale lease rejection, 256 stress cycles, deferred parent close, host-generation reuse, two simultaneous views with independent leases, all four synchronous/asynchronous environment/controller failure modes, and an async callback made inert by closing the parent while the lease is held.

## Execution and limits

Every assertion emits an individual [PASS] or [FAIL] line. Asynchronous waits are bounded; a failed assertion returns a non-zero process exit code. The latest verified M1 run is [Actions run 53080969349](https://github.com/diquu/Blood-WebView2/actions/runs/53080969349): **44 native + 19 pkg/ui = 63 passed, 0 failed**. Its logs and binaries are uploaded as the `blood-webview2-windows-x64` artifact.

These are integration tests, not unit tests and not complete WebView2 API coverage. Interactive keyboard, focus, accessibility, drag/drop, popup, permission and download tests, as well as pixel-level screenshot assertions, need a separate interactive desktop test layer.
