# Maintained Blood source patch

This project temporarily carries a narrowly scoped patch for Blood's Windows `pkg/ui` host-lease contract. It is not an upstream Blood release and must not be represented as one.

## Immutable baseline

- Upstream repository: https://github.com/anomalyco/blood
- Release: `v0.0.29`
- Commit: `e81cbcb1b714fe58b5f7105029795fb684385674`
- Patch implementation: [apply-blood-host-lease.ps1](apply-blood-host-lease.ps1)
- Fetch/pin/prepare script: [prepare-blood-source.ps1](prepare-blood-source.ps1)

The Windows workflow fetches this exact commit, verifies the checked-out SHA, and runs the version-guarded patch script. The script requires unique source anchors before modifying `shell_win.c`, creates the public header, and fails closed if the upstream source shape differs. CI then runs `git diff --check` and builds the real `pkg/ui` package as a local workspace dependency. The temporary checkout is ignored by Git and recreated from scratch on each run.

## Patch contents

- Adds `pkg/ui/ui_win_host_lease.h`, a Windows-only C ABI with fixed-width lease token and result codes.
- Adds `blood_ui_win_host_lease_acquire` and `blood_ui_win_host_lease_release` in the actual Windows shell implementation.
- Acquires a real `UiHostTable` borrow; it does not return a copied/unpinned HWND.
- Keeps the host token distinct from both the HWND and the opaque lease token.
- Uses a separate locked lease registry so duplicate release cannot decrement another view's borrow.
- Rejects headless, stale/closing, foreign-process and wrong-owner-thread acquisitions.
- Rejects wrong-thread and duplicate releases without consuming a valid lease.
- Drops the registry lock and detaches/frees the lease record before ending the host-table borrow, because the final release can synchronously run deferred host teardown.

## Compatibility policy

1. Do not update the Blood revision without reviewing the upstream host-table and Windows shell lifecycle changes.
2. Update the immutable source SHA, patch script, API tests, and this document together.
3. CI must prove the exact source anchors are present, the patch script completes cleanly, and compile/link against the patched real `pkg/ui` source.
4. Keep the patch small; do not fork or copy the entire Blood repository into this project.
5. If upstream adopts an equivalent public API, compare semantics and tests before removing the patch. Do not silently switch to a similarly named but weaker HWND getter.

The patch is Windows-only. Non-Windows Blood package behavior is not changed. The project still supports Windows x64 only.

## Current validation status

The C header compile-time probe and dynamic lease contract probe have been added to the Windows CI path. The lease test covers zero-output initialization on invalid input, two independent leases for one host, distinct opaque tokens, same HWND/owner thread, wrong-thread release rejection without consumption, duplicate release rejection, stale token rejection, and continued host validity after both leases are released.

Deferred parent close while a lease is held, allocation-failure injection, repeated lease stress, and all async teardown/failure interleavings remain explicit M1 gates until they pass in CI.
