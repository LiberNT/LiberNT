/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Clipboard data objects: memory a process hands to the clipboard under a user handle
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

typedef struct _W32K_CLIP_DATA
{
    W32K_USER_OBJECT Header;
    ULONG Size;
    UCHAR Data[ANYSIZE_ARRAY];
} W32K_CLIP_DATA, *PW32K_CLIP_DATA;

/* FIXME: the clipboard does not take these objects over; each stays with the process that made it */
HANDLE
APIENTRY
NtUserConvertMemHandle(
    _In_reads_bytes_(Size) PVOID UserData,
    _In_ ULONG Size)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();
    PW32K_CLIP_DATA ClipData;
    NTSTATUS Status = STATUS_SUCCESS;
    PVOID Copy;
    HANDLE Handle = NULL;

    PAGED_CODE();

    if (W32Process == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    if (UserData == NULL || Size == 0 || Size > MAXLONG - FIELD_OFFSET(W32K_CLIP_DATA, Data))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    Copy = ExAllocatePoolUninitialized(PagedPool, Size, W32K_TAG_CLIPBOARD);
    if (Copy == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    _SEH2_TRY
    {
        ProbeForRead(UserData, Size, sizeof(UCHAR));
        RtlCopyMemory(Copy, UserData, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Copy, W32K_TAG_CLIPBOARD);
        W32kSetLastNtError(Status);
        return NULL;
    }

    W32kEnterUserExclusive();
    ClipData = W32kCreateUserObject(W32kUserClipData, FIELD_OFFSET(W32K_CLIP_DATA, Data) + Size, W32Process, &Handle);
    if (ClipData != NULL)
    {
        ClipData->Size = Size;
        RtlCopyMemory(ClipData->Data, Copy, Size);
    }
    W32kLeaveUser();
    ExFreePoolWithTag(Copy, W32K_TAG_CLIPBOARD);
    if (ClipData == NULL)
    {
        ASSERT(Handle == NULL);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    ASSERT(Handle != NULL);
    return Handle;
}

/* The size the data needs is reported whether or not the buffer holds it */
NTSTATUS
APIENTRY
NtUserCreateLocalMemHandle(
    _In_ HANDLE Handle,
    _Out_writes_bytes_opt_(Size) PVOID UserBuffer,
    _In_ ULONG Size,
    _Out_opt_ PULONG UserNeeded)
{
    PW32K_CLIP_DATA ClipData;
    NTSTATUS Status = STATUS_SUCCESS;
    PVOID Copy = NULL;
    ULONG Needed = 0;

    PAGED_CODE();

    W32kEnterUserShared();
    ClipData = W32kValidateUserHandle(Handle, W32kUserClipData);
    if (ClipData != NULL)
    {
        Needed = ClipData->Size;
        ASSERT(Needed != 0);
        if (UserBuffer != NULL && Size >= Needed)
        {
            Copy = ExAllocatePoolUninitialized(PagedPool, Needed, W32K_TAG_CLIPBOARD);
            if (Copy != NULL)
                RtlCopyMemory(Copy, ClipData->Data, Needed);
            else
                Status = STATUS_NO_MEMORY;
        }
    }
    W32kLeaveUser();
    if (ClipData == NULL)
        return STATUS_INVALID_HANDLE;
    if (!NT_SUCCESS(Status))
        return Status;

    _SEH2_TRY
    {
        if (UserNeeded != NULL)
        {
            ProbeForWrite(UserNeeded, sizeof(*UserNeeded), sizeof(ULONG));
            *UserNeeded = Needed;
        }
        if (Copy != NULL)
        {
            ProbeForWrite(UserBuffer, Needed, sizeof(UCHAR));
            RtlCopyMemory(UserBuffer, Copy, Needed);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (Copy != NULL)
        ExFreePoolWithTag(Copy, W32K_TAG_CLIPBOARD);
    if (!NT_SUCCESS(Status))
        return Status;
    return Copy != NULL ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL;
}
