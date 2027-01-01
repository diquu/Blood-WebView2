# Blood WebView2

**Native, ownership-aware WebView2 integration for the Blood programming language.**

Blood WebView2 aims to provide a small, explicit and efficient bridge between Blood applications and Microsoft's WebView2 control on Windows.

> **Status: pre-alpha / feasibility phase.** This repository is currently a project plan and bootstrap. It does not yet provide a working WebView2 binding. APIs and performance claims will only be published after implementation and verification against the current Blood compiler and WebView2 SDK.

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
- Supporting every WebView2 feature in the first release.
- Promising stable Windows support before the Blood Windows target is ready.

## Proposed architecture

```text
Blood application
      |
Blood WebView2 API
      |
Small C ABI adapter (C++ / COM)
      |
Microsoft WebView2 SDK and Runtime
```

Blood owns the public API, application-facing types and orchestration. The native adapter translates a deliberately narrow C ABI into WebView2 COM calls, owns COM-specific implementation details, and reports errors through explicit result values and callbacks.

The adapter is not assumed to be zero-cost. Every boundary crossing, allocation and copy must be measured.

## Initial milestones

1. **M0 — Feasibility:** validate Blood FFI, Windows x64 toolchain, native window handle access, COM initialization, STA message pump and WebView2 SDK integration.
2. **M1 — Core:** environment, controller, bounds, visibility, navigation and deterministic close.
3. **M2 — Messaging:** script execution, JSON messages and event registration/removal.
4. **M3 — Performance:** benchmark suite, allocation/copy audit, batching and lifecycle stress tests.
5. **M4 — Extended API:** profiles, permissions, downloads and local content where the underlying SDK supports them.
6. **M5 — 1.0:** stable documented API after compatibility and release criteria are met.

See [Implementation plan](docs/IMPLEMENTATION_PLAN.md), [Architecture](docs/ARCHITECTURE.md), [Performance](docs/PERFORMANCE.md), and [ADR 0001](docs/decisions/0001-native-boundary.md).

## Platform and prerequisites

Initial target: **Windows x64**.

Expected prerequisites (to be confirmed in M0):

- A working Blood compiler/toolchain with Windows x64 support.
- Windows SDK and a C++ compiler for the adapter.
- Microsoft Edge WebView2 SDK headers/libraries.
- WebView2 Runtime (Evergreen or a supported fixed-version deployment).
- A native host window handle and a UI-thread message pump.

## API design status

The public API is intentionally not frozen. Examples in planning documents are conceptual, not verified Blood syntax. We will add compilable examples only after validating syntax and FFI against the exact Blood toolchain version used by CI.

## Performance policy

Performance claims require reproducible benchmarks against a C++ WebView2 host using the same machine, runtime, SDK, workload and build configuration. We will report startup, navigation, message latency/throughput, memory, allocations and teardown separately.

## Security

Web content is untrusted input. Message handlers, navigation, permissions, downloads and local-resource access must be designed with explicit security boundaries. See [SECURITY.md](SECURITY.md).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Early contributions should focus on reproducible feasibility tests, API research and benchmarks rather than speculative wrappers.

## License

No license has been selected yet. Until a license is added, do not assume this repository grants permission to redistribute or reuse its contents.
