/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Keyed mutex state machine
 *
 * A keyed mutex guards a surface shared between processes: a release names the
 * key the next acquirer must ask for, so producer and consumer hand the surface
 * back and forth without either polling.  The dangerous parts are all here --
 * an acquire that succeeds on the wrong key, or a release that loses the
 * wake-up, corrupts the shared surface rather than failing loudly -- so the
 * transitions carry no dxgkrnl or miniport types and can be exercised alone.
 */

#ifndef _DXGK_KEYEDMUTEX_CORE_H_
#define _DXGK_KEYEDMUTEX_CORE_H_

#include <ntddk.h>

typedef struct _DXGK_KEYED_MUTEX_STATE
{
    UINT64  CurrentKey;
    UINT64  FenceValue;
    BOOLEAN Owned;
    /* Acquirers waiting for a key that no release has named yet.  Tracked so a
     * destroy can tell "nobody is here" from "somebody is parked in a wait". */
    ULONG   WaiterCount;
    BOOLEAN Abandoned;
} DXGK_KEYED_MUTEX_STATE, *PDXGK_KEYED_MUTEX_STATE;

/* Initial state: unowned, holding the key the creator asked for. */
VOID
DxgkKeyedMutexCoreInitialize(
    _Out_ PDXGK_KEYED_MUTEX_STATE State,
    _In_ UINT64 InitialKey);

/*
 * TRUE when an acquire for Key can proceed right now.  Both conditions matter:
 * an unowned mutex holding a different key belongs to a different hand-off, and
 * an owned mutex holding the right key is still in use by its current owner.
 */
BOOLEAN
DxgkKeyedMutexCoreCanAcquire(
    _In_ CONST DXGK_KEYED_MUTEX_STATE *State,
    _In_ UINT64 Key);

/* Takes ownership; only valid when DxgkKeyedMutexCoreCanAcquire said so.
 * Returns FALSE without touching the state otherwise. */
BOOLEAN
DxgkKeyedMutexCoreAcquire(
    _Inout_ PDXGK_KEYED_MUTEX_STATE State,
    _In_ UINT64 Key);

/*
 * Publishes Key and drops ownership.  Refuses on an unowned mutex: a release
 * without a matching acquire would hand a surface to a waiter while the real
 * writer is still drawing into it.
 */
BOOLEAN
DxgkKeyedMutexCoreRelease(
    _Inout_ PDXGK_KEYED_MUTEX_STATE State,
    _In_ UINT64 Key,
    _In_ UINT64 FenceValue);

BOOLEAN
DxgkKeyedMutexCoreAbandon(
    _Inout_ PDXGK_KEYED_MUTEX_STATE State);

VOID DxgkKeyedMutexCoreAddWaiter(_Inout_ PDXGK_KEYED_MUTEX_STATE State);
VOID DxgkKeyedMutexCoreRemoveWaiter(_Inout_ PDXGK_KEYED_MUTEX_STATE State);

/* The size and the pointer of private runtime data a caller gives, as Windows accepts them.  The size is
 * fixed by the creator, or by the first opener with data when the creator gave none. */
BOOLEAN
DxgkKeyedMutexCoreCreateDataValid(
    _In_ ULONG Size,
    _In_ BOOLEAN HasBuffer);

BOOLEAN
DxgkKeyedMutexCoreOpenDataValid(
    _In_ ULONG StoredSize,
    _In_ ULONG Size,
    _In_ BOOLEAN HasBuffer);

/* Acquire and release */
BOOLEAN
DxgkKeyedMutexCoreTransferDataValid(
    _In_ ULONG StoredSize,
    _In_ ULONG Size,
    _In_ BOOLEAN HasBuffer);

#endif /* _DXGK_KEYEDMUTEX_CORE_H_ */
