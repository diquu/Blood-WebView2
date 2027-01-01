# Implementation plan

Status: M0 feasibility and M1 host-lease integration are complete for Windows x64 using the maintained downstream patch pinned to Blood 0.0.29. No performance guarantee is implied.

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

<badge>Completed · 2027-01-01</badge>

**Objective:** replace the internal resolver with a real, documented downstream `pkg/ui` lease and make the attached controller's ownership and failure paths reusable and auditable.

### Dependency gate: maintained Blood host lease

Blood 0.0.29 does not expose a public Windows child-view lease. Its internal `UiHostTable` provides scoped borrows and deferred same-thread close. The project now maintains a minimal patch against immutable upstream commit `e81cbcb1b714fe58b5f7105029795fb684385674`; the patch adds a public C header and owner-thread-affine acquire/release exports backed by that real table. The Windows workflow checks out that exact source, runs the version-guarded source patch script with unique-anchor checks, and builds the actual `pkg/ui` package as a workspace path dependency.

This is a maintained patch, not an upstream release. The patch must stay minimal, be reviewed against each Blood upgrade, and never silently rebase onto a newer tag. See `patches/README.md` and ADR 0003.

### Work in this branch

- [x] Inspect the exact Blood 0.0.29 host table, owner-thread checks, and deferred-close semantics.
- [x] Specify a native Windows host-lease contract, lifetime semantics, error model, and static/dynamic test matrix (ADR 0003).
- [x] Pin the upstream Blood source revision and add a reproducible CI patch-application script.
- [x] Add the public C header and Windows exports backed by a real `UiHostTable` borrow.
- [x] Remove the private HWND resolver from the production adapter and package FFI symbol list.
- [x] Hold the lease from before async environment creation until COM/subclass teardown.
- [x] Add strict C ABI compile-time assertions and a dynamic multi-lease / wrong-thread / duplicate-release / stale-token test.
- [x] Add deferred parent-close while a lease is held, headless lease rejection, allocation-failure injection and failure-path coverage.
- [x] Add repeated lease acquire/release stress and verify the host-table borrow/lease registry drains after success and failure paths.
- [x] Exercise synchronous/asynchronous environment and controller failure paths, multiple independent views, and late callbacks after parent close.
- [x] Run the expanded Windows CI suite successfully against the patched real `pkg/ui` package; retain the CI run as acceptance evidence.
- [x] Publish the supported Blood source revision, patch application steps and compatibility policy.

### Further API scope (not claimed complete by M1)

- Environment creation options and deterministic lifetime.
- Controller creation against a leased existing host.
- Bounds, visibility, focus and resize.
- Navigation, reload, stop and current URI.
- Explicit close/dispose and typed errors.
- Minimal sample application with clear ownership and failure behavior.

### M1 acceptance criteria

- The adapter no longer links to an internal Blood implementation symbol.
- The real pkg/ui host reference cannot be destroyed while an attached view may access it; late callback contexts are inert before the view releases its lease.
- Stale, headless, closing and wrong-thread cases fail safely.
- Attach, resize/DPI, navigation and detach tests pass against the actual supported pkg/ui implementation.
- Static ABI checks and dynamic Windows x64 tests pass.
- CI proves every successful lease is released exactly once on success and all failure paths.
- Supported Blood revision, compatibility and known rendering limits are documented.

**Verified M1 acceptance:** [Windows x64 CI run 53080969349](https://github.com/diquu/Blood-WebView2/actions/runs/53080969349), commit `7773babaa88a8562c16c06083fe396fc80b54686`. Result: **44 native + 19 pkg/ui assertions = 63 passed, 0 failed**. The workflow applied the patch to pinned Blood commit `e81cbcb1b714fe58b5f7105029795fb684385674`, compiled the C ABI probe and C++ adapter, checked/built the Blood example and integration runner, ran all dynamic tests, and uploaded the Windows artifacts.

M1 completion means the host lease and rectangular child-view lifecycle are validated for this pinned downstream patch. It does not mean the API is upstream in Blood, nor that scene-level composition or interactive keyboard/focus/accessibility/pixel automation is complete.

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
