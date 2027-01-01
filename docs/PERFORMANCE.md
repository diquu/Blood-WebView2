# Performance policy and benchmark plan

## Principle

Optimize the bridge, not the browser engine. Blood WebView2 cannot claim that it makes Chromium rendering or JavaScript execution intrinsically faster. It can aim to minimize host-side overhead, allocations, copies, dispatch work and lifecycle costs.

No numerical performance claim is valid until measured against a comparable native C++ host.

## Reference implementation

Build a small C++ reference host using:
- the same WebView2 SDK version;
- the same WebView2 Runtime;
- the same Windows build and machine;
- equivalent window/controller options;
- equivalent page content and network conditions;
- equivalent release compiler settings.

Record all versions and machine details with each benchmark run.

## Benchmarks

| Benchmark | Measurement | Notes |
|---|---|---|
| Environment startup | wall-clock latency | cold and warm, separately |
| Controller creation | wall-clock latency | exclude or include environment by separate case |
| First navigation | time to NavigationCompleted | use local deterministic page |
| Script execution | completion latency | fixed script and payload |
| Message round trip | p50/p95/p99 latency | fixed-size messages |
| Message throughput | messages/second | report payload size and duration |
| Memory | process private bytes / working set | baseline and incremental |
| Host allocations | allocation count/bytes | where measurable |
| Lifecycle stress | create/close cycles and retained memory | include callback teardown |
| UI responsiveness | dispatch delay / frame responsiveness | avoid blocking UI thread |

## Optimization hypotheses to test

1. Keep the C ABI narrow and avoid unnecessary transitions.
2. Reuse environment objects when the SDK's lifecycle and configuration permit it.
3. Avoid repeated UTF-8/UTF-16 conversions by defining clear ownership and encoding contracts.
4. Reuse bounded buffers for host-side message processing where safe.
5. Batch high-frequency host-to-page operations when semantics permit.
6. Avoid per-event heap allocation in callback dispatch if measurements show it is material.
7. Keep tracing and diagnostics out of the hot path in release mode.

These are hypotheses, not guaranteed wins. Benchmark before and after each optimization.

## Correctness constraints

Performance work must not:
- violate WebView2 UI-thread requirements;
- retain callback contexts after close;
- expose borrowed memory beyond its lifetime;
- introduce unbounded queues;
- starve the UI message pump;
- weaken origin or message validation;
- trade deterministic teardown for speed.

## Reporting

Every published result should include:
- commit SHA;
- Blood compiler revision;
- C/C++ compiler and flags;
- WebView2 SDK and Runtime versions;
- Windows version and hardware;
- test page and payload sizes;
- warm-up and sample counts;
- median and p95/p99 where appropriate;
- raw output or scripts to reproduce.

Avoid single-number marketing claims. Compare distributions and disclose regressions.
