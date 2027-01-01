# Blood WebView2

**Native, ownership-aware WebView2 integration for the Blood programming language.**

Blood WebView2 is a Windows x64 project for embedding Microsoft's WebView2 control in Blood applications through a narrow C ABI adapter.

> **Status: pre-alpha. M0 and M1 are complete for the pinned Windows x64 target.** M1 uses a maintained, version-pinned downstream source patch for Blood 0.0.29. The patch adds a public Windows-only `pkg/ui` host lease backed by the real `UiHostTable` borrow mechanism. It is not an upstream release and must be rebuilt/tested against the pinned source revision in CI.

## Current examples

The standalone example is in [examples/minimal](examples/minimal/):

- main.blood calls one imported C ABI function.
- native/src/blood_webview2.cpp owns the Win32 window, COM objects and standalone STA message loop.
- The native host loads self-contained local HTML and demonstrates a JavaScript-to-native WebMessage callback without a network dependency.
- COM objects are released on the UI thread before COM is uninitialized.

The separate [integration package](tests/integration/) proves the embedded M1 path:

- Blood opens a real ui.Window in SurfaceMode.Standard and passes its opaque Window.host_handle() token to the adapter.
- The M1 adapter acquires a public Windows-only `pkg/ui` host lease from the maintained Blood source patch. The lease pins the shell while WebView2 callbacks may access the parent HWND; the opaque token is never cast to HWND.
- WebView2 creates a child controller on the existing pkg/ui STA. A parent-window subclass updates child bounds on WM_SIZE, WM_DPICHANGED and WM_WINDOWPOSCHANGED.
- The test pumps only through Window.poll; the adapter creates no second message loop or top-level host for this mode.
- The view is explicitly detached before Window.close().

This proves a bounded rectangular child-HWND integration. It does **not** make WebView2 part of Blood's DirectComposition/D3D12 retained scene: arbitrary transforms, clipping, scene hit-testing and texture composition remain out of scope. The lease API is supplied by the repository-maintained patch in [patches](patches/README.md), pinned to Blood commit `e81cbcb1b714fe58b5f7105029795fb684385674`.

## Build through GitHub Actions

The [Windows x64 workflow](.github/workflows/windows.yml) runs on a GitHub-hosted Windows Server 2022 x64 runner. It pins Blood 0.0.29 and the WebView2 Release SDK 1.0.4402.50, builds all native libraries with CMake, checks and compiles both Blood packages, then runs the dynamic WebView2 and real pkg/ui integration tests. The runner supplies the Evergreen WebView2 Runtime; the suite records the runtime version it actually uses.

To run it manually, open the repository's **Actions → Windows x64 → Run workflow** page. Pull requests and pushes to main also trigger it.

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

Blood owns application-level orchestration. The native adapter owns Win32 and COM implementation details. The adapter is not assumed to be zero-cost; every boundary crossing, allocation and copy must be measured. M1's maintained public host lease pins the real pkg/ui host across asynchronous WebView2 operations; a plain HWND getter is not lifetime-safe.

## Milestones

1. **M0 — Feasibility:** complete for the pinned Windows x64 proof of concept; Blood FFI, STA integration, a real pkg/ui host, child placement, navigation and teardown are exercised in CI.
2. **M1 — Core:** complete for the maintained Blood 0.0.29 downstream patch; Windows CI builds the actual patched `pkg/ui` package and passes the static ABI and dynamic lifecycle/failure-path matrix.
3. **M2 — Messaging:** script execution, JSON messages and event registration/removal.
4. **M3 — Performance:** benchmark suite, allocation/copy audit, batching and lifecycle stress tests.
5. **M4 — Extended API:** profiles, permissions, downloads and local content where supported.
6. **M5 — 1.0:** stable documented API after compatibility and release criteria are met.

See [Implementation plan](docs/IMPLEMENTATION_PLAN.md), [Architecture](docs/ARCHITECTURE.md), [Performance](docs/PERFORMANCE.md), [ADR 0001](docs/decisions/0001-native-boundary.md), [ADR 0002](docs/decisions/0002-pkg-ui-hwnd-bridge.md) and [ADR 0003](docs/decisions/0003-public-host-lease.md).

## Performance policy

Performance claims require reproducible benchmarks against a C++ WebView2 host using the same machine, runtime, SDK, workload and build configuration. The target is to reduce host-side bridge overhead, not browser rendering or JavaScript execution time.

## Tests

The Blood package at [tests/integration](tests/integration/) runs both the standalone native runtime matrix and the attached pkg/ui host proof. M1's latest verified Windows x64 run is [Actions run 53080273917](https://github.com/diquu/Blood-WebView2/actions/runs/53080273917), commit `274b1483cf8d5cc8f8fb947a4c66ab76cdef622e`.

The run passed **44 native WebView2 assertions + 19 real `pkg/ui` host/lease assertions = 63 passed, 0 failed**. It also compiled the C ABI probe, compiled the C++ adapter against the public header, applied the patch to the exact pinned Blood source, and built both Blood packages. A fake provider or wrapper around the old resolver is not used.

This is not yet interactive UI automation. Keyboard traversal, focus behavior, accessibility, popup/new-window and pixel-level rendering checks remain separate coverage tracked by issue #5. M1's lease API is a maintained downstream contract, not an upstream Blood release; Blood upgrades require explicit patch review.

## Security

Web content is untrusted input. Message handlers, navigation, permissions, downloads and local-resource access must be designed with explicit security boundaries. See [SECURITY.md](SECURITY.md).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). The current compatibility policy is a minimal patch against one immutable Blood source revision. See [patch maintenance notes](patches/README.md) and ADR 0003 for the contract and tests.

## License

No license has been selected yet. Until a license is added, do not assume this repository grants permission to redistribute or reuse its contents.
