/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The component list Setup reads and the files it detects, for tests that include apps.c and define Inf
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define ZEROS L"0000000000000000000000000000000000000000000000000000000000000000"

typedef struct _COMPONENT_LINE
{
    PCWSTR Section, Key, Fields[2];
} COMPONENT_LINE;

static const COMPONENT_LINE Inf[];
static const ULONG InfLines;
static PCWSTR Files[3];
static PCWSTR VersionedFile;
static VS_FIXEDFILEINFO FixedVersion;
HANDLE ProcessHeap;

LONG_PTR WINAPI GetWindowLongPtrW(HWND Window, INT Index)
{
    static SETUPDATA Data;
    return Index == DWLP_USER ? (LONG_PTR)&Data : 0;
}

VOID WINAPI GetNativeSystemInfo(LPSYSTEM_INFO Info) { Info->wProcessorArchitecture = PROCESSOR_ARCHITECTURE_AMD64; }
DWORD WINAPI GetModuleFileNameW(HMODULE Module, LPWSTR Path, DWORD Count)
{
    wcscpy(Path, L"C:\\oobe\\oobe.exe");
    return (DWORD)wcslen(Path);
}
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size); }
LPVOID WINAPI HeapReAlloc(HANDLE Heap, DWORD Flags, LPVOID Old, SIZE_T Size) { return realloc(Old, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Old) { free(Old); return TRUE; }
HINF WINAPI SetupOpenInfFileW(PCWSTR Name, PCWSTR Class, DWORD Style, PUINT Line) { return (HINF)1; }
VOID WINAPI SetupCloseInfFile(HINF File) { }
BOOL WINAPI SetupFindFirstLineW(HINF File, PCWSTR Section, PCWSTR Key, PINFCONTEXT Context)
{
    for (Context->Line = 0; Context->Line < InfLines; Context->Line++)
        if (!wcscmp(Inf[Context->Line].Section, Section) && (!Key || !wcscmp(Inf[Context->Line].Key, Key)))
            return TRUE;
    return FALSE;
}
BOOL WINAPI SetupFindNextLine(PINFCONTEXT In, PINFCONTEXT Out)
{
    Out->Line = In->Line + 1;
    return Out->Line < InfLines && !wcscmp(Inf[Out->Line].Section, Inf[Out->Line - 1].Section);
}
DWORD WINAPI SetupGetFieldCount(PINFCONTEXT Context) { return Inf[Context->Line].Fields[1] ? 2 : 1; }
BOOL WINAPI SetupGetStringFieldW(PINFCONTEXT Context, DWORD Field, PWSTR Buffer, DWORD Count, PDWORD Needed)
{
    if (Field > SetupGetFieldCount(Context))
        return FALSE;
    wcscpy(Buffer, Field ? Inf[Context->Line].Fields[Field - 1] : Inf[Context->Line].Key);
    return TRUE;
}
BOOL WINAPI SetupGetIntField(PINFCONTEXT Context, DWORD Field, PINT Value)
{
    WCHAR Text[16];

    if (!SetupGetStringFieldW(Context, Field, Text, ARRAYSIZE(Text), NULL) ||
        wcscmp(Text, L"72"))
        return FALSE;
    *Value = 72;
    return TRUE;
}
DWORD WINAPI GetFileVersionInfoSizeW(LPCWSTR Path, LPDWORD Handle)
{
    return VersionedFile && !wcscmp(Path, VersionedFile) ? sizeof(FixedVersion) : 0;
}
BOOL WINAPI GetFileVersionInfoW(LPCWSTR Path, DWORD Handle, DWORD Size, LPVOID Data)
{
    if (Size != GetFileVersionInfoSizeW(Path, NULL))
        return FALSE;
    memcpy(Data, &FixedVersion, Size);
    return TRUE;
}
BOOL WINAPI VerQueryValueW(LPCVOID Data, LPCWSTR Entry, LPVOID *Value, PUINT Size)
{
    if (wcscmp(Entry, L"\\"))
        return FALSE;
    *Value = (LPVOID)Data;
    *Size = sizeof(FixedVersion);
    return TRUE;
}
DWORD WINAPI GetFileAttributesW(LPCWSTR Path)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Files); Index++)
        if (Files[Index] && !wcscmp(Files[Index], Path))
            return FILE_ATTRIBUTE_NORMAL;
    return INVALID_FILE_ATTRIBUTES;
}
