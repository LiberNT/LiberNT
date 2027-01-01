/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Local mailslot creation and message queue information
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <debug.h>

/* FileMailslotQueryInformation reports -1 for an infinite read on Windows 11.
 * All other values count down in whole milliseconds, including immediate I/O. */
static LARGE_INTEGER
BasepMailslotDelay(DWORD Milliseconds)
{
    LARGE_INTEGER Interval;

    Interval.QuadPart = Milliseconds == MAILSLOT_WAIT_FOREVER ? -1 : -10000LL * Milliseconds;
    ASSERT(Interval.QuadPart <= 0);
    return Interval;
}

HANDLE
WINAPI
CreateMailslotW(LPCWSTR Name, DWORD Maximum, DWORD Timeout, LPSECURITY_ATTRIBUTES Attributes)
{
    OBJECT_ATTRIBUTES Object;
    IO_STATUS_BLOCK Io;
    LARGE_INTEGER Delay = BasepMailslotDelay(Timeout);
    UNICODE_STRING Path;
    ULONG Flags = OBJ_CASE_INSENSITIVE;
    HANDLE Slot;
    NTSTATUS Status;

    if (!RtlDosPathNameToNtPathName_U(Name, &Path, NULL, NULL))
    {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    if (Attributes && Attributes->bInheritHandle)
        Flags |= OBJ_INHERIT;
    InitializeObjectAttributes(&Object, &Path, Flags, NULL, Attributes ? Attributes->lpSecurityDescriptor : NULL);
    Status = NtCreateMailslotFile(&Slot,
                                  FILE_GENERIC_READ | WRITE_DAC,
                                  &Object,
                                  &Io,
                                  FILE_WRITE_THROUGH,
                                  0,
                                  Maximum,
                                  &Delay);
    RtlFreeUnicodeString(&Path);
    if (!NT_SUCCESS(Status))
    {
        /* Another driver than the one of the mailslots does not know the request */
        BaseSetLastNTError(Status == STATUS_INVALID_DEVICE_REQUEST ? STATUS_OBJECT_NAME_INVALID : Status);
        return INVALID_HANDLE_VALUE;
    }
    ASSERT(Slot != NULL);
    return Slot;
}

HANDLE
WINAPI
CreateMailslotA(LPCSTR Name, DWORD Maximum, DWORD Timeout, LPSECURITY_ATTRIBUTES Attributes)
{
    UNICODE_STRING Path;
    HANDLE Slot;

    if (!Basep8BitStringToDynamicUnicodeString(&Path, Name))
        return INVALID_HANDLE_VALUE;
    Slot = CreateMailslotW(Path.Buffer, Maximum, Timeout, Attributes);
    RtlFreeUnicodeString(&Path);
    return Slot;
}

BOOL
WINAPI
GetMailslotInfo(HANDLE Slot, PDWORD Maximum, PDWORD Next, PDWORD Count, PDWORD Timeout)
{
    FILE_MAILSLOT_QUERY_INFORMATION Info;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    Status = NtQueryInformationFile(Slot, &Io, &Info, sizeof(Info), FileMailslotQueryInformation);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    /* Read all fields from one queue snapshot, even for an empty query. */
    if (Maximum)
        *Maximum = Info.MaximumMessageSize;
    if (Next)
        *Next = Info.NextMessageSize;
    if (Count)
        *Count = Info.MessagesAvailable;
    if (Timeout)
        *Timeout = Info.ReadTimeout.QuadPart == -1 ? MAILSLOT_WAIT_FOREVER :
                   (DWORD)(Info.ReadTimeout.QuadPart / -10000);
    return TRUE;
}

BOOL
WINAPI
SetMailslotInfo(HANDLE Slot, DWORD Timeout)
{
    LARGE_INTEGER Delay = BasepMailslotDelay(Timeout);
    FILE_MAILSLOT_SET_INFORMATION Info = { &Delay };
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    Status = NtSetInformationFile(Slot, &Io, &Info, sizeof(Info), FileMailslotSetInformation);
    if (!NT_SUCCESS(Status))
        BaseSetLastNTError(Status);
    return NT_SUCCESS(Status);
}
