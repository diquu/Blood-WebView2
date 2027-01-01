param(
    [Parameter(Mandatory = $true)]
    [string]$BloodSourceRoot,
    [switch]$EnableTestHooks
)
$ErrorActionPreference = "Stop"
$expectedRevision = "e81cbcb1b714fe58b5f7105029795fb684385674"
$actualRevision = (git -C $BloodSourceRoot rev-parse HEAD).Trim()
if ($LASTEXITCODE -ne 0 -or $actualRevision -ne $expectedRevision) {
    throw "Refusing to patch unexpected Blood source revision: $actualRevision"
}

$uiRoot = Join-Path $BloodSourceRoot "pkg/ui"
$sourcePath = Join-Path $uiRoot "win/shell_win.c"
$headerPath = Join-Path $uiRoot "ui_win_host_lease.h"
if (!(Test-Path $sourcePath)) { throw "Pinned pkg/ui Windows shell source is missing." }
if (Test-Path $headerPath) { throw "Host lease header already exists; refusing to overwrite an unexpected source tree." }

$source = [System.IO.File]::ReadAllText($sourcePath)
$crlf = ([char]13).ToString() + ([char]10).ToString()
$newline = if ($source.Contains($crlf)) { $crlf } else { ([char]10).ToString() }
$includeAnchor = '#include "../ui_host_table.h"'
if ([regex]::Matches($source, [regex]::Escape($includeAnchor)).Count -ne 1) {
    throw "Pinned shell include anchor changed; review the patch before updating Blood."
}
$source = $source.Replace($includeAnchor, $includeAnchor + $newline + '#include "../ui_win_host_lease.h"')

$insertAnchor = "void *ui_win_hwnd_for_host(uint64_t host) {"
if ([regex]::Matches($source, [regex]::Escape($insertAnchor)).Count -ne 1) {
    throw "Pinned HWND helper anchor changed; review the patch before updating Blood."
}
$leaseImplementation = @'
 // A lease record is separate from the host token: it makes release exactly-once
 // even when a caller holds multiple nested leases for the same host.
 typedef struct UiWinHostLeaseRecord {
     BloodUiWinHostLease lease;
     uint64_t host_token;
     DWORD owner_tid;
     struct UiWinHostLeaseRecord *next;
 } UiWinHostLeaseRecord;

 static SRWLOCK g_ui_win_host_leases_mu = SRWLOCK_INIT;
 static UiWinHostLeaseRecord *g_ui_win_host_leases = NULL;
 static volatile LONG64 g_ui_win_host_lease_next = 0;
 #ifdef BLOOD_UI_HOST_LEASE_TESTING
 static volatile LONG g_ui_win_host_lease_fail_next_alloc = 0;
 void blood_ui_win_host_lease_test_fail_next_alloc(void) {
     InterlockedExchange(&g_ui_win_host_lease_fail_next_alloc, 1);
 }
 #endif

 static bool ui_win_host_lease_id_in_use_locked(BloodUiWinHostLease lease) {
     for (UiWinHostLeaseRecord *it = g_ui_win_host_leases; it; it = it->next) {
         if (it->lease == lease) return true;
     }
     return false;
 }

 BloodUiWinHostLeaseResult blood_ui_win_host_lease_acquire(
     uint64_t host_token,
     BloodUiWinHostLease *out_lease,
     void **out_hwnd,
     uint32_t *out_owner_thread_id
 ) {
     if (out_lease) *out_lease = 0uLL;
     if (out_hwnd) *out_hwnd = NULL;
     if (out_owner_thread_id) *out_owner_thread_id = 0u;
     if (!out_lease || !out_hwnd || !out_owner_thread_id) {
         return BLOOD_UI_WIN_HOST_LEASE_INVALID_ARGUMENT;
     }
     if (host_token == 0uLL) return BLOOD_UI_WIN_HOST_LEASE_INVALID_HOST;

     UiWinHostLeaseRecord *record = NULL;
 #ifdef BLOOD_UI_HOST_LEASE_TESTING
     if (InterlockedExchange(&g_ui_win_host_lease_fail_next_alloc, 0) == 0)
 #endif
     {
         record = (UiWinHostLeaseRecord *)calloc(1u, sizeof(*record));
     }
     if (!record) return BLOOD_UI_WIN_HOST_LEASE_OUT_OF_MEMORY;

     uint32_t slot = 0u;
     if (!ui_host_table_decode(host_token, &slot)) {
         free(record);
         return BLOOD_UI_WIN_HOST_LEASE_INVALID_HOST;
     }
     WinShell *s = (WinShell *)ui_host_table_borrow(&g_shells, host_token);
     if (!s) {
         ui_host_table_lock(&g_shells);
         const bool still_live = g_shells.handles[slot] == host_token && g_shells.slots[slot] != NULL;
         const bool already_closing = still_live && g_shells.closing[slot];
         ui_host_table_unlock(&g_shells);
         free(record);
         if (already_closing) return BLOOD_UI_WIN_HOST_LEASE_CLOSING;
         return still_live ? BLOOD_UI_WIN_HOST_LEASE_OUT_OF_MEMORY
                           : BLOOD_UI_WIN_HOST_LEASE_INVALID_HOST;
     }

     // A borrow pins the shell while we inspect its HWND and owner. Check the
     // table's closing bit under its own lock; never infer validity from IsWindow.
     ui_host_table_lock(&g_shells);
     const bool slot_matches = g_shells.handles[slot] == host_token && g_shells.slots[slot] == s;
     const bool slot_closing = slot_matches && g_shells.closing[slot];
     ui_host_table_unlock(&g_shells);
     const bool shell_closing = ui_shell_core_is_closing(&s->core);
     if (!slot_matches || slot_closing || shell_closing) {
         ui_host_table_end_borrow(&g_shells, host_token);
         free(record);
         return (slot_closing || shell_closing)
             ? BLOOD_UI_WIN_HOST_LEASE_CLOSING : BLOOD_UI_WIN_HOST_LEASE_INVALID_HOST;
     }
     if (s->headless) {
         ui_host_table_end_borrow(&g_shells, host_token);
         free(record);
         return BLOOD_UI_WIN_HOST_LEASE_HEADLESS;
     }

     const DWORD self_tid = GetCurrentThreadId();
     if (s->owner_tid != self_tid) {
         ui_host_table_end_borrow(&g_shells, host_token);
         free(record);
         return BLOOD_UI_WIN_HOST_LEASE_WRONG_THREAD;
     }
     if (!s->hwnd || !IsWindow(s->hwnd)) {
         ui_host_table_end_borrow(&g_shells, host_token);
         free(record);
         return BLOOD_UI_WIN_HOST_LEASE_INVALID_HOST;
     }
     DWORD process_id = 0u;
     const DWORD hwnd_tid = GetWindowThreadProcessId(s->hwnd, &process_id);
     if (process_id != GetCurrentProcessId() || hwnd_tid != self_tid || hwnd_tid != s->owner_tid) {
         ui_host_table_end_borrow(&g_shells, host_token);
         free(record);
         return BLOOD_UI_WIN_HOST_LEASE_WRONG_THREAD;
     }

     // Interlocked allocation plus collision checking keeps tokens opaque and
     // unique even across signed wraparound; zero is permanently reserved.
     BloodUiWinHostLease lease = 0uLL;
     AcquireSRWLockExclusive(&g_ui_win_host_leases_mu);
     do {
         lease = (BloodUiWinHostLease)InterlockedIncrement64(&g_ui_win_host_lease_next);
     } while (lease == 0uLL || ui_win_host_lease_id_in_use_locked(lease));
     record->lease = lease;
     record->host_token = host_token;
     record->owner_tid = self_tid;
     record->next = g_ui_win_host_leases;
     g_ui_win_host_leases = record;
     ReleaseSRWLockExclusive(&g_ui_win_host_leases_mu);

     *out_lease = lease;
     *out_hwnd = (void *)s->hwnd;
     *out_owner_thread_id = (uint32_t)self_tid;
     return BLOOD_UI_WIN_HOST_LEASE_OK;
 }

 BloodUiWinHostLeaseResult blood_ui_win_host_lease_release(BloodUiWinHostLease lease) {
     if (lease == 0uLL) return BLOOD_UI_WIN_HOST_LEASE_INVALID_LEASE;
     AcquireSRWLockExclusive(&g_ui_win_host_leases_mu);
     UiWinHostLeaseRecord **link = &g_ui_win_host_leases;
     while (*link && (*link)->lease != lease) link = &(*link)->next;
     UiWinHostLeaseRecord *record = *link;
     if (!record) {
         ReleaseSRWLockExclusive(&g_ui_win_host_leases_mu);
         return BLOOD_UI_WIN_HOST_LEASE_INVALID_LEASE;
     }
     if (record->owner_tid != GetCurrentThreadId()) {
         ReleaseSRWLockExclusive(&g_ui_win_host_leases_mu);
         return BLOOD_UI_WIN_HOST_LEASE_WRONG_THREAD;
     }
     *link = record->next;
     const uint64_t host_token = record->host_token;
     free(record);
     ReleaseSRWLockExclusive(&g_ui_win_host_leases_mu);

     // This may run the deferred shell teardown and destroy the HWND. Do not
     // inspect the shell, HWND, or lease record after dropping the host-table borrow.
     ui_host_table_end_borrow(&g_shells, host_token);
     return BLOOD_UI_WIN_HOST_LEASE_OK;
 }
'@
$leaseImplementation = ($leaseImplementation -replace '\r?\n', $newline).TrimStart()
$source = $source.Replace($insertAnchor, $leaseImplementation + $newline + $insertAnchor)
[System.IO.File]::WriteAllText($sourcePath, $source, [System.Text.UTF8Encoding]::new($false))

# The fail-next-allocation hook is compiled only in this repository's CI-built
# patched pkg/ui package. It is intentionally absent from the public lease header.
$manifestPath = Join-Path $uiRoot "package.blood"
if ($EnableTestHooks) {
    $manifest = [System.IO.File]::ReadAllText($manifestPath)
    $testFlagAnchor = '"-DCOBJMACROS"]'
    if ([regex]::Matches($manifest, [regex]::Escape($testFlagAnchor)).Count -ne 1) {
        throw "Pinned pkg/ui Windows C flags changed; cannot enable lease fault injection safely."
    }
    $manifest = $manifest.Replace($testFlagAnchor, '"-DCOBJMACROS", "-DBLOOD_UI_HOST_LEASE_TESTING"]')
    [System.IO.File]::WriteAllText($manifestPath, $manifest, [System.Text.UTF8Encoding]::new($false))
}
$header = @'
 // Public Windows-only lease for native child surfaces attached to pkg/ui windows.
 // The HWND is borrowed and must not be used after the matching lease is released.
 #pragma once

 #include <stdint.h>

 #ifdef _WIN32
 #ifdef __cplusplus
 extern "C" {
 #endif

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

 // Acquires an owner-thread-affine borrow on a live, windowed pkg/ui host.
 // out_hwnd is a borrowed HWND, valid only until blood_ui_win_host_lease_release.
 // All output locations are zeroed before validation when their pointers are non-NULL.
 BloodUiWinHostLeaseResult blood_ui_win_host_lease_acquire(
     uint64_t host_token,
     BloodUiWinHostLease *out_lease,
     void **out_hwnd,
     uint32_t *out_owner_thread_id);

 // Releases exactly one lease. Wrong-thread and invalid/duplicate releases do not
 // consume a valid lease. The final release may synchronously finish deferred Window.close().
 BloodUiWinHostLeaseResult blood_ui_win_host_lease_release(BloodUiWinHostLease lease);

 #ifdef __cplusplus
 }
 #endif
 #endif
'@
$header = ($header -replace '\r?\n', $newline).TrimStart()
[System.IO.File]::WriteAllText($headerPath, $header, [System.Text.UTF8Encoding]::new($false))

if (!(Select-String -Path $sourcePath -Pattern "blood_ui_win_host_lease_acquire" -Quiet)) {
    throw "Host lease implementation was not inserted."
}
if (!(Test-Path $headerPath)) { throw "Public host lease header was not created." }
if ($EnableTestHooks) {
    if (!(Select-String -Path $sourcePath -Pattern "blood_ui_win_host_lease_test_fail_next_alloc" -Quiet)) { throw "Lease allocation fault-injection hook was not inserted." }
    if (!(Select-String -Path $manifestPath -Pattern "BLOOD_UI_HOST_LEASE_TESTING" -Quiet)) { throw "Lease fault-injection test define was not added to pkg/ui Windows flags." }
}
Write-Output "Applied downstream pkg/ui host lease patch to Blood $expectedRevision"
