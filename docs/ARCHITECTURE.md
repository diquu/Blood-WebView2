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

### Native adapter

- COM apartment checks and WebView2 interface creation/calls.
- COM reference counting.
- Native WebView2 completion/event callbacks and their lifetimes.
- UTF-8 / UTF-16 conversion at the boundary.
- Mapping HRESULT and WebView2 errors to stable adapter error codes.
- HWND child placement and synchronization with the owning UI thread.

The adapter exposes opaque handles, not WebView2 COM pointers. The C ABI is deliberately small. The M0 prototype keeps WebView2 callbacks entirely in native C++; no callback function pointer or COM interface crosses back into Blood.

## Threading model

WebView2 controller operations are UI-thread-affine. The attached prototype creates and operates the controller on the same STA that owns the pkg/ui window. The adapter validates the COM apartment and compares the HWND's owner thread with the calling thread.

The pkg/ui Window.poll path pumps the existing Win32 message queue and delivers WebView2 completion callbacks. The attached adapter does not start another message pump. Calls from arbitrary Blood workers are rejected rather than silently marshalled or executed on the wrong apartment.

## Ownership and lifecycle

- pkg/ui owns the parent HWND and its lifetime.
- The adapter borrows the parent HWND and owns only WebView2 environment/controller/CoreWebView2 references.
- The Blood caller closes the adapter view before Window.close().
- The adapter removes its parent-window subclass and WebView2 event registration before releasing COM references.
- Pending async completion contexts retain their view state until callback completion; close marks the view cancelled, and callbacks that arrive afterward do not touch the parent.
- A parent WM_NCDESTROY removes the subclass and marks the view failed; normal caller behavior is still detach-before-close.
- Every adapter view handle is opaque. No COM pointer or HWND is exposed through the public C ABI.

The M0 prototype obtains a borrowed HWND using the internal blood_win_hwnd_for_host export from the exact pinned Blood 0.0.29 package. The host token itself is never reinterpreted as an HWND. The resolver's result is used only on the owning thread; windowed pkg/ui close is owner-thread-affine. This is a feasibility-only dependency, not a stable public contract. M1 must replace it with an explicit supported host lease/child-view API.

## Error model

The native layer returns stable integer error codes and preserves HRESULT values for diagnostics. The prototype distinguishes:
- invalid argument / invalid handle;
- wrong thread or apartment;
- unavailable or stale host;
- COM failure;
- asynchronous object not ready.

The public Blood API should map these to typed errors rather than exposing raw integers.

## String and buffer policy

Use UTF-8 in the public C ABI unless the pinned Blood FFI requires another explicit representation. Convert to UTF-16 only at Win32/WebView2 boundaries. Define whether each argument is borrowed for the duration of the call or copied/owned by the adapter.

Do not call a path zero-copy unless ownership and lifetime are proven end-to-end. WebView2 messages cross a browser-process boundary and may require serialization and IPC regardless of the host-side representation.

## Native ABI

Prefer a flat C ABI with:
- opaque pointer-sized handles;
- fixed-width integer types;
- explicit buffer pointer + length pairs;
- explicit callback function pointers + user context only where callback ownership is fully specified;
- stable error codes;
- explicit create/destroy functions.

Avoid exposing C++ classes, templates, exceptions, STL types or COM interfaces through the ABI. No C++ exception may cross an exported C function.

## Window integration

The pinned Blood 0.0.29 Windows pkg/ui implementation stores the HWND and owner thread in a private WinShell. Window.host_handle() is a generation-tagged UiHostTable token, not an HWND. The M0 proof resolves it through the internal blood_win_hwnd_for_host helper, rejects zero/stale/headless tokens, and validates the returned HWND with IsWindow, process ID and owner-thread checks.

The adapter attaches a WebView2 controller to that parent and uses a Win32 subclass to synchronize an inset client rectangle on WM_SIZE, WM_DPICHANGED and WM_WINDOWPOSCHANGED. Window.poll is the only message pump. CI confirms controller visibility, bounds, navigation completion, invalid-thread behavior, cancellation and detach ordering.

**Rendering limitation:** WebView2 is a separate native child surface. It is not automatically part of the Blood DirectComposition/D3D12 retained scene, and this prototype does not provide arbitrary scene clipping, transforms, texture composition, or hit-testing integration. Use it only as a bounded rectangular native region until a compositor design exists.

M0 is complete as a pinned feasibility spike. M1 must replace the internal resolver with a supported lifetime-safe pkg/ui contract before the integration can be treated as a stable reusable library.

## Security boundaries

Treat all page content and messages as untrusted. Never assume a web message is valid because it originated in the embedded page. Validate message shape, size, origin and allowed operations. Keep navigation, permissions, downloads and host-object access restrictive by default.
