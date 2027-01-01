/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device control, cancellation of I/O and the beep device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <ntddbeep.h>

#define NDEBUG
#include <debug.h>

static BOOL
StatusResult(
    _In_ NTSTATUS Status)
{
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/*
 * @implemented
 */
BOOL
WINAPI
DeviceIoControl(
    _In_ HANDLE hDevice,
    _In_ DWORD dwIoControlCode,
    _In_opt_ LPVOID lpInBuffer,
    _In_ DWORD nInBufferSize,
    _Out_opt_ LPVOID lpOutBuffer,
    _In_ DWORD nOutBufferSize,
    _Out_opt_ LPDWORD lpBytesReturned,
    _Inout_opt_ LPOVERLAPPED lpOverlapped)
{
    BOOL FileSystem = (DEVICE_TYPE_FROM_CTL_CODE(dwIoControlCode) == FILE_DEVICE_FILE_SYSTEM);
    PIO_STATUS_BLOCK Io;
    IO_STATUS_BLOCK Local;
    PVOID Context = NULL;
    HANDLE Event = NULL;
    NTSTATUS Status;

    if (lpOverlapped)
    {
        Event = lpOverlapped->hEvent;
        /* the low bit keeps the result from the completion port */
        Context = ((ULONG_PTR)Event & 1) ? NULL : lpOverlapped;
        Io = (PIO_STATUS_BLOCK)lpOverlapped;
        lpOverlapped->Internal = STATUS_PENDING;
    }
    else
    {
        Io = &Local;
    }

    Status = (FileSystem ? NtFsControlFile : NtDeviceIoControlFile)(hDevice, Event, NULL, Context, Io, dwIoControlCode,
                                                                    lpInBuffer, nInBufferSize,
                                                                    lpOutBuffer, nOutBufferSize);
    if (!lpOverlapped && Status == STATUS_PENDING)
    {
        Status = NtWaitForSingleObject(hDevice, FALSE, NULL);
        if (NT_SUCCESS(Status))
            Status = Local.Status;
    }

    /* a warning such as ERROR_MORE_DATA has data too */
    if (lpBytesReturned && !NT_ERROR(Status) && Status != STATUS_PENDING)
        *lpBytesReturned = (DWORD)Io->Information;

    if (Status == STATUS_PENDING)
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    return StatusResult(Status);
}

/*
 * @implemented
 */
BOOL
WINAPI
CancelIo(
    _In_ HANDLE hFile)
{
    IO_STATUS_BLOCK Io;

    return StatusResult(NtCancelIoFile(hFile, &Io));
}

/*
 * @implemented
 */
BOOL
WINAPI
CancelIoEx(
    _In_ HANDLE hFile,
    _In_opt_ LPOVERLAPPED lpOverlapped)
{
    IO_STATUS_BLOCK Io;

    C_ASSERT(FIELD_OFFSET(OVERLAPPED, Internal) == 0);
    return StatusResult(NtCancelIoFileEx(hFile, (PIO_STATUS_BLOCK)lpOverlapped, &Io));
}

/*
 * @implemented
 */
BOOL
WINAPI
Beep(
    _In_ DWORD dwFreq,
    _In_ DWORD dwDuration)
{
    static UNICODE_STRING Name = RTL_CONSTANT_STRING(DD_BEEP_DEVICE_NAME_U);
    BEEP_SET_PARAMETERS Parameters = { dwFreq, dwDuration };
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    HANDLE Device;

    /* 0, 0 ends a sound that still plays */
    if ((dwFreq != 0 || dwDuration != 0) && (dwFreq < BEEP_FREQUENCY_MINIMUM || dwFreq > BEEP_FREQUENCY_MAXIMUM))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    InitializeObjectAttributes(&Attributes, &Name, 0, NULL, NULL);
    Status = NtOpenFile(&Device, FILE_READ_DATA | FILE_WRITE_DATA, &Attributes, &Io,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, 0);
    if (NT_SUCCESS(Status))
    {
        Status = NtDeviceIoControlFile(Device, NULL, NULL, NULL, &Io, IOCTL_BEEP_SET, &Parameters, sizeof(Parameters),
                                       NULL, 0);
        /* the call lasts as long as the sound */
        if (NT_SUCCESS(Status) && dwDuration != 0 && dwDuration != MAXDWORD)
            SleepEx(dwDuration, TRUE);
        NtClose(Device);
    }
    return StatusResult(Status);
}
