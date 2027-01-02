/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The heap and string routines the debug help library readers need, for the tests that include them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _DBGHELPHOST_H
#define _DBGHELPHOST_H

#include <hostcheck.h>
#include <wine/debug.h>

#define HOST_HEAP_LIMIT 0x10000000

static ULONG RefusedAllocations;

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

const char *wine_dbg_sprintf(const char *Format, ...)
{
    (void)Format;
    return "";
}

const char *wine_dbgstr_an(const char *String, int Length)
{
    (void)String; (void)Length;
    return "";
}

const char *wine_dbgstr_wn(const WCHAR *String, int Length)
{
    (void)String; (void)Length;
    return "";
}

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)(ULONG_PTR)0x1000;
}

HANDLE WINAPI HeapCreate(DWORD Flags, SIZE_T Initial, SIZE_T Maximum)
{
    (void)Flags; (void)Initial; (void)Maximum;
    return (HANDLE)(ULONG_PTR)0x2000;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    (void)Heap;
    if (Bytes > HOST_HEAP_LIMIT)
    {
        RefusedAllocations++;
        return NULL;
    }
    return (Flags & HEAP_ZERO_MEMORY) ? calloc(1, Bytes) : malloc(Bytes);
}

LPVOID WINAPI HeapReAlloc(HANDLE Heap, DWORD Flags, LPVOID Block, SIZE_T Bytes)
{
    SIZE_T Old = malloc_usable_size(Block);
    PVOID New;

    (void)Heap;
    if (Bytes > HOST_HEAP_LIMIT)
    {
        RefusedAllocations++;
        return NULL;
    }
    New = realloc(Block, Bytes);
    if (New && (Flags & HEAP_ZERO_MEMORY) && Bytes > Old)
        memset((char *)New + Old, 0, Bytes - Old);
    return New;
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block)
{
    (void)Heap; (void)Flags;
    free(Block);
    return TRUE;
}

int fork(void);
int waitpid(int Process, int *Status, int Options);
void _exit(int Status);
unsigned alarm(unsigned Seconds);

/* Runs a case in a process of its own, so that one failing case does not end the others */
#define HOST_CHECK_CASE(Call) do { \
    int Process, Status = -1; \
    fflush(NULL); \
    Process = fork(); \
    if (!Process) \
    { \
        HostCheckFailures = 0; \
        Call; \
        _exit(HostCheckFailures ? 1 : 0); \
    } \
    waitpid(Process, &Status, 0); \
    HOST_CHECK_MSG(Status == 0, "%s: status %#x", #Call, Status); \
} while (0)

INT WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, LPCSTR Source, INT SourceLength, LPWSTR Target, INT TargetLength)
{
    INT Index, Count;

    (void)CodePage; (void)Flags;
    for (Index = 0, Count = 0; SourceLength < 0 || Index < SourceLength; Index++, Count++)
    {
        if (TargetLength)
        {
            if (Count == TargetLength)
                return 0;
            Target[Count] = (UCHAR)Source[Index];
        }
        if (SourceLength < 0 && !Source[Index])
            return Count + 1;
    }
    return Count;
}

#endif
