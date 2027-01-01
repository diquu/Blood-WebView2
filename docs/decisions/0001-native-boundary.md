# ADR 0001: Keep the WebView2 native boundary narrow

- Status: Accepted after M0 feasibility validation
- Date: 2026-12-31

## Context

WebView2 is a COM-based Windows component. Blood should provide an idiomatic API, but directly exposing COM interfaces, C++ object layouts or callback ABI details would couple the public package to implementation details and make ownership harder to audit.

## Decision

Use a small C++ adapter with a flat C ABI between Blood and WebView2.

The adapter will:
- expose opaque handles and fixed-width values;
- own COM interface pointers and reference counting;
- enforce or verify UI-thread affinity;
- translate HRESULT and WebView2 completion results into stable error codes;
- own callback trampolines and prevent callbacks after teardown;
- avoid C++ exceptions crossing the C ABI.

Blood will own the public API, application-level state and explicit lifecycle. The M0 proof validated Blood 0.0.29 extern service declarations, fixed-width C ABI calls and static-library linking on Windows x64. Native WebView2 callbacks remain native C++ callbacks; no callback ABI into Blood is required by the current spike.

## Why not a large C++ runtime?

A large native runtime would duplicate application-level logic and create a second framework to maintain. Start with the smallest adapter that proves the integration. Add native complexity only when a measured requirement justifies it.

## Consequences

Positive:
- Small and auditable interop surface.
- COM details remain private.
- Easier to test adapter behavior against a C++ reference.
- Public API can evolve independently from internal COM implementation.

Trade-offs:
- A C ABI adapter still incurs boundary costs.
- Callback and ownership semantics require careful design.
- Some features may need additional native shims where the C ABI cannot express SDK behavior cleanly.

## Revisit when

- Blood gains a stable, well-supported direct COM/Windows ABI integration;
- benchmarks show the adapter is a material bottleneck;
- a feature cannot be implemented safely through the current ABI.
