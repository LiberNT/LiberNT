/*
 * PROJECT:     LiberNT DriverQuery
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read the link date of a local driver image
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <wchar.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <winsvc.h>

#ifndef IMAGE_DEBUG_TYPE_REPRO
#define IMAGE_DEBUG_TYPE_REPRO 16
#endif

static BOOL
ReadRecord(HANDLE File, PVOID Data, DWORD Size)
{
    DWORD Read;

    return ReadFile(File, Data, Size, &Read, NULL) && Read == Size;
}

static BOOL
SeekFile(HANDLE File, LONGLONG Position)
{
    LARGE_INTEGER Offset;

    Offset.QuadPart = Position;
    return SetFilePointerEx(File, Offset, NULL, FILE_BEGIN);
}

static BOOL
HasLinkTimestamp(HANDLE File, WORD SectionCount, IMAGE_DATA_DIRECTORY Debug)
{
    IMAGE_SECTION_HEADER Section;
    IMAGE_DEBUG_DIRECTORY Entry;
    DWORD Offset, Count, Index;

    if (!Debug.Size)
        return TRUE;
    if (Debug.Size > 64 * 1024 || Debug.Size % sizeof(Entry))
        return FALSE;

    for (Index = 0; Index < SectionCount; ++Index)
    {
        if (!ReadRecord(File, &Section, sizeof(Section)))
            return FALSE;
        if (Debug.VirtualAddress < Section.VirtualAddress)
            continue;
        Offset = Debug.VirtualAddress - Section.VirtualAddress;
        if (Offset >= Section.SizeOfRawData || Debug.Size > Section.SizeOfRawData - Offset)
            continue;
        if (!SeekFile(File, (LONGLONG)Section.PointerToRawData + Offset))
            return FALSE;

        Count = Debug.Size / sizeof(Entry);
        for (Index = 0; Index < Count; ++Index)
        {
            if (!ReadRecord(File, &Entry, sizeof(Entry)) || Entry.Type == IMAGE_DEBUG_TYPE_REPRO)
                return FALSE;
        }
        return TRUE;
    }
    return FALSE;
}

static DWORD
ReadLinkTimestamp(HANDLE File)
{
    IMAGE_DOS_HEADER Dos;
    IMAGE_FILE_HEADER Header;
    IMAGE_DATA_DIRECTORY Debug = { 0 };
    DWORD Signature, ReadSize;
    LONGLONG SectionOffset;
    union
    {
        WORD Magic;
        IMAGE_OPTIONAL_HEADER32 Pe32;
        IMAGE_OPTIONAL_HEADER64 Pe64;
    } Optional;

    if (!ReadRecord(File, &Dos, sizeof(Dos)) || Dos.e_magic != IMAGE_DOS_SIGNATURE ||
        Dos.e_lfanew < (LONG)sizeof(Dos) || !SeekFile(File, Dos.e_lfanew) ||
        !ReadRecord(File, &Signature, sizeof(Signature)) || Signature != IMAGE_NT_SIGNATURE ||
        !ReadRecord(File, &Header, sizeof(Header)) ||
        !Header.TimeDateStamp || Header.TimeDateStamp == MAXDWORD)
        return 0;

    ReadSize = min(Header.SizeOfOptionalHeader, sizeof(Optional));
    if (ReadSize < sizeof(Optional.Magic) || !ReadRecord(File, &Optional, ReadSize))
        return 0;
    if (Optional.Magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC)
    {
        if (ReadSize >= FIELD_OFFSET(IMAGE_OPTIONAL_HEADER32, DataDirectory) +
                        (IMAGE_DIRECTORY_ENTRY_DEBUG + 1) * sizeof(Debug) &&
            Optional.Pe32.NumberOfRvaAndSizes > IMAGE_DIRECTORY_ENTRY_DEBUG)
            Debug = Optional.Pe32.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    }
    else if (Optional.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC)
    {
        if (ReadSize >= FIELD_OFFSET(IMAGE_OPTIONAL_HEADER64, DataDirectory) +
                        (IMAGE_DIRECTORY_ENTRY_DEBUG + 1) * sizeof(Debug) &&
            Optional.Pe64.NumberOfRvaAndSizes > IMAGE_DIRECTORY_ENTRY_DEBUG)
            Debug = Optional.Pe64.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    }
    else
    {
        return 0;
    }

    SectionOffset = (LONGLONG)Dos.e_lfanew + sizeof(Signature) + sizeof(Header) + Header.SizeOfOptionalHeader;
    if (!SeekFile(File, SectionOffset) || !HasLinkTimestamp(File, Header.NumberOfSections, Debug))
        return 0;
    return Header.TimeDateStamp;
}

static HANDLE
OpenDriverImage(PCWSTR Command)
{
    WCHAR Expanded[MAX_PATH], FullPath[MAX_PATH];
    PWSTR Path = Expanded;
    DWORD Size;

    Size = ExpandEnvironmentStringsW(Command, Expanded, ARRAYSIZE(Expanded));
    if (!Size || Size > ARRAYSIZE(Expanded))
        return INVALID_HANDLE_VALUE;
    if (*Path == L'\"' && Size > 2 && Expanded[Size - 2] == L'\"')
    {
        Expanded[Size - 2] = UNICODE_NULL;
        ++Path;
    }
    if (!wcsncmp(Path, L"\\??\\", 4))
        Path += 4;
    if (!_wcsnicmp(Path, L"\\SystemRoot\\", 12))
        Path += 12;
    if (!*Path || *Path == L'\\')
        return INVALID_HANDLE_VALUE;
    if (Path[1] != L':')
    {
        Size = GetSystemWindowsDirectoryW(FullPath, ARRAYSIZE(FullPath));
        if (!Size || Size >= ARRAYSIZE(FullPath) || wcslen(Path) + 2 > ARRAYSIZE(FullPath) - Size)
            return INVALID_HANDLE_VALUE;
        FullPath[Size++] = L'\\';
        wcscpy(FullPath + Size, Path);
        Path = FullPath;
    }
    else if (Path[2] != L'\\')
    {
        return INVALID_HANDLE_VALUE;
    }

    return CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
}

static DWORD
QueryDriverTimestamp(SC_HANDLE Manager, PCWSTR Name)
{
    HANDLE Heap = GetProcessHeap(), File;
    SC_HANDLE Service;
    QUERY_SERVICE_CONFIGW *Config;
    DWORD Needed, Timestamp = 0;

    Service = OpenServiceW(Manager, Name, SERVICE_QUERY_CONFIG);
    if (!Service)
        return 0;
    if (!QueryServiceConfigW(Service, NULL, 0, &Needed) && GetLastError() == ERROR_INSUFFICIENT_BUFFER)
    {
        Config = HeapAlloc(Heap, 0, Needed);
        if (Config)
        {
            if (QueryServiceConfigW(Service, Config, Needed, &Needed))
            {
                File = OpenDriverImage(Config->lpBinaryPathName);
                if (File != INVALID_HANDLE_VALUE)
                {
                    if (GetFileType(File) == FILE_TYPE_DISK)
                        Timestamp = ReadLinkTimestamp(File);
                    CloseHandle(File);
                }
            }
            HeapFree(Heap, 0, Config);
        }
    }
    CloseServiceHandle(Service);
    return Timestamp;
}

VOID
GetDriverLinkDate(SC_HANDLE Manager, PCWSTR Name, PWSTR Date, DWORD DateLength)
{
    DWORD Timestamp = QueryDriverTimestamp(Manager, Name);
    ULARGE_INTEGER Ticks;
    FILETIME FileTime;
    SYSTEMTIME UTC, Local;
    int Length;

    if (!Timestamp)
        return;

    Ticks.QuadPart = 116444736000000000ULL + (ULONGLONG)Timestamp * 10000000;
    FileTime.dwLowDateTime = Ticks.LowPart;
    FileTime.dwHighDateTime = Ticks.HighPart;
    if (!FileTimeToSystemTime(&FileTime, &UTC) || !SystemTimeToTzSpecificLocalTime(NULL, &UTC, &Local))
        return;
    Length = GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &Local, NULL, Date, DateLength);
    if (Length > 0 && (DWORD)Length < DateLength)
    {
        Date[Length - 1] = L' ';
        if (!GetTimeFormatW(LOCALE_USER_DEFAULT, 0, &Local, NULL, Date + Length, DateLength - Length))
            Date[Length - 1] = UNICODE_NULL;
    }
}
