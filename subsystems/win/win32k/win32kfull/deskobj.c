/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The client address of a user object in the desktop heap
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

/* FIXME: the last error of a handle that has no view on the thread's desktop stands in until measured */
PVOID
APIENTRY
NtUserMapDesktopObject(
    _In_opt_ HANDLE Handle)
{
    PVOID Address;
    NTSTATUS Status;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Status = W32kMapUserObjectView(Handle, &Address);
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }
    ASSERT(Address != NULL);
    return Address;
}
