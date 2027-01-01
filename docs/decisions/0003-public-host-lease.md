# Decision 0003: Public Windows pkg/ui host lease for native child views

- Status: Accepted for the maintained downstream Blood 0.0.29 patch; M1 Windows x64 acceptance verified in CI
- Date: 2027-01-01
- Scope: Windows x64, Blood 0.0.29 at upstream commit `e81cbcb1b714fe58b5f7105029795fb684385674`

## Context

M0 proves that a WebView2 controller can be attached to the real `pkg/ui` HWND, but the adapter imports `blood_win_hwnd_for_host`, an implementation symbol rather than a supported integration contract. The `Window.host_handle()` value is a generation-tagged `UiHostTable` capability and must never be cast to `HWND`.

Blood's current Windows host table already has the primitive needed for a safe contract: a scoped borrow pins the shell while the host is live, and a same-thread re-entrant close is deferred until the outermost borrow ends. The upstream public surface does not expose that primitive as a native child-view lease. This project therefore carries a minimal patch against a fixed upstream commit, documented in `patches/README.md`.

A plain HWND getter is insufficient. It returns a borrowed pointer without pinning the shell, so an asynchronous WebView2 environment/controller callback can race parent destruction. A copied HWND, `IsWindow` check, owner-thread check, or adapter-side subclass does not close that lifetime race.

## Decision

Add a Windows-only native integration API to `pkg/ui` backed by the existing host-table borrow mechanism. This API is a native interoperability boundary, not a new general-purpose Blood-level raw-handle API. The project-maintained patch implements this contract in the pinned Blood source tree. It is not claimed to be an upstream-supported API.

Implemented downstream C ABI:

```c
typedef uint64_t BloodUiWinHostLease;

typedef enum BloodUiWinHostLeaseResult {
    BLOOD_UI_WIN_HOST_LEASE_OK = 0,
    BLOOD_UI_WIN_HOST_LEASE_INVALID_ARGUMENT = 1,
    BLOOD_UI_WIN_HOST_LEASE_INVALID_HOST = 2,
    BLOOD_UI_WIN_HOST_LEASE_HEADLESS = 3,
    BLOOD_UI_WIN_HOST_LEASE_WRONG_THREAD = 4,
    BLOOD_UI_WIN_HOST_LEASE_CLOSING = 5,
    BLOOD_UI_WIN_HOST_LEASE_OUT_OF_MEMORY = 6,
    BLOOD_UI_WIN_HOST_LEASE_INVALID_LEASE = 7
} BloodUiWinHostLeaseResult;

BloodUiWinHostLeaseResult blood_ui_win_host_lease_acquire(
    uint64_t host_token,
    BloodUiWinHostLease *out_lease,
    void **out_hwnd,
    uint32_t *out_owner_thread_id);

BloodUiWinHostLeaseResult blood_ui_win_host_lease_release(
    BloodUiWinHostLease lease);
```

The HWND is returned only to native consumers and is borrowed, valid only while the matching lease remains held. The lease token is opaque, nonzero, generation-safe and must not be interpreted as a pointer or HWND. Acquire and release are owner-thread-only. Acquire validates the host-table generation, non-closing state, non-headless shell, live HWND, current process and owner thread before publishing a lease.

The implementation must hold a real `UiHostTable` borrow for the full lease lifetime. Use one lease per attached child view; do not share or implicitly ref-count a lease in the adapter. Releasing the last lease on the closer thread may complete a previously deferred `Window.close()`; therefore the lease registry must be unlocked and its record detached before calling `ui_host_table_end_borrow`, because that call may destroy the shell and HWND. A failed/wrong-thread release must leave the lease intact so the owning thread can still release it.

No caller may retain the HWND after release. The host owns and destroys the HWND; the lease owns only the right to keep its host shell alive. The WebView2 adapter owns COM references and its child controller, and must detach/close the controller before releasing the host lease.

## Required lifecycle semantics

1. Acquire only from the live host's owning UI thread.
2. A successful lease pins the shell and HWND against destruction.
3. A host entering close state rejects new leases immediately. A close request while a lease is active is deferred; it does not implicitly close or dispose the external child view. The application must detach/close the WebView2 view before or as part of its window shutdown path, otherwise the lease intentionally keeps the host alive.
4. If close is re-entered on the lease-owning thread, pkg/ui defers shell destruction until the final matching lease is released.
5. If close is attempted from a disallowed thread, pkg/ui preserves its existing wrong-thread behavior.
6. Release is exactly-once and owner-thread-affine. Invalid, stale, duplicate and wrong-thread release attempts do not consume a valid lease.
7. The final release drains the underlying host-table borrow and may synchronously complete deferred close. The caller must not touch the host or HWND afterward.
8. No second message pump is introduced. Existing `Window.poll` remains the callback/message pump.
9. The API does not promise scene-level composition, clipping, transforms, or DirectComposition/D3D12 texture interop.

## Adapter integration

The adapter stores the opaque lease alongside its WebView2 view state from before asynchronous environment creation until the view is closing and:
- the parent subclass and WebView2 event handlers have been removed;
- controller `Close()` has completed;
- controller, CoreWebView2 and environment COM references have been released;
- every callback that can access the parent/controller is either completed or guaranteed to observe `closing` and return without dereferencing host-owned state.

Only then does it call the lease release function. A callback context may remain retained after release, but it must be inert and must not access the parent HWND, controller, or lease. The parent-close-during-async-attach integration test validates this ordering. The adapter must not fall back to the old HWND resolver if lease acquisition is unavailable; it returns a typed host-contract-unavailable error instead.

The lease remains held for every callback path that may dereference the parent HWND. The close path first marks the view closing, removes the parent subclass and event handlers, closes the controller, and releases the COM references. Every late callback must test the closing state before touching the parent/controller and become inert once closing begins. Callback contexts may outlive the lease only if that invariant is proven and tested; they must not dereference the HWND or host after lease release. The implementation must not release the lease while any callback can still touch the host.

## Test matrix

### Static / compile-time checks
- C and C++ consumers include the public header without C++-only types.
- Fixed-width ABI types and enum values are stable; no HWND, COM pointer, C++ class or STL type crosses the Blood-language FFI surface.
- Windows-only declarations are guarded and non-Windows builds remain unchanged.
- Exported symbols are present in the Windows pkg/ui library and declared in its public native header.
- The production adapter contains no reference to `blood_win_hwnd_for_host` or `ui_win_hwnd_for_host`.
- The adapter does not cast `Window.host_handle()` to HWND.
- Every successful acquire path has exactly one release path, including allocation failure and async initialization failure.

### Deterministic native pkg/ui tests
- zero, malformed, stale-generation, already-closing and headless host tokens;
- valid lease returns an HWND in the current process and the expected owner thread;
- acquire from a foreign thread is rejected;
- release from a foreign thread is rejected without consuming the lease;
- duplicate release and unknown lease tokens are rejected;
- two or more simultaneous leases require all releases before deferred close completes;
- a close request while a lease is active is deferred but does not silently dispose the external child view; the owner can still close the view and release the lease;
- HWND remains live while a lease is held;
- close called re-entrantly while leased is deferred; final release completes destruction exactly once;
- repeated acquire/release and acquire/close/release cycles, including allocation-failure injection;
- generation reuse cannot make an old lease valid for a new host;
- no leaked host-table borrow or lease record after every failure path.

### Blood-driven WebView2 integration tests
- real `Window.host_handle()` lease acquire and WebView2 attach on the same STA;
- asynchronous environment pending while a lease is held;
- close requested during environment creation, with parent HWND remaining alive until controller teardown and lease release;
- controller creation failure and environment creation failure both release the lease exactly once;
- successful navigation, resize, DPI change, visibility and detach;
- multiple views/leases on one parent and repeated attach/detach stress;
- parent close after detach, with no callback touching a dead HWND;
- pending callback count and lease count return to zero on every terminal path.

Blood 0.0.29 already has host-table unit tests for generation/ABA fencing (including wraparound), nested deferred close, borrow rejection after close begins, cross-thread drain ordering, bogus cross-thread end-borrow isolation and borrower overflow. The lease implementation must preserve those existing invariants and add lease-registry/API-specific coverage rather than replacing the upstream tests.

Tests must be split between deterministic hidden/native host tests and a separate visible desktop suite. Avoid network navigation; use local HTML and bounded waits. Do not infer pixel correctness from HWND visibility or bounds checks.

## Compatibility and release policy

M1 is accepted for the explicitly maintained downstream patch against Blood 0.0.29 commit `e81cbcb1b714fe58b5f7105029795fb684385674`. The complete static/dynamic Windows x64 matrix passed in [CI run 53080273917](https://github.com/diquu/Blood-WebView2/actions/runs/53080273917): 44 native and 19 pkg/ui assertions, 63 total, 0 failures. The workflow builds the actual patched `pkg/ui` source; it does not use a fake provider or a shim around the old internal resolver.

This is not an upstream Blood API or a compatibility promise from the Blood maintainers. The project owns the patch maintenance cost: every Blood version change requires reviewing host-table generation, borrow/deferred-close semantics, Windows shell ownership and the full test matrix before changing the pin. If the patch cannot be maintained or an equivalent upstream API is adopted, compare semantics and tests before replacing it. Never silently fall back to the private HWND resolver.
