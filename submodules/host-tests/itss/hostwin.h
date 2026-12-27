/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Windows API that the help file reader uses, on a file in memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define __LIBERNT__
#define FALSE 0
#define TRUE 1
#define WINAPI
#define GENERIC_READ 0x80000000
#define FILE_SHARE_READ 1
#define OPEN_EXISTING 3
#define FILE_ATTRIBUTE_NORMAL 0x80
#define FILE_CURRENT 1
#define FILE_BEGIN 0
#define DUPLICATE_SAME_ACCESS 2
#define CP_UTF8 65001
#define HEAP_ZERO_MEMORY 8
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO 0x10000000
#define UNREFERENCED_PARAMETER(Name) ((void)(Name))

typedef int BOOL, INT, LONG;
typedef unsigned int DWORD, UINT, ULONG;
typedef unsigned char BYTE, UCHAR, *PUCHAR;
typedef short SHORT;
typedef unsigned short USHORT, WORD;
typedef wchar_t WCHAR;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef uintptr_t DWORD_PTR;
typedef void *HANDLE, *PVOID;
typedef union { struct { DWORD LowPart; LONG HighPart; } u; LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct { DWORD_PTR Spare[2]; } CRITICAL_SECTION_DEBUG;
typedef struct { CRITICAL_SECTION_DEBUG *DebugInfo; CRITICAL_SECTION_DEBUG Debug; } CRITICAL_SECTION;

extern PUCHAR HostFile;
extern ULONG HostFileSize;
extern LONGLONG HostPosition;

static inline HANDLE GetProcessHeap(void) { return NULL; }
static inline HANDLE GetCurrentProcess(void) { return NULL; }

static inline void *HeapAlloc(HANDLE Heap, DWORD Flags, size_t Size)
{
    UCHAR *Block = malloc(Size);

    (void)Heap;
    if (Block)
        memset(Block, (Flags & HEAP_ZERO_MEMORY) ? 0 : 0xcc, Size);
    return Block;
}

static inline BOOL HeapFree(HANDLE Heap, DWORD Flags, void *Block)
{
    (void)Heap;
    (void)Flags;
    free(Block);
    return TRUE;
}

static inline void InitializeCriticalSectionEx(CRITICAL_SECTION *Section, DWORD Spin, DWORD Flags)
{
    (void)Spin;
    (void)Flags;
    Section->DebugInfo = &Section->Debug;
}

static inline void DeleteCriticalSection(CRITICAL_SECTION *Section) { Section->DebugInfo = NULL; }
static inline void EnterCriticalSection(CRITICAL_SECTION *Section) { (void)Section; }
static inline void LeaveCriticalSection(CRITICAL_SECTION *Section) { (void)Section; }

static inline HANDLE CreateFileW(const WCHAR *Name, DWORD Access, DWORD Share, void *Security, DWORD Disposition,
                                 DWORD Attributes, HANDLE Template)
{
    (void)Name; (void)Access; (void)Share; (void)Security; (void)Disposition; (void)Attributes; (void)Template;
    HostPosition = 0;
    return HostFile;
}

static inline BOOL CloseHandle(HANDLE Handle) { (void)Handle; return TRUE; }

static inline BOOL DuplicateHandle(HANDLE From, HANDLE Handle, HANDLE To, HANDLE *Result, DWORD Access, BOOL Inherit,
                                   DWORD Options)
{
    (void)From; (void)To; (void)Access; (void)Inherit; (void)Options;
    *Result = Handle;
    return TRUE;
}

static inline BOOL SetFilePointerEx(HANDLE File, LARGE_INTEGER Distance, LARGE_INTEGER *Position, DWORD Method)
{
    LONGLONG Target = Distance.QuadPart + (Method == FILE_CURRENT ? HostPosition : 0);

    (void)File;
    if (Target < 0)
        return FALSE;
    HostPosition = Target;
    if (Position)
        Position->QuadPart = Target;
    return TRUE;
}

static inline BOOL ReadFile(HANDLE File, void *Buffer, DWORD Length, DWORD *Done, void *Overlapped)
{
    ULONGLONG Left = HostPosition < HostFileSize ? HostFileSize - HostPosition : 0;

    (void)File;
    (void)Overlapped;
    *Done = Length < Left ? Length : (DWORD)Left;
    memcpy(Buffer, HostFile + HostPosition, *Done);
    HostPosition += *Done;
    return TRUE;
}

static inline int MultiByteToWideChar(UINT Page, DWORD Flags, const char *Text, int Length, WCHAR *Wide, int Size)
{
    int i;

    (void)Page;
    (void)Flags;
    for (i = 0; i < Length && i < Size; i++)
        Wide[i] = (UCHAR)Text[i];
    return i;
}

static inline int HostCompare(const WCHAR *Left, const WCHAR *Right, size_t Length)
{
    for (; Length; Length--, Left++, Right++)
    {
        int a = *Left >= 'A' && *Left <= 'Z' ? *Left + 32 : *Left, b = *Right >= 'A' && *Right <= 'Z' ? *Right + 32 : *Right;

        if (a != b || !a)
            return a - b;
    }
    return 0;
}

static inline size_t HostLength(const WCHAR *Text)
{
    size_t i;

    for (i = 0; Text[i]; i++);
    return i;
}

#define wcsicmp(Left, Right) HostCompare(Left, Right, ~(size_t)0)
#define wcsnicmp HostCompare
#define lstrlenW HostLength
#define lstrcpyW(To, From) memcpy(To, From, (HostLength(From) + 1) * sizeof(WCHAR))

static inline void lstrcpynW(WCHAR *To, const WCHAR *From, int Size)
{
    while (--Size > 0 && *From)
        *To++ = *From++;
    *To = 0;
}
