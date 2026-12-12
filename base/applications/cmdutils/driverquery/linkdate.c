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
#include <string.h>

#include "imageinfo.h"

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

static VOID
ReadImageSizes(HANDLE File, WORD SectionCount, DWORD Alignment, DRIVER_IMAGE_SIZES *Sizes)
{
    DRIVER_IMAGE_SIZES Result = { 0 };
    IMAGE_SECTION_HEADER Section;
    ULONGLONG Size;
    UINT Index;

    if (!Alignment)
        return;
    for (Index = 0; Index < SectionCount; ++Index)
    {
        if (!ReadRecord(File, &Section, sizeof(Section)))
            return;
        Size = ((ULONGLONG)Section.Misc.VirtualSize + Alignment - 1) / Alignment * Alignment;
        if (!memcmp(Section.Name, "PAGE", 4))
            Result.Paged += Size;
        else if (!memcmp(Section.Name, "INIT", 4))
            Result.Init += Size;
        else if (Section.Characteristics & IMAGE_SCN_CNT_CODE)
            Result.Code += Size;
        else if (Section.Characteristics & IMAGE_SCN_CNT_UNINITIALIZED_DATA)
            Result.Bss += Size;
    }
    Result.SizesValid = TRUE;
    *Sizes = Result;
}

static DWORD
ReadImageHeaders(HANDLE File, DRIVER_IMAGE_SIZES *Sizes)
{
    IMAGE_DOS_HEADER Dos;
    IMAGE_FILE_HEADER Header;
    IMAGE_DATA_DIRECTORY Debug = { 0 };
    DWORD Signature, ReadSize, Alignment;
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
        !ReadRecord(File, &Header, sizeof(Header)))
        return 0;

    ReadSize = min(Header.SizeOfOptionalHeader, sizeof(Optional));
    if (ReadSize < sizeof(Optional.Magic) || !ReadRecord(File, &Optional, ReadSize))
        return 0;
    if (Optional.Magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC)
    {
        if (ReadSize < FIELD_OFFSET(IMAGE_OPTIONAL_HEADER32, FileAlignment))
            return 0;
        Alignment = Optional.Pe32.SectionAlignment;
        if (ReadSize >= FIELD_OFFSET(IMAGE_OPTIONAL_HEADER32, DataDirectory) +
                        (IMAGE_DIRECTORY_ENTRY_DEBUG + 1) * sizeof(Debug) &&
            Optional.Pe32.NumberOfRvaAndSizes > IMAGE_DIRECTORY_ENTRY_DEBUG)
            Debug = Optional.Pe32.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    }
    else if (Optional.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC)
    {
        if (ReadSize < FIELD_OFFSET(IMAGE_OPTIONAL_HEADER64, FileAlignment))
            return 0;
        Alignment = Optional.Pe64.SectionAlignment;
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
    if (Sizes && SeekFile(File, SectionOffset))
        ReadImageSizes(File, Header.NumberOfSections, Alignment, Sizes);
    if (!Header.TimeDateStamp || Header.TimeDateStamp == MAXDWORD ||
        !SeekFile(File, SectionOffset) || !HasLinkTimestamp(File, Header.NumberOfSections, Debug))
        return 0;
    return Header.TimeDateStamp;
}

static BOOL
ResolveDriverPath(PCWSTR Command, PWSTR FullPath, DWORD Capacity)
{
    WCHAR Expanded[MAX_PATH];
    PWSTR Path = Expanded;
    DWORD Size, Length;

    if (!Command)
        return FALSE;
    Size = ExpandEnvironmentStringsW(Command, Expanded, ARRAYSIZE(Expanded));
    if (!Size || Size > ARRAYSIZE(Expanded))
        return FALSE;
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
        return FALSE;

    Length = wcslen(Path);
    if (Path[1] == L':')
    {
        if (Path[2] != L'\\' || Length >= Capacity)
            return FALSE;
        wcscpy(FullPath, Path);
        return TRUE;
    }

    Size = GetSystemWindowsDirectoryW(FullPath, Capacity);
    if (!Size || Size >= Capacity || Length + 2 > Capacity - Size)
    {
        FullPath[0] = UNICODE_NULL;
        return FALSE;
    }
    FullPath[Size++] = L'\\';
    wcscpy(FullPath + Size, Path);
    return TRUE;
}

VOID
GetDriverImageInfo(PCWSTR ConfiguredPath, PWSTR Path, DWORD PathLength,
                   PWSTR Date, DWORD DateLength, DRIVER_IMAGE_SIZES *Sizes)
{
    HANDLE File;
    DWORD Timestamp = 0;
    ULARGE_INTEGER Ticks;
    FILETIME FileTime;
    SYSTEMTIME UTC, Local;
    int Length;

    if (!ResolveDriverPath(ConfiguredPath, Path, PathLength))
        return;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File != INVALID_HANDLE_VALUE)
    {
        if (GetFileType(File) == FILE_TYPE_DISK)
            Timestamp = ReadImageHeaders(File, Sizes);
        CloseHandle(File);
    }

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
