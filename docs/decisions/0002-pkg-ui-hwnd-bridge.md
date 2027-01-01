# Decision 0002: Integrating WebView2 with pkg/ui Windows hosts

- Status: Proposed
- Date: 2026-12-31
- Scope: Windows x64, Blood 0.0.29

## Context

The WebView2 adapter currently creates and owns a separate Win32 top-level host window. The first end-to-end CI run proves that this standalone path can create WebView2, navigate, exchange messages, and tear down successfully.

The pinned Blood 0.0.29 `pkg/ui` Windows implementation has its own native window shell in `pkg/ui/win/shell_win.c`:

- `blood_ui_open` allocates a private `WinShell`, creates the HWND, then publishes the shell through a generation-tagged `UiHostTable`.
- `WinShell` stores the actual `HWND` and its owner thread ID.
- `Window.host_handle()` returns the generation-tagged host-table token, not an HWND.
- The shell's close path is owner-thread-affine for windowed hosts and destroys the HWND as part of shell teardown.
- The Windows shell owns its WndProc and message pump. The UI poll path is therefore the natural place for WebView2's STA work only when WebView2 is attached to that same owning thread.

**Never cast `Window.host_handle()` to `HWND`.** It is an opaque capability-like token into a private handle table. Treating it as a native handle is invalid and can become a memory-safety bug.

The pinned package does not expose a supported public accessor or child-view attachment contract for the HWND. A private field or symbol lookup is not an acceptable integration boundary.

## Decision

Keep the standalone host path working, but do not claim that it is integrated with `pkg/ui`.

The next integration prototype must add an explicit, narrow Windows host bridge at the `pkg/ui` boundary. Preferred shape:

1. A Blood-owned Windows-only API resolves a live window token to a validated native host reference on the owner thread. It must reject zero, stale, headless, closing, and wrong-thread handles.
2. The native side returns a borrowed HWND valid only while the corresponding `pkg/ui` window remains open. The caller must not destroy it, retain it past host teardown, or call it from a worker thread.
3. WebView2 environment/controller creation, controller operations, event callbacks, and release run on that same STA thread.
4. The adapter does not start a second top-level window or a competing message loop for this attached mode.
5. A separate child-view placement contract is required before calling this visually embedded. It must define client-area bounds, resize/DPI updates, z-order, focus/keyboard routing, and deterministic detach-before-window-close behavior.

A simple `blood_ui_get_hwnd(host)` export may be useful for the first proof, but it is not by itself a complete public API. Prefer a scoped attach/detach or native-child-view contract over encouraging application code to retain raw HWND values.

## Rendering and composition caveat

The Windows `pkg/ui` renderer owns a DirectComposition/D3D12 surface associated with the same top-level HWND. A WebView2 controller is a separate native child surface. Creating it with the parent HWND does not automatically make it part of Blood's retained scene, clipping, transforms, or hit-testing model. A child WebView2 can cover Blood-rendered pixels beneath it.

Therefore the first prototype must prove a deliberately bounded rectangular child region and verify that it does not break surrounding Blood UI. Full scene-level embedding, arbitrary transforms, clipping, or texture composition are explicitly out of scope until a real compositor interop design is justified.

## Required prototype tests

- Obtain the host reference on the owning thread; reject stale, headless, and wrong-thread requests.
- Confirm the returned HWND with `IsWindow` and `GetWindowThreadProcessId`.
- Create the WebView2 controller on the same STA thread as the Blood window.
- Resize and move the child view through repeated window resize and DPI changes.
- Verify focus entry/exit, Tab traversal, keyboard accelerators, mouse hit testing, and close ordering.
- Close/detach the WebView2 child before `Window.close()`; prove no callback touches freed host state.
- Verify the existing `pkg/ui` message pump services WebView2 callbacks without a second pump.
- Keep the existing standalone host tests as an independent fallback.

## Consequences

- No unsafe reinterpretation of the Blood host token.
- No claim of `pkg/ui` integration until the native bridge and child-view contract exist.
- The adapter remains usable as a standalone WebView2 window in the meantime.
- Any change to Blood's `pkg/ui` ABI must be version-pinned and tested against the exact package used by the application.
