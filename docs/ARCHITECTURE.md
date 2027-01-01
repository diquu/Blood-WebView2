# Architecture

## Design target

A small, auditable bridge that lets Blood own application-level logic while a narrow native adapter handles WebView2 COM details.

## Responsibilities

### Blood layer

- Application-facing types and API.
- Explicit ownership and lifecycle.
- Validation that does not require COM.
- Typed errors and result mapping.
- High-level orchestration.
- UI host polling and application event flow.
- Acquire/release the Windows native child-view lease through the maintained public `pkg/ui` API patch, pinned to one immutable Blood source revision.

### Native adapter

- COM apartment checks and WebView2 interface creation/calls.
- COM reference counting.
- Native WebView2 completion/event callbacks and their lifetimes.
- UTF-8 / UTF-16 conversion at the boundary.
- Mapping HRESULT and WebView2 errors to stable adapter error codes.
- HWND child placement and synchronization with the owning UI thread.
- Hold the pkg/ui host lease across all async operations and release it only after native teardown.

The adapter exposes opaque handles, not WebView2 COM pointers. The C ABI is deliberately small. WebView2 callbacks remain native C++; no callback function pointer or COM interface crosses back into Blood.

## Threading model

WebView2 controller operations are UI-thread-affine. The attached prototype creates and operates the controller on the same STA that owns the pkg/ui window. The adapter validates the COM apartment and owner thread before native operations. Calls from arbitrary Blood workers are rejected rather than silently marshalled or executed on the wrong apartment.

The existing pkg/ui Window.poll path pumps the Win32 message queue and delivers WebView2 completion callbacks. The attached adapter does not start another message pump.

## Ownership and lifecycle

- pkg/ui owns the parent HWND and its lifetime.
- M0 borrowed the parent HWND through an internal, version-pinned resolver; that path is retained only as historical feasibility evidence.
- M1's maintained Blood patch exposes a scoped `BloodUiWinHostLease` backed by `UiHostTable`'s in-flight borrow. A successful lease pins the host shell and parent HWND until its matching release.
- The adapter owns the lease while the WebView2 environment/controller and async callback contexts may access the host.
- The adapter owns WebView2 environment/controller/CoreWebView2 references and event registrations.
- Close order: stop accepting operations and mark the view closing; remove the parent subclass and WebView2 event handlers; close the controller; release COM references; then release the host lease. Callback contexts may remain retained briefly after lease release only when their first action is to observe the closing state and return without touching the parent HWND, controller or other host-owned state. The integration suite exercises this late-callback path.
- A close requested re-entrantly while a lease is held must be deferred by pkg/ui until the last owner-thread lease is released.
- Lease release is owner-thread-affine and exactly-once. Wrong-thread release must not consume the lease.
- No COM pointer or HWND is exposed through Blood's public application-level API.

## Host lease contract status

Blood 0.0.29 upstream commit `e81cbcb1b714fe58b5f7105029795fb684385674` exposes no public child-view lease. This repository carries a minimal patch adding `pkg/ui/ui_win_host_lease.h` and `blood_ui_win_host_lease_acquire/release`, backed by the actual Windows `UiHostTable`. The patch is applied in CI to the pinned upstream source and the real patched `pkg/ui` package is used as a local workspace dependency. This is a maintained downstream patch, not an upstream-supported Blood API. M1's complete static and dynamic lifetime/failure-path matrix passed in [CI run 53080273917](https://github.com/diquu/Blood-WebView2/actions/runs/53080273917). A fake provider or wrapper around the old resolver is not used.

## Error model

The native layer returns stable integer error codes and preserves HRESULT values for diagnostics. The public Blood API should map these to typed errors rather than exposing raw integers. Host errors must distinguish invalid/stale, headless, closing, wrong-thread and unavailable-contract conditions.

## String and buffer policy

Use UTF-8 in the public C ABI unless the pinned Blood FFI requires another explicit representation. Convert to UTF-16 only at Win32/WebView2 boundaries. Define whether each argument is borrowed for the duration of the call or copied/owned by the adapter.

Do not call a path zero-copy unless ownership and lifetime are proven end-to-end. WebView2 messages cross a browser-process boundary and may require serialization and IPC regardless of the host-side representation.

## Native ABI

Prefer a flat C ABI with:
- opaque pointer-sized or fixed-width handles;
- explicit buffer pointer + length pairs;
- explicit callback function pointers + user context only where callback ownership is fully specified;
- stable error codes;
- explicit create/destroy functions.

Avoid exposing C++ classes, templates, exceptions, STL types or COM interfaces through the ABI. No C++ exception may cross an exported C function.

## Window integration

The M0 prototype used Blood 0.0.29's private resolver to obtain a borrowed HWND from the opaque generation-tagged host token. M1 removes that dependency: the adapter calls the public lease API, which borrows the real shell from `UiHostTable`, validates its generation/closing state, rejects headless and foreign-thread hosts, and returns an HWND valid only while the opaque lease remains active. The host token itself is never reinterpreted as an HWND.

The controller is a bounded rectangular native child surface. A Win32 subclass synchronizes bounds on WM_SIZE, WM_DPICHANGED and WM_WINDOWPOSCHANGED. Window.poll remains the only message pump.

**Rendering limitation:** WebView2 is a separate native child surface. It is not automatically part of the Blood DirectComposition/D3D12 retained scene, and this prototype does not provide arbitrary scene clipping, transforms, texture composition, or hit-testing integration.

## Security boundaries

Treat all page content and messages as untrusted. Never assume a web message is valid because it originated in the embedded page. Validate message shape, size, origin and allowed operations. Keep navigation, permissions, downloads and host-object access restrictive by default.
