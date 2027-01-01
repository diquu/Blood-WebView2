# Implementation plan

Status: M0 feasibility is complete for the pinned Windows x64 proof of concept. This does not make the current binding API stable or establish a supported public pkg/ui HWND contract. No performance guarantee is implied.

## M0 — Feasibility spike

<badge>Completed · 2027-01-01</badge>

**Objective:** prove the narrowest complete path from a Blood program to an embedded WebView2 control.

Completed evidence:
- Pinned Blood 0.0.29, WebView2 Release SDK 1.0.4402.50, and GitHub-hosted Windows Server 2022 x64.
- Confirmed Blood extern service C ABI imports, fixed-width integer arguments/results, static-library linking and a Blood entry point.
- Inspected the exact pinned pkg/ui Windows implementation. Window.host_handle() is a generation-tagged opaque host-table token, never an HWND.
- Built a small C++ adapter using the official WebView2 SDK. COM references and event registrations remain native; no COM pointers or C++ objects cross the C ABI.
- Proved the actual pkg/ui host path using Blood 0.0.29's internal blood_win_hwnd_for_host resolver. This is intentionally a version-pinned feasibility technique, not a supported public API or a long-term compatibility promise.
- Validated the host token, live HWND, process and owner thread; rejected zero/stale/headless tokens, MTA calls and wrong-thread operations.
- Created the environment and controller asynchronously on the pkg/ui STA. The parent HWND remains caller-owned; the adapter owns only WebView2 COM references.
- Added a parent HWND subclass that tracks WM_SIZE, WM_DPICHANGED and WM_WINDOWPOSCHANGED, keeping a bounded inset child rectangle aligned with the client area. An explicit WM_DPICHANGED test and repeated pkg/ui attach/resize/detach cycles pass.
- Proved that Window.poll services WebView2 callbacks on the existing UI message pump. No second message loop or second top-level host is created for attached mode.
- Proved cancellation while environment creation is pending, callback drain, wrong-thread close rejection, navigation completion, and detach-before-Window.close().
- Ran the standalone native runtime suite and the pkg/ui attachment suite from the Blood integration executable.
- Recorded the actual WebView2 Runtime version in CI and uploaded the executable and test log as an Actions artifact.

**Verified CI:** [run 53072515265](https://github.com/diquu/Blood-WebView2/actions/runs/53071724683), commit b929f9b2f3003b58bb7c9a03a1c6e27b2775e3ab. Result: **44 native assertions + 13 pkg/ui assertions = 57 passed, 0 failed**.

**M0 boundaries that remain explicit:**
- The HWND resolver is an internal symbol in pinned Blood 0.0.29. It must be replaced by a supported, lifetime-safe public pkg/ui host contract before claiming general compatibility with future Blood releases.
- The child HWND is a separate native surface. This is a rectangular host attachment, not integration into the retained DirectComposition/D3D12 scene; clipping, transforms, arbitrary z-order composition and scene hit-testing are not solved.
- CI verifies parent/controller visibility state, bounds, navigation and lifecycle. It does not yet provide pixel-level screenshot assertions or interactive keyboard/focus/accessibility coverage.
- Callback-drain counters and repeated lifecycle tests passed; a dedicated native heap/COM leak sanitizer has not been run.

**Exit criteria:**
- [x] Reproducible Windows x64 build from a clean checkout.
- [x] Blood-driven integration test attaches WebView2 to a real pkg/ui-owned HWND.
- [x] Navigation completes through the existing pkg/ui message pump.
- [x] Controller teardown leaves parent HWND ownership with pkg/ui; detach occurs before parent close.
- [x] STA, owner-thread, invalid-host and asynchronous cancellation cases are tested.
- [x] Dynamic native and pkg/ui integration suites pass on the pinned Windows x64 toolchain.
- [x] Unverified compatibility and rendering assumptions are documented.

**Do not do in M0:** design a broad convenience API, implement every WebView2 interface, or claim performance superiority.

## M1 — Core bridge (v0.1)

Scope:
- Replace the prototype's internal blood_win_hwnd_for_host dependency with a supported, lifetime-safe Windows child-view contract in pkg/ui (or a documented adapter integration boundary).
- Environment creation options and lifecycle.
- Controller creation against an existing HWND/host reference.
- Bounds, visibility, focus and resize.
- Navigation, reload, stop and current URI.
- Explicit close/dispose and typed errors.
- Minimal sample application with clear ownership and failure behavior.

Design constraints:
- UI-thread affinity is enforced, not merely documented.
- No raw COM interface pointers escape the adapter.
- Native handles are opaque and ownership is explicit.
- Asynchronous completion is represented with the Blood mechanisms supported by the pinned compiler.
- A child WebView2 HWND must not be presented as scene-composited content.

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

1. M1: replace the internal HWND resolver with a supported pkg/ui host contract.
2. M1: design and implement the reusable Blood environment/controller API.
3. M2: add script and messaging APIs.
4. M3: establish benchmark baseline and optimize measured hot paths.
