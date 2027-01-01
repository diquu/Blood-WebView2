# Architecture

## Design target

A small, auditable bridge that lets Blood own application-level logic while a narrow native adapter handles WebView2 COM details.

```text
Blood application
    |
    v
Blood public API
    |
    | narrow, documented C ABI
    v
Native adapter (C++ / COM)
    |
    v
WebView2 SDK -> WebView2 Runtime
```

## Responsibilities

### Blood layer

- Application-facing types and API.
- Explicit ownership and lifecycle.
- Validation that does not require COM.
- Typed errors and result mapping.
- User callbacks, where supported safely by the pinned Blood toolchain.
- High-level orchestration.

### Native adapter

- COM initialization policy and apartment checks.
- WebView2 interface creation and calls.
- COM reference counting.
- Callback trampolines and lifetime management.
- UTF-8 / UTF-16 conversion at the boundary.
- Mapping HRESULT and WebView2 errors to stable adapter error codes.
- UI-thread dispatch and native message pump integration.

The adapter should expose opaque handles, not WebView2 COM pointers. The C ABI should be versioned and deliberately small.

## Threading model

WebView2 controller operations are UI-thread-affine. The initial implementation should use one owning UI thread per host window/controller and ensure all WebView2 calls and event registration/removal happen on that thread.

Background work may prepare data, but it must marshal operations to the owning UI thread. The adapter must not silently call COM from arbitrary Blood worker threads.

The host must provide a functioning Windows message pump. M0 must determine how this integrates with the current Blood `pkg/ui` event loop. If the existing loop cannot safely host WebView2, the project must document and implement the smallest supported integration rather than inventing a second competing loop.

## Ownership and lifecycle

- Every opaque handle has one documented owner.
- Close is explicit and idempotent where practical.
- Event tokens are removed before callback context is released.
- Callback user data remains alive until unregistration/completion is confirmed.
- COM references are released deterministically.
- No callback may enter Blood after its owning object has been closed.
- Reentrant callbacks must not deadlock the UI dispatcher.

## Error model

The native layer returns stable error codes and optional diagnostic information. HRESULT values may be preserved for debugging but should not be the only public error abstraction.

Errors should distinguish at least:
- invalid argument / invalid handle;
- wrong thread or apartment;
- initialization failure;
- runtime unavailable;
- controller creation failure;
- navigation/script failure;
- closed/disposed object;
- callback or dispatch failure.

## String and buffer policy

Use UTF-8 in the public C ABI unless the pinned Blood FFI requires another explicit representation. Convert to UTF-16 only at Win32/WebView2 boundaries. Define whether each argument is borrowed for the duration of the call or copied/owned by the adapter.

Do not call a path zero-copy unless ownership and lifetime are proven end-to-end. WebView2 messages cross a browser-process boundary and may require serialization and IPC regardless of the host-side representation.

## Native ABI

Prefer a flat C ABI with:
- opaque pointer-sized handles;
- fixed-width integer types;
- explicit buffer pointer + length pairs;
- explicit callback function pointers + user context;
- stable error codes;
- explicit create/destroy functions.

Avoid exposing C++ classes, templates, exceptions, STL types or COM interfaces through the ABI. No C++ exception may cross an exported C function.

## Window integration

The controller needs a valid parent HWND and bounds. In the pinned Blood 0.0.29 Windows `pkg/ui` implementation, `Window.host_handle()` is an opaque generation-tagged `UiHostTable` token, not an HWND; the actual HWND and owner thread live privately in `WinShell` inside `pkg/ui/win/shell_win.c`. The token must never be cast to HWND. No supported public HWND accessor or child-view attachment contract is exposed by this pinned package. See [Decision 0002](decisions/0002-pkg-ui-hwnd-bridge.md) for the required narrow Windows-only bridge and the DirectComposition/child-HWND composition caveat. The green CI integration suite currently validates only an independent native test HWND. M0 is not complete until a real `pkg/ui` window can host and correctly lay out WebView2 without a competing message pump.

## Security boundaries

Treat all page content and messages as untrusted. Never assume a web message is valid because it originated in the embedded page. Validate message shape, size, origin and allowed operations. Keep navigation, permissions, downloads and host-object access restrictive by default.
