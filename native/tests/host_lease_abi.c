#include "ui_win_host_lease.h"

_Static_assert(sizeof(BloodUiWinHostLease) == 8, "lease ABI must be 64-bit");
_Static_assert(BLOOD_UI_WIN_HOST_LEASE_OK == 0, "lease success ABI changed");
_Static_assert(BLOOD_UI_WIN_HOST_LEASE_INVALID_ARGUMENT == 1, "lease invalid-argument ABI changed");
_Static_assert(BLOOD_UI_WIN_HOST_LEASE_INVALID_HOST == 2, "lease invalid-host ABI changed");
_Static_assert(BLOOD_UI_WIN_HOST_LEASE_HEADLESS == 3, "lease headless ABI changed");
_Static_assert(BLOOD_UI_WIN_HOST_LEASE_WRONG_THREAD == 4, "lease wrong-thread ABI changed");
_Static_assert(BLOOD_UI_WIN_HOST_LEASE_CLOSING == 5, "lease closing ABI changed");
_Static_assert(BLOOD_UI_WIN_HOST_LEASE_OUT_OF_MEMORY == 6, "lease OOM ABI changed");
_Static_assert(BLOOD_UI_WIN_HOST_LEASE_INVALID_LEASE == 7, "lease invalid-lease ABI changed");

typedef BloodUiWinHostLeaseResult (*LeaseAcquireFn)(
    uint64_t, BloodUiWinHostLease*, void**, uint32_t*);
typedef BloodUiWinHostLeaseResult (*LeaseReleaseFn)(BloodUiWinHostLease);

static LeaseAcquireFn const lease_acquire_signature = blood_ui_win_host_lease_acquire;
static LeaseReleaseFn const lease_release_signature = blood_ui_win_host_lease_release;

int blood_ui_host_lease_c_abi_probe(void) {
    return lease_acquire_signature != 0 && lease_release_signature != 0;
}
