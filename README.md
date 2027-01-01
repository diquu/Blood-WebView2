# Blood WebView2

**Native, ownership-aware WebView2 integration for the Blood programming language.**

Blood WebView2 is a Windows x64 project for embedding Microsoft's WebView2 control in Blood applications through a narrow C ABI adapter.

> **Status: pre-alpha. M0 feasibility is complete for the pinned Windows x64 proof of concept.** This is not yet a stable public binding or a scene-level pkg/ui surface. The prototype is pinned to Blood 0.0.29 and currently resolves the pkg/ui host through an internal Blood Windows helper; that dependency is explicitly version-sensitive.

## Current examples

The standalone example is in [examples/minimal](examples/minimal/):

- main.blood calls one imported C ABI function.
- native/src/blood_webview2.cpp owns the Win32 window, COM objects and standalone STA message loop.
- The native host loads self-contained local HTML and demonstrates a JavaScript-to-native WebMessage callback without a network dependency.
- COM objects are released on the UI thread before COM is uninitialized.

The separate [integration package](tests/integration/) proves the embedded path:

- Blood opens a real ui.Window in SurfaceMode.Standard and passes its opaque Window.host_handle() token to the adapter.
- The adapter resolves that token using Blood 0.0.29's internal blood_win_hwnd_for_host helper. The token is never cast to HWND.
- WebView2 creates a child controller on the existing pkg/ui STA. A parent-window subclass updates child bounds on WM_SIZE, WM_DPICHANGED and WM_WINDOWPOSCHANGED.
- The test pumps only through Window.poll; the adapter creates no second message loop or top-level host for this mode.
- The view is explicitly detached before Window.close().

This proves a bounded rectangular child-HWND integration. It does **not** make WebView2 part of Blood's DirectComposition/D3D12 retained scene: arbitrary transforms, clipping, scene hit-testing and texture composition remain out of scope. The internal HWND resolver is a feasibility dependency, not a supported public pkg/ui API.

## Build through GitHub Actions

The [Windows x64 workflow](.github/workflows/windows.yml) runs on a GitHub-hosted Windows Server 2022 x64 runner. It pins Blood 0.0.29 and the WebView2 Release SDK 1.0.4402.50, builds all native libraries with CMake, checks and compiles both Blood packages, then runs the dynamic WebView2 and real pkg/ui integration tests. The runner supplies the Evergreen WebView2 Runtime; the suite records the runtime version it actually uses.

To run it manually, open the repository's **Actions → Windows x64 → Run workflow** page. Pull requests and pushes to main also trigger it.

Local prerequisites: Windows x64, Blood 0.0.29, CMake, Visual Studio C++ Build Tools, the pinned WebView2 SDK and an installed WebView2 Runtime.

## Goals

- Embed WebView2 in a native Windows application written in Blood.
- Keep the native interoperability boundary small and auditable.
- Respect COM apartment and WebView2 threading requirements.
- Make ownership and resource lifetimes explicit.
- Avoid unnecessary allocations, copies, dispatch layers and cross-boundary calls.
- Provide deterministic teardown and robust error propagation.
- Measure performance against a comparable C++ host instead of making unsupported speed claims.

## Non-goals

- Reimplementing Chromium or the WebView2 runtime.
- Claiming that Blood makes page rendering or JavaScript execution faster.
- Hiding COM, threading, security or runtime constraints behind unsafe convenience APIs.
- Supporting other operating systems in the initial development phase.
- Claiming scene-level composition of WebView2 inside Blood's retained UI renderer.

## Architecture

Blood owns application-level orchestration. The native adapter owns Win32 and COM implementation details. The adapter is not assumed to be zero-cost; every boundary crossing, allocation and copy must be measured.

## Milestones

1. **M0 — Feasibility:** complete for the pinned Windows x64 proof of concept; Blood FFI, STA integration, a real pkg/ui host, child placement, navigation and teardown are exercised in CI.
2. **M1 — Core:** replace the internal pkg/ui HWND dependency with a supported host contract and design the reusable Blood environment/controller API.
3. **M2 — Messaging:** script execution, JSON messages and event registration/removal.
4. **M3 — Performance:** benchmark suite, allocation/copy audit, batching and lifecycle stress tests.
5. **M4 — Extended API:** profiles, permissions, downloads and local content where supported.
6. **M5 — 1.0:** stable documented API after compatibility and release criteria are met.

See [Implementation plan](docs/IMPLEMENTATION_PLAN.md), [Architecture](docs/ARCHITECTURE.md), [Performance](docs/PERFORMANCE.md), [ADR 0001](docs/decisions/0001-native-boundary.md) and [ADR 0002](docs/decisions/0002-pkg-ui-hwnd-bridge.md).

## Performance policy

Performance claims require reproducible benchmarks against a C++ WebView2 host using the same machine, runtime, SDK, workload and build configuration. The target is to reduce host-side bridge overhead, not browser rendering or JavaScript execution time.

## Tests

The Blood package at [tests/integration](tests/integration/) runs both the standalone native runtime matrix and the attached pkg/ui host proof. The latest verified Windows x64 run is [Actions run 53072515265](https://github.com/diquu/Blood-WebView2/actions/runs/53071724683), commit b929f9b2f3003b58bb7c9a03a1c6e27b2775e3ab.

The run passed **44 native WebView2 assertions and 13 pkg/ui attachment assertions (57 total)**. Native coverage includes environment/controller creation, navigation events, DOM and JavaScript checks, Unicode, string/JSON messaging, payload sizes through 16 KiB, a 48-message ordered burst, 32 parameterized JavaScript cases, a 128-Ki-character local document, visibility/bounds/zoom, reload/navigation stress, invalid inputs, and repeated controller/environment lifecycles.

The pkg/ui checks cover headless/stale/zero host handling, STA and owner-thread enforcement, asynchronous cancellation, attach to the real pkg/ui HWND, controller visibility, WM_DPICHANGED and automatic resize handling, navigation completion through Window.poll, cross-thread close rejection, repeated attach/resize/detach cycles, and detach-before-parent-destruction. The log and Windows binaries are retained in the Actions artifact for 14 days.

This is not yet interactive UI automation. Keyboard traversal, focus behavior, accessibility, popup/new-window, permissions, downloads and pixel-level rendering checks still need a separate interactive desktop test layer.

## Security

Web content is untrusted input. Message handlers, navigation, permissions, downloads and local-resource access must be designed with explicit security boundaries. See [SECURITY.md](SECURITY.md).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). The next important compatibility task is replacing the prototype's internal Blood HWND resolver with a supported, lifetime-safe pkg/ui host contract.

## License

No license has been selected yet. Until a license is added, do not assume this repository grants permission to redistribute or reuse its contents.
