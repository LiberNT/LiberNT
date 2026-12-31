/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The lock of a socket, and how requests wait and end
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Whoever has the lock may take it again. A driver call can complete a request of the same socket before it returns */
static inline VOID
AfdLock(PAFD_FCB FCB)
{
    (void)KeWaitForSingleObject(&FCB->Mutex, Executive, KernelMode, FALSE, NULL);
}

static inline VOID
AfdUnlock(PAFD_FCB FCB)
{
    KeReleaseMutex(&FCB->Mutex, FALSE);
}

/* requests.c. All return what the caller returns to the program */
NTSTATUS AfdComplete(PIRP Irp, NTSTATUS Status, ULONG_PTR Information);
NTSTATUS AfdUnlockAndComplete(PAFD_FCB FCB, PIRP Irp, NTSTATUS Status, ULONG_PTR Information);
NTSTATUS AfdWaitInList(PAFD_FCB FCB, PIRP Irp, AFD_LIST Kind);

/* These are for requests that wait in the lists of a socket, which is locked */
VOID AfdCancelWaiting(PAFD_FCB FCB, AFD_LIST Kind);
VOID AfdEndWaiting(PAFD_FCB FCB, AFD_LIST Kind, NTSTATUS Status);
VOID AfdEndRequest(PIRP Irp, NTSTATUS Status);
