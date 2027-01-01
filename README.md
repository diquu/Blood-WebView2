# Blood WebView2

**Native, ownership-aware WebView2 integration for the Blood programming language.**

Blood WebView2 is an early Windows x64 project for embedding Microsoft's WebView2 control in Blood applications through a narrow C ABI adapter.

> **Status: pre-alpha.** The repository now contains an initial Win32/WebView2 host and a Blood entry-point example. The public binding API, `pkg/ui` integration, the runtime integration matrix and performance profile are still incomplete. Do not treat this bootstrap as a stable library.

## Current example

The first example is in [examples/minimal](examples/minimal/). It is intentionally small:

- `main.blood` calls one imported C ABI function.
- `native/src/blood_webview2.cpp` owns the Win32 window, COM objects and STA message loop.
- The native host loads a self-contained local HTML page and demonstrates a JavaScript-to-native WebMessage callback without a network dependency.
- COM objects are released on the UI thread before COM is uninitialized.

This first spike uses a standalone Win32 host. It does **not yet** obtain an HWND from `pkg/ui`; that integration remains an explicit M0 task. The example is a feasibility scaffold, not the final ergonomic Blood API.

## Build through GitHub Actions

The [Windows x64 workflow](.github/workflows/windows.yml) runs on a GitHub-hosted Windows Server 2022 x64 runner. It pins Blood 0.0.29 and the WebView2 Release SDK 1.0.4402.50, verifies or installs the Evergreen Runtime, builds the native adapter with CMake, checks and compiles the Blood example, then compiles and runs the dynamic integration suite.

To run it manually, open the repository's **Actions → Windows x64 → Run workflow** page. Pull requests and pushes to `main` also trigger it.

Local prerequisites, if needed: Windows x64, Blood, CMake, Visual Studio C++ Build Tools and the pinned WebView2 SDK.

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

## Architecture

```text
Blood application
      |
      | extern service / C ABI
      v
Small native Win32 + C++ adapter
      |
      v
WebView2 SDK -> WebView2 Runtime
```

Blood owns application-level orchestration. The native adapter owns Win32 and COM implementation details. The adapter is not assumed to be zero-cost; every boundary crossing, allocation and copy must be measured.

## Milestones

1. **M0 — Feasibility:** validate Blood FFI, Windows x64 toolchain, `pkg/ui` HWND integration, STA message pump and WebView2 lifecycle.
2. **M1 — Core:** environment, controller, bounds, visibility, navigation and deterministic close.
3. **M2 — Messaging:** script execution, JSON messages and event registration/removal.
4. **M3 — Performance:** benchmark suite, allocation/copy audit, batching and lifecycle stress tests.
5. **M4 — Extended API:** profiles, permissions, downloads and local content where supported.
6. **M5 — 1.0:** stable documented API after compatibility and release criteria are met.

See [Implementation plan](docs/IMPLEMENTATION_PLAN.md), [Architecture](docs/ARCHITECTURE.md), [Performance](docs/PERFORMANCE.md), and [ADR 0001](docs/decisions/0001-native-boundary.md).

## Performance policy

Performance claims require reproducible benchmarks against a C++ WebView2 host using the same machine, runtime, SDK, workload and build configuration. The target is to reduce host-side bridge overhead, not browser rendering or JavaScript execution time.


## Tests

The integration test executable is written as a Blood package at [tests/integration](tests/integration/); it invokes the native test harness through the same imported C ABI. It is run on Windows x64 by GitHub Actions after installing the WebView2 Evergreen Runtime.

The dynamic suite covers actual runtime behavior, not just source inspection or compilation: environment/controller creation, navigation completion, DOM and JavaScript checks, Unicode, string and JSON message roundtrips, payload sizes through 16 KiB, a 48-message ordered burst, 32 parameterized JavaScript cases, a 128-Ki-character local document, controller visibility/bounds/zoom state, reload/navigation loops, event unregistration, invalid-input checks, and repeated controller and environment lifecycle cycles. Each test prints a separate result and asynchronous operations have timeouts.

Run history: [Windows x64 Actions](https://github.com/diquu/Blood-WebView2/actions).

The initial integration tests use a hidden native HWND to keep the runner deterministic and non-interactive. They do not yet cover keyboard input, focus, accessibility, popups, permissions, downloads or user-driven rendering. Those belong in a separate interactive test layer on a runner with a real desktop session.

## Security

Web content is untrusted input. Message handlers, navigation, permissions, downloads and local-resource access must be designed with explicit security boundaries. See [SECURITY.md](SECURITY.md).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Early contributions should focus on reproducible feasibility tests, API research and benchmarks rather than speculative wrappers.

## License

No license has been selected yet. Until a license is added, do not assume this repository grants permission to redistribute or reuse its contents.
