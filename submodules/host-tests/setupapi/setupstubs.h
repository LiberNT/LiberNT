/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Routines the device interface code calls in every test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static DWORD LastError;

VOID WINAPI SetLastError(DWORD Error)
{
    LastError = Error;
}

DWORD WINAPI GetLastError(VOID)
{
    return LastError;
}

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)(ULONG_PTR)0x1000;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    BYTE *Block = malloc(Size);

    (void)Heap;
    memset(Block, Flags & HEAP_ZERO_MEMORY ? 0 : 0x5A, Size);
    return Block;
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block)
{
    (void)Heap; (void)Flags;
    free(Block);
    return TRUE;
}

VOID WINAPI MyFree(LPVOID Block)
{
    free(Block);
}

unsigned char __wine_dbg_get_channel_flags(struct __wine_debug_channel *Channel)
{
    (void)Channel;
    return 0;
}

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...)
{
    (void)Class; (void)Channel; (void)File; (void)Function; (void)Line; (void)Format;
    return 0;
}

static INT HexDigit(WCHAR Digit)
{
    if (Digit >= L'0' && Digit <= L'9')
        return Digit - L'0';
    if (Digit >= L'a' && Digit <= L'f')
        return Digit - L'a' + 10;
    if (Digit >= L'A' && Digit <= L'F')
        return Digit - L'A' + 10;
    return -1;
}

RPC_STATUS WINAPI UuidFromStringW(RPC_WSTR Text, UUID *Uuid)
{
    static const BYTE Order[16] = { 3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15 };
    BYTE Bytes[16];
    UINT Index, Position = 0;

    for (Index = 0; Index < 16; Index++)
    {
        INT High, Low;

        if ((Index == 4 || Index == 6 || Index == 8 || Index == 10) && Text[Position++] != L'-')
            return RPC_S_INVALID_STRING_UUID;
        High = HexDigit(Text[Position]);
        Low = High < 0 ? -1 : HexDigit(Text[Position + 1]);
        if (Low < 0)
            return RPC_S_INVALID_STRING_UUID;
        Bytes[Order[Index]] = (BYTE)(High << 4 | Low);
        Position += 2;
    }
    if (Text[Position])
        return RPC_S_INVALID_STRING_UUID;
    memcpy(Uuid, Bytes, sizeof(*Uuid));
    return RPC_S_OK;
}
