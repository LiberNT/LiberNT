/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            dll/win32/kernel32/client/file/tape.c
 * PURPOSE:         Tape functions
 * PROGRAMMER:      Ariadne ( ariadne@xs4all.nl)
 * UPDATE HISTORY:
 *                  Created 01/11/98
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

static DWORD
BasepTapeRequest(
    _In_ HANDLE Device,
    _In_ ULONG Code,
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength)
{
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    Status = NtDeviceIoControlFile(Device, NULL, NULL, NULL, &Io, Code, Input, InputLength, Output, OutputLength);
    if (Status == STATUS_PENDING)
    {
        Status = NtWaitForSingleObject(Device, FALSE, NULL);
        if (NT_SUCCESS(Status))
            Status = Io.Status;
    }
    return NT_SUCCESS(Status) ? NO_ERROR : BaseSetLastNTError(Status);
}

DWORD
WINAPI
CreateTapePartition(HANDLE hDevice, DWORD dwPartitionMethod, DWORD dwCount, DWORD dwSize)
{
    TAPE_CREATE_PARTITION Request = { dwPartitionMethod, dwCount, dwSize };

    return BasepTapeRequest(hDevice, IOCTL_TAPE_CREATE_PARTITION, &Request, sizeof(Request), NULL, 0);
}

DWORD
WINAPI
EraseTape(HANDLE hDevice, DWORD dwEraseType, BOOL bImmediate)
{
    TAPE_ERASE Request = { dwEraseType, (BOOLEAN)(bImmediate != FALSE) };

    return BasepTapeRequest(hDevice, IOCTL_TAPE_ERASE, &Request, sizeof(Request), NULL, 0);
}

DWORD
WINAPI
PrepareTape(HANDLE hDevice, DWORD dwOperation, BOOL bImmediate)
{
    TAPE_PREPARE Request = { dwOperation, (BOOLEAN)(bImmediate != FALSE) };

    return BasepTapeRequest(hDevice, IOCTL_TAPE_PREPARE, &Request, sizeof(Request), NULL, 0);
}

DWORD
WINAPI
GetTapeStatus(HANDLE hDevice)
{
    return BasepTapeRequest(hDevice, IOCTL_TAPE_GET_STATUS, NULL, 0, NULL, 0);
}

DWORD
WINAPI
WriteTapemark(HANDLE hDevice, DWORD dwTapemarkType, DWORD dwTapemarkCount, BOOL bImmediate)
{
    TAPE_WRITE_MARKS Request = { dwTapemarkType, dwTapemarkCount, (BOOLEAN)(bImmediate != FALSE) };

    return BasepTapeRequest(hDevice, IOCTL_TAPE_WRITE_MARKS, &Request, sizeof(Request), NULL, 0);
}

DWORD
WINAPI
GetTapePosition(HANDLE hDevice, DWORD dwPositionType, LPDWORD lpdwPartition, LPDWORD lpdwOffsetLow, LPDWORD lpdwOffsetHigh)
{
    TAPE_GET_POSITION Position = { dwPositionType };
    DWORD Error;

    Error = BasepTapeRequest(hDevice, IOCTL_TAPE_GET_POSITION, &Position, sizeof(Position), &Position, sizeof(Position));
    if (Error == NO_ERROR)
    {
        *lpdwPartition = Position.Partition;
        *lpdwOffsetLow = Position.Offset.LowPart;
        *lpdwOffsetHigh = Position.Offset.HighPart;
    }
    else
    {
        *lpdwPartition = 0;
        *lpdwOffsetLow = 0;
        *lpdwOffsetHigh = 0;
    }
    return Error;
}

DWORD
WINAPI
SetTapePosition(HANDLE hDevice, DWORD dwPositionMethod, DWORD dwPartition, DWORD dwOffsetLow, DWORD dwOffsetHigh, BOOL bImmediate)
{
    TAPE_SET_POSITION Request = { dwPositionMethod, dwPartition };

    Request.Offset.LowPart = dwOffsetLow;
    Request.Offset.HighPart = dwOffsetHigh;
    Request.Immediate = bImmediate != FALSE;
    return BasepTapeRequest(hDevice, IOCTL_TAPE_SET_POSITION, &Request, sizeof(Request), NULL, 0);
}

DWORD
WINAPI
GetTapeParameters(HANDLE hDevice, DWORD dwOperation, LPDWORD lpdwSize, LPVOID lpTapeInformation)
{
    ULONG Code, Length;

    switch (dwOperation)
    {
        case GET_TAPE_MEDIA_INFORMATION:
            Code = IOCTL_TAPE_GET_MEDIA_PARAMS;
            Length = sizeof(TAPE_GET_MEDIA_PARAMETERS);
            break;

        case GET_TAPE_DRIVE_INFORMATION:
            Code = IOCTL_TAPE_GET_DRIVE_PARAMS;
            Length = sizeof(TAPE_GET_DRIVE_PARAMETERS);
            break;

        default:
            return ERROR_INVALID_FUNCTION;
    }

    if (*lpdwSize < Length)
    {
        *lpdwSize = Length;
        return ERROR_MORE_DATA;
    }
    return BasepTapeRequest(hDevice, Code, NULL, 0, lpTapeInformation, Length);
}

DWORD
WINAPI
SetTapeParameters(HANDLE hDevice, DWORD dwOperation, LPVOID lpTapeInformation)
{
    switch (dwOperation)
    {
        case SET_TAPE_MEDIA_INFORMATION:
            return BasepTapeRequest(hDevice, IOCTL_TAPE_SET_MEDIA_PARAMS, lpTapeInformation, sizeof(TAPE_SET_MEDIA_PARAMETERS),
                                    NULL, 0);

        case SET_TAPE_DRIVE_INFORMATION:
            return BasepTapeRequest(hDevice, IOCTL_TAPE_SET_DRIVE_PARAMS, lpTapeInformation, sizeof(TAPE_SET_DRIVE_PARAMETERS),
                                    NULL, 0);

        default:
            return ERROR_INVALID_FUNCTION;
    }
}

/* EOF */
