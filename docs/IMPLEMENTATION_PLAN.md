# Implementation plan

Status: proposed roadmap. The first engineering gate is M0; no public API or performance guarantee is considered stable before evidence exists.

## M0 — Feasibility spike

**Objective:** prove the narrowest complete path from a Blood program to an embedded WebView2 control.

Tasks:
- Pin the Blood compiler revision/toolchain used for the experiment.
- Confirm Windows x64 compilation and link behavior.
- Confirm the supported Blood FFI declarations and callback ABI.
- Inspect the exact pinned `pkg/ui` native-window implementation. In Blood 0.0.29, `Window.host_handle()` is a generation-tagged opaque host-table token, not an HWND; `WinShell` privately owns the HWND and owner thread. There is no supported public HWND accessor or child-view contract. Do not cast the token. Track the required narrow Windows child-view bridge separately in [Decision 0002](decisions/0002-pkg-ui-hwnd-bridge.md).
- Build a minimal C++ adapter using the official WebView2 SDK.
- Establish COM apartment initialization and a UI-thread message pump.
- Create an environment and controller on a test HWND, navigate to a local test page, then close cleanly. The existing green CI suite proves this standalone host path only. A separate `pkg/ui` child-view integration remains blocked on the native host bridge and placement contract.
- Verify callback lifetime, COM reference ownership and error propagation.
- Record exact SDK/runtime/compiler versions and build steps.
- Run a Blood-launched Windows integration test matrix covering navigation events, JavaScript, string/JSON messaging, payload sizes and ordering, bounds, visibility, zoom, reload, invalid inputs, and repeated controller/environment teardown.
- Preserve per-case test output as a GitHub Actions artifact.

**Exit criteria:**
- A reproducible Windows x64 build from a clean checkout.
- A Blood-driven demo visibly embeds WebView2 in a native host window. The current standalone demo and hidden-HWND suite do not satisfy the `pkg/ui` child-view integration requirement.
- Navigation and deterministic teardown work.
- No known leaked COM references or callbacks after teardown in repeated controller/environment lifecycle tests.
- The dynamic integration suite passes on the pinned Windows x64 CI toolchain.
- All unverified assumptions are documented.

**Do not do in M0:** design a broad convenience API, implement every WebView2 interface, or claim performance superiority.

## M1 — Core bridge (v0.1)

Scope:
- Environment creation options and lifecycle.
- Controller creation against an existing HWND.
- Bounds, visibility, focus and resize.
- Navigation, reload, stop and current URI.
- Explicit close/dispose and error types.
- Minimal sample application.

Design constraints:
- UI-thread affinity is enforced, not merely documented.
- No raw COM interface pointers escape the adapter.
- Native handles are opaque and ownership is explicit.
- Asynchronous completion is represented with the Blood mechanisms supported by the pinned compiler.

Exit criteria: documented core API and lifecycle tests on supported Windows configurations.

## M2 — Script and messaging (v0.2)

Scope:
- Execute JavaScript with explicit completion/error handling.
- Receive WebView2 web messages.
- Post string/JSON messages to the page.
- Register and remove handlers deterministically.
- Define message size limits and error behavior.
- Provide an example with a restrictive message protocol.

Performance requirements:
- Avoid repeated temporary allocations where ownership can be transferred or buffers reused safely.
- Batch only when the API semantics allow it.
- Do not promise zero-copy across WebView2's process boundary; WebView2 IPC and JSON serialization still impose costs.

## M3 — Performance and hardening (v0.3)

Tasks:
- Add a C++ reference host with the same WebView2 operations.
- Benchmark startup, controller creation, navigation, script completion, message latency/throughput, memory, allocations and teardown.
- Add lifecycle stress tests and callback reentrancy tests.
- Audit all string encodings, buffer ownership and COM AddRef/Release paths.
- Measure batching and pooling; retain only changes that improve results without harming correctness.
- Add tracing that can be disabled in release builds.

Exit criteria:
- Published methodology and raw benchmark results.
- No unexplained regression against the C++ reference for bridge-only workloads.
- No memory growth across repeated create/navigate/close cycles beyond documented runtime caching.

## M4 — Extended WebView2 features (v0.4)

Candidates, prioritized by demand:
- User data folders and profiles.
- Navigation and resource filters.
- Permission and download events.
- Host objects only if the security and lifetime model can be made explicit.
- Virtual host name mapping / local content.
- DevTools protocol access where supported by the SDK.

Each feature must include an API proposal, ownership rules, threading behavior, tests and security notes before implementation.

## M5 — Stabilization (v1.0)

Requirements:
- Supported Blood compiler version and Windows versions documented.
- API compatibility policy.
- CI build and test pipeline.
- Minimal, complete examples.
- Security review of message and host-object surfaces.
- Reproducible benchmark report.
- License selected and added by repository owner.
- Release artifacts and installation instructions.

## Suggested issue order

1. M0: pin compiler and SDK versions.
2. M0: validate Blood FFI and C ABI.
3. M0: validate native host HWND integration.
4. M0: implement minimal WebView2 environment/controller adapter.
5. M0: add STA dispatcher and message pump integration.
6. M0: add lifecycle smoke test.
7. M1: design and implement the core Blood API.
8. M2: add script and messaging APIs.
9. M3: establish benchmark baseline and optimize measured hot paths.
