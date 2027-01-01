# Decision 0002: Integrating WebView2 with pkg/ui Windows hosts

- Status: Accepted for the M0 feasibility prototype; public host contract remains deferred to M1
- Date: 2026-12-31
- Scope: Windows x64, Blood 0.0.29

## Context

The initial WebView2 adapter creates a standalone Win32 host window. The M0 goal is broader: prove that a Blood application can attach WebView2 to a real pkg/ui-owned window and service WebView2 callbacks through the existing UI loop.

The pinned Blood 0.0.29 Windows implementation in pkg/ui/win/shell_win.c:

- Allocates a private WinShell, creates the HWND, then publishes the shell through a generation-tagged UiHostTable.
- Stores the actual HWND and owner thread ID in WinShell.
- Returns the opaque host-table token from Window.host_handle(); it is not an HWND.
- Enforces owner-thread affinity for windowed close and destroys the HWND during shell teardown.
- Owns the WndProc and existing message pump.

**Never cast Window.host_handle() to HWND.** Doing so would reinterpret a generation-tagged capability as a native pointer and is invalid.

## M0 decision and evidence

For the pinned feasibility spike, the adapter calls Blood 0.0.29's internal blood_win_hwnd_for_host export, which resolves the token through the host table and returns the corresponding HWND for a live non-headless host. This helper is already an internal Windows integration point, but it is not a supported public pkg/ui API and may change without compatibility guarantees.

The adapter immediately validates:
- the HWND is live;
- it belongs to the current process;
- its owning thread is the calling thread;
- the caller is in an STA/Main STA apartment.

The adapter borrows the HWND and never destroys it. Windowed pkg/ui close is owner-thread-affine, so the prototype's same-thread usage prevents concurrent cross-thread host destruction. The caller must still close the WebView2 view before closing the Blood window. M1 must replace this internal resolver dependency with a documented host lease/child-view contract.

The prototype creates the controller asynchronously on the existing pkg/ui STA. A Win32 parent subclass synchronizes controller bounds on WM_SIZE, WM_DPICHANGED and WM_WINDOWPOSCHANGED. The existing Window.poll loop delivers WebView2 completion callbacks; the adapter starts no second message pump.

Verified in [Windows x64 CI run 53072515265](https://github.com/diquu/Blood-WebView2/actions/runs/53071724683): 44 standalone native assertions and 13 real pkg/ui assertions passed (57 total). Coverage includes headless/stale/zero host rejection, STA and owner-thread checks, asynchronous cancellation, controller visibility, WM_DPICHANGED and automatic bounds synchronization, local navigation completion, cross-thread close rejection, callback drain, repeated attach/detach and detach-before-parent-close.

## Rendering and composition limitation

The Windows pkg/ui renderer owns a DirectComposition/D3D12 surface associated with the top-level HWND. A WebView2 controller is a separate native child surface. It does not automatically participate in Blood's retained scene, clipping, transforms, or hit-testing, and can cover pixels rendered beneath it.

The M0 proof therefore supports only a bounded rectangular native child region. Full scene-level embedding, arbitrary transforms, clipping, z-order composition and texture interop are out of scope until a dedicated compositor design is justified. Interactive focus/keyboard/accessibility and pixel-level screenshot coverage remain future work.

## Consequences

- The host token is never reinterpreted as an HWND.
- Parent HWND ownership remains with pkg/ui; the adapter owns only WebView2 COM references.
- WebView2 operations and release remain on the owning STA.
- The existing pkg/ui message pump is reused.
- M0 feasibility is demonstrated, but the current internal resolver is not a stable public integration contract.
- M1 must establish a supported lifetime-safe host API before promising compatibility beyond the exact pinned Blood version.
