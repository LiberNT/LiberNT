/*
 * PROJECT:     LiberNT Linux Subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Exception-protected Linux user memory transfers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lxcore.h"

LONG64
LxCopyFromUser(
    _Out_writes_bytes_(Length) PVOID Destination,
    _In_ ULONG64 Source,
    _In_ SIZE_T Length)
{
    LONG64 Result = 0;

    if (Length == 0)
        return 0;

    for (;;)
    {
        _SEH2_TRY
        {
            ProbeForRead((PVOID)(ULONG_PTR)Source, Length, 1);
            RtlCopyMemory(Destination, (PVOID)(ULONG_PTR)Source, Length);
            Result = 0;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = -LX_EFAULT;
        }
        _SEH2_END;

        if ((Result == 0) || !LxMmFaultIn(Source, Length, FALSE))
            return Result;
    }
}

LONG64
LxCopyToUser(
    _In_ ULONG64 Destination,
    _In_reads_bytes_(Length) const VOID *Source,
    _In_ SIZE_T Length)
{
    LONG64 Result = 0;

    if (Length == 0)
        return 0;

    for (;;)
    {
        _SEH2_TRY
        {
            ProbeForWrite((PVOID)(ULONG_PTR)Destination, Length, 1);
            RtlCopyMemory((PVOID)(ULONG_PTR)Destination, Source, Length);
            Result = 0;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = -LX_EFAULT;
        }
        _SEH2_END;

        if ((Result == 0) || !LxMmFaultIn(Destination, Length, TRUE))
            return Result;
    }
}

LONG64
LxZeroUser(
    _In_ ULONG64 Destination,
    _In_ SIZE_T Length)
{
    LONG64 Result = 0;

    if (Length == 0)
        return 0;

    for (;;)
    {
        _SEH2_TRY
        {
            ProbeForWrite((PVOID)(ULONG_PTR)Destination, Length, 1);
            RtlZeroMemory((PVOID)(ULONG_PTR)Destination, Length);
            Result = 0;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = -LX_EFAULT;
        }
        _SEH2_END;

        if ((Result == 0) || !LxMmFaultIn(Destination, Length, TRUE))
            return Result;
    }
}

LONG64
LxCopyStringFromUser(
    _In_ ULONG64 Source,
    _Out_ PSTR *String,
    _In_ SIZE_T MaxLength)
{
    PSTR Buffer;
    SIZE_T Index = 0;
    LONG64 Result = -LX_ENAMETOOLONG;

    *String = NULL;
    for (;;)
    {
        _SEH2_TRY
        {
            for (; Index < MaxLength; Index++)
            {
                ProbeForRead((PVOID)(ULONG_PTR)(Source + Index), 1, 1);
                if (*(volatile CHAR *)(ULONG_PTR)(Source + Index) == '\0')
                {
                    Result = 0;
                    break;
                }
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = -LX_EFAULT;
        }
        _SEH2_END;

        if ((Result != -LX_EFAULT) || !LxMmFaultIn(Source + Index, 1, FALSE))
            break;
        Result = -LX_ENAMETOOLONG;
    }

    if (Result != 0)
        return Result;

    Buffer = LxAllocString(Index + 1);
    if (Buffer == NULL)
        return -LX_ENOMEM;
    Result = LxCopyFromUser(Buffer, Source, Index);
    if (Result != 0)
    {
        LxFree(Buffer);
        return Result;
    }

    *String = Buffer;
    return 0;
}
