/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The string, heap and code page functions that user mode sources import, weak so a test can replace one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _HOSTKERNEL32_H
#define _HOSTKERNEL32_H

#include <hostcheck.h>
#include <string.h>

#define HOST_WEAK __attribute__((weak))
#ifdef __cplusplus
extern "C" {
#endif

static inline WCHAR HostUpper(WCHAR Character) { return Character >= 'a' && Character <= 'z' ? Character - ('a' - 'A') : Character; }

HOST_WEAK int WINAPI lstrlenA(LPCSTR Text) { return Text ? (int)strlen(Text) : 0; }

HOST_WEAK int WINAPI
lstrlenW(LPCWSTR Text)
{
    int Length = 0;

    while (Text && Text[Length])
        ++Length;
    return Length;
}

HOST_WEAK LPWSTR WINAPI
lstrcpyW(LPWSTR Target, LPCWSTR Source)
{
    memcpy(Target, Source, (lstrlenW(Source) + 1) * sizeof(WCHAR));
    return Target;
}

HOST_WEAK LPWSTR WINAPI
lstrcpynW(LPWSTR Target, LPCWSTR Source, int Capacity)
{
    int Index;

    if (Capacity <= 0)
        return NULL;
    for (Index = 0; Index < Capacity - 1 && Source[Index]; ++Index)
        Target[Index] = Source[Index];
    Target[Index] = UNICODE_NULL;
    return Target;
}

HOST_WEAK LPWSTR WINAPI
lstrcatW(LPWSTR Target, LPCWSTR Source)
{
    lstrcpyW(Target + lstrlenW(Target), Source);
    return Target;
}

HOST_WEAK int WINAPI
lstrcmpW(LPCWSTR First, LPCWSTR Second)
{
    while (*First && *First == *Second)
        ++First, ++Second;
    return (int)*First - (int)*Second;
}

HOST_WEAK int WINAPI
lstrcmpiW(LPCWSTR First, LPCWSTR Second)
{
    while (*First && HostUpper(*First) == HostUpper(*Second))
        ++First, ++Second;
    return (int)HostUpper(*First) - (int)HostUpper(*Second);
}

/* A test that watches the heap brings its own */
#ifndef HOST_OWN_HEAP
HOST_WEAK HANDLE WINAPI GetProcessHeap(void) { return (HANDLE)(ULONG_PTR)1; }
HOST_WEAK LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return Flags & HEAP_ZERO_MEMORY ? calloc(1, Size) : malloc(Size); }
HOST_WEAK LPVOID WINAPI HeapReAlloc(HANDLE Heap, DWORD Flags, LPVOID Memory, SIZE_T Size) { return realloc(Memory, Size); }
HOST_WEAK BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory) { free(Memory); return TRUE; }
#endif

/* Every code page is Latin-1: one byte, one character */
HOST_WEAK INT WINAPI
MultiByteToWideChar(UINT Page, DWORD Flags, LPCSTR Text, INT Length, LPWSTR Buffer, INT Capacity)
{
    INT Index;

    if (Length < 0)
        Length = (INT)strlen(Text) + 1;
    if (!Capacity)
        return Length;
    if (Length > Capacity)
        return 0;
    for (Index = 0; Index < Length; ++Index)
        Buffer[Index] = (UCHAR)Text[Index];
    return Length;
}

HOST_WEAK INT WINAPI
WideCharToMultiByte(UINT Page, DWORD Flags, LPCWSTR Text, INT Length, LPSTR Buffer, INT Capacity, LPCSTR Default, LPBOOL Used)
{
    INT Index;

    if (Length < 0)
        Length = lstrlenW(Text) + 1;
    if (!Capacity)
        return Length;
    if (Length > Capacity)
        return 0;
    for (Index = 0; Index < Length; ++Index)
        Buffer[Index] = Text[Index] < 0x100 ? (CHAR)Text[Index] : '?';
    return Length;
}

#ifdef __cplusplus
}
#endif

#endif
