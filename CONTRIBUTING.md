# Contributing

Thanks for your interest in Blood WebView2. The project is in pre-alpha feasibility work.

## Before opening a pull request

- Read the README, implementation plan and architecture decision.
- Keep changes scoped and explain the problem they solve.
- Do not invent Blood syntax: include the compiler version and a reproducible build when adding Blood code.
- Do not claim performance improvements without benchmark evidence.
- Include lifecycle and error-path tests for native resource changes.
- Document thread-affinity and ownership requirements for new APIs.

## Development priorities

The first priority is M0: prove Windows x64 FFI, HWND integration, COM apartment/message-pump integration and a complete create/navigate/close lifecycle.

## Code quality

- No C++ exceptions across the C ABI.
- No raw COM interfaces in the public Blood API.
- No callback after its registration context has been released.
- No undocumented borrowed-buffer lifetime.
- No WebView2 operation from an arbitrary thread.
- No performance optimization without a before/after measurement.

## Pull requests

Describe:
1. what changed and why;
2. compiler, SDK and runtime versions;
3. how to build and test;
4. ownership/threading implications;
5. benchmark evidence, if performance is mentioned;
6. known limitations.
