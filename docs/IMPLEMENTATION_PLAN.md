# Implementation plan

Status: M0 feasibility is complete for the pinned Windows x64 proof of concept. M1 is in progress on a separate branch; its central acceptance gate depends on a public host-lease API being implemented by upstream Blood `pkg/ui`. No performance guarantee is implied.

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
- Proved that Window.poll services WebView2 callbacks on the existing pkg/ui loop. The attached adapter starts no second message pump.
- Proved cancellation while environment creation is pending, callback drain, wrong-thread close rejection, navigation completion, and detach-before-Window.close().
- Ran the standalone native runtime suite and the pkg/ui attachment suite from the Blood integration executable.

**Verified CI:** [run 53072909123](https://github.com/diquu/Blood-WebView2/actions/runs/53072909123), commit `4dea3bd136987e66aab115032fc640630d199866`. Result: **44 native assertions + 13 pkg/ui assertions = 57 passed, 0 failed**.

**M0 boundaries that remain explicit:**
- The HWND resolver is an internal symbol in pinned Blood 0.0.29. It must be replaced by a supported, lifetime-safe public pkg/ui host contract before the integration can be treated as stable.
- The child HWND is a separate native surface. This is a rectangular host attachment, not integration into the retained DirectComposition/D3D12 scene; clipping, transforms, arbitrary z-order composition and scene hit-testing are not solved.
- CI verifies parent/controller visibility state, bounds, navigation and lifecycle. It does not yet provide pixel-level screenshot assertions or interactive keyboard/focus/accessibility coverage.
- Callback-drain counters and repeated lifecycle tests passed; a dedicated native heap/COM leak sanitizer has not been run.

## M1 — Core bridge (v0.1)

**Objective:** replace the internal resolver with a real, supported pkg/ui lease and make the attached controller's ownership and failure paths reusable and auditable.

### Dependency gate: upstream Blood host lease

Blood 0.0.29 does not expose a public Windows child-view lease. Its internal `UiHostTable` already provides scoped borrows and deferred same-thread close, but `blood_win_hwnd_for_host` / `ui_win_hwnd_for_host` are implementation details. ADR 0003 specifies the required upstream contract and test matrix.

M1 must not claim completion using a local test double, a renamed private resolver, or an unpinned patch. The supported options are:
1. consume a released upstream Blood API; or
2. explicitly pin and maintain a fork/patch of Blood, with the maintenance and compatibility cost documented.

### Work in this branch

- [x] Inspect the exact Blood 0.0.29 host table, owner-thread checks, and deferred-close semantics.
- [x] Specify a native Windows host-lease contract, lifetime semantics, error model, and static/dynamic test matrix (ADR 0003).
- [ ] Obtain an upstream implementation/released API or establish an explicitly maintained Blood fork.
- [ ] Remove every production adapter reference to `blood_win_hwnd_for_host` and `ui_win_hwnd_for_host`.
- [ ] Keep the lease held across asynchronous environment/controller creation and all callback lifetimes.
- [ ] Release the lease only after event/subclass removal, controller close, COM release, and callback drain.
- [ ] Add deterministic lease tests: stale/headless/closing, wrong-thread acquire/release, duplicate release, multiple leases, deferred close, generation reuse, allocation failure, and stress.
- [ ] Extend Blood-driven tests for async failure/cancellation, multiple views, close reentrancy, resize/DPI, navigation and repeated teardown.
- [ ] Add static ABI/export checks and a forbidden-private-symbol check to CI.
- [ ] Publish the supported Blood revision and compatibility policy.

### Core API after the lease gate

- Environment creation options and deterministic lifetime.
- Controller creation against a leased existing host.
- Bounds, visibility, focus and resize.
- Navigation, reload, stop and current URI.
- Explicit close/dispose and typed errors.
- Minimal sample application with clear ownership and failure behavior.

### M1 acceptance criteria

- The adapter no longer links to an internal Blood implementation symbol.
- The real pkg/ui host reference cannot be destroyed while an attached view or async callback still holds its lease.
- Stale, headless, closing and wrong-thread cases fail safely.
- Attach, resize/DPI, navigation and detach tests pass against the actual supported pkg/ui implementation.
- Static ABI checks and dynamic Windows x64 tests pass.
- CI proves every successful lease is released exactly once on success and all failure paths.
- Supported Blood revision, compatibility and known rendering limits are documented.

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
