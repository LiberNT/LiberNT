/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     format /Y must suppress the destructive fixed-volume confirmation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <wctype.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>

#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>
#include <fmifs/fmifs.h>
#include <conutils.h>
#include <stream_private.h>

#include "resource.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

CON_STREAM csStdIn, csStdOut, csStdErr;

extern BOOL Error;
extern BOOL QuickFormat;
extern DWORD ClusterSize;
extern BOOL CompressDrive;
extern BOOL GotALabel;
extern BOOL ForceDismount;
extern BOOL NoPrompt;
extern PWCHAR Label;
extern PWCHAR Drive;
extern PWCHAR FileSystem;
extern WCHAR RootDirectory[MAX_PATH];
extern WCHAR LabelString[12];
int wmain(int argc, WCHAR *argv[]);

static int InputReads, FormatCalls, FormatCompleted, UnsupportedCallbacks;
static const WCHAR *InputLines[2];
static unsigned InputLineIndex;

WCHAR *fgetws(WCHAR *Buffer, int Count, FILE *Stream)
{
    const WCHAR *Line;
    size_t Length;

    (void)Stream;
    ++InputReads;
    if (InputLineIndex >= ARRAYSIZE(InputLines))
        return NULL;
    Line = InputLines[InputLineIndex];
    if (!Line)
        return NULL;
    ++InputLineIndex;
    Length = wcslen(Line);
    CHECK((size_t)Count > Length);
    wcscpy(Buffer, Line);
    return Buffer;
}

BOOL ConStreamInit(PCON_STREAM Stream, PVOID Handle, CON_STREAM_MODE Mode, UINT CacheCodePage)
{
    (void)Stream;
    (void)Handle;
    (void)Mode;
    (void)CacheCodePage;
    return TRUE;
}

HANDLE WINAPI GetStdHandle(DWORD Handle)
{
    return (HANDLE)(ULONG_PTR)Handle;
}

INT __cdecl ConResPrintf(PCON_STREAM Stream, UINT Message, ...)
{
    (void)Stream;
    (void)Message;
    return 0;
}

INT __cdecl ConPrintf(PCON_STREAM Stream, PCWSTR Format, ...)
{
    (void)Stream;
    (void)Format;
    return 0;
}

INT ConResPuts(PCON_STREAM Stream, UINT Message)
{
    (void)Stream;
    if (Message == STRING_NO_SUPPORT)
        ++UnsupportedCallbacks;
    return 0;
}

INT ConPuts(PCON_STREAM Stream, PCWSTR Text)
{
    (void)Stream;
    (void)Text;
    return 0;
}

INT ConMsgPuts(PCON_STREAM Stream, DWORD Flags, LPCVOID Source, DWORD Message, DWORD Language)
{
    (void)Stream;
    (void)Flags;
    (void)Source;
    (void)Message;
    (void)Language;
    return 0;
}

UINT WINAPI GetDriveTypeW(LPCWSTR Root)
{
    CHECK(!wcscmp(Root, L"Z:\\"));
    return DRIVE_FIXED;
}

UINT WINAPI GetWindowsDirectoryW(LPWSTR Buffer, UINT Size)
{
    const WCHAR Directory[] = L"C:\\Windows";

    CHECK(Size > wcslen(Directory));
    wcscpy(Buffer, Directory);
    return wcslen(Directory);
}

BOOL WINAPI GetVolumeInformationW(LPCWSTR Root, LPWSTR VolumeName, DWORD VolumeNameSize,
                                  LPDWORD SerialNumber, LPDWORD MaximumComponentLength,
                                  LPDWORD FileSystemFlags, LPWSTR FileSystemName, DWORD FileSystemNameSize)
{
    CHECK(!wcscmp(Root, L"Z:\\"));
    if (VolumeName)
    {
        CHECK(VolumeNameSize > 3);
        wcscpy(VolumeName, L"OLD");
    }
    if (SerialNumber)
        *SerialNumber = 0x12345678;
    if (MaximumComponentLength)
        *MaximumComponentLength = 255;
    if (FileSystemFlags)
        *FileSystemFlags = 0;
    if (FileSystemName)
    {
        CHECK(FileSystemNameSize > 3);
        wcscpy(FileSystemName, L"FAT");
    }
    return TRUE;
}

BOOL NTAPI QueryDeviceInformation(PCWSTR Root, PVOID Information, ULONG Size)
{
    PDEVICE_INFORMATION Device = Information;

    CHECK(!wcscmp(Root, L"Z:\\"));
    CHECK(Size == sizeof(*Device));
    Device->DeviceFlags = 0;
    Device->SectorSize = 512;
    Device->SectorCount.QuadPart = 65536;
    return TRUE;
}

BOOL WINAPI GetDiskFreeSpaceExW(LPCWSTR Root, PULARGE_INTEGER FreeAvailable,
                                PULARGE_INTEGER Total, PULARGE_INTEGER TotalFree)
{
    CHECK(!wcscmp(Root, L"Z:\\"));
    if (FreeAvailable)
        FreeAvailable->QuadPart = 1024ULL * 1024ULL;
    Total->QuadPart = 32ULL * 1024ULL * 1024ULL;
    if (TotalFree)
        TotalFree->QuadPart = 1024ULL * 1024ULL;
    return TRUE;
}

int WINAPI LoadStringW(HINSTANCE Instance, UINT Message, LPWSTR Buffer, int BufferLength)
{
    static const WCHAR YesNo[] = L"YN";
    static const WCHAR Text[] = L"message";
    const WCHAR *String = Message == STRING_YES_NO_FAQ ? YesNo : Text;

    (void)Instance;
    if (!BufferLength)
    {
        *(const WCHAR **)Buffer = String;
        return wcslen(String);
    }
    CHECK((size_t)BufferLength > wcslen(String));
    wcscpy(Buffer, String);
    return wcslen(String);
}

BOOL WINAPI SetVolumeLabelW(LPCWSTR Root, LPCWSTR VolumeLabel)
{
    CHECK(!wcscmp(Root, L"Z:\\"));
    (void)VolumeLabel;
    return TRUE;
}

DWORD WINAPI GetLastError(VOID)
{
    return 0;
}

BOOLEAN NTAPI EnableVolumeCompression(PWCHAR Root, USHORT Compression)
{
    (void)Root;
    (void)Compression;
    return TRUE;
}

BOOLEAN NTAPI QueryAvailableFileSystemFormat(DWORD Index, PWCHAR FileSystem,
                                             UCHAR *Major, UCHAR *Minor, BOOLEAN *Latest)
{
    (void)Index;
    (void)FileSystem;
    (void)Major;
    (void)Minor;
    (void)Latest;
    return FALSE;
}

VOID NTAPI FormatEx(PWCHAR Root, FMIFS_MEDIA_FLAG Media, PWCHAR Format,
                    PWCHAR VolumeLabel, BOOLEAN Quick, ULONG Cluster,
                    PFMIFSCALLBACK Callback)
{
    BOOLEAN Success = TRUE;

    CHECK(!wcscmp(Root, L"Z:\\"));
    CHECK(Media == FMIFS_HARDDISK);
    CHECK(!_wcsicmp(Format, L"fat"));
    CHECK(!wcscmp(VolumeLabel, L"T"));
    CHECK(Quick);
    CHECK(Cluster == 0);
    ++FormatCalls;
    if (!Callback(STRUCTUREPROGRESS, 0, NULL))
        return;
    if (!Callback(DONEWITHSTRUCTURE, 0, NULL))
        return;
    if (Callback(DONE, 0, &Success))
        FormatCompleted = TRUE;
}

static void Reset(void)
{
    Error = FALSE;
    QuickFormat = FALSE;
    ClusterSize = 0;
    CompressDrive = FALSE;
    GotALabel = FALSE;
    ForceDismount = FALSE;
    NoPrompt = FALSE;
    Label = (PWCHAR)L"";
    Drive = NULL;
    FileSystem = (PWCHAR)L"FAT";
    RootDirectory[0] = 0;
    LabelString[0] = 0;
    InputReads = FormatCalls = FormatCompleted = UnsupportedCallbacks = 0;
    InputLines[0] = NULL;
    InputLines[1] = NULL;
    InputLineIndex = 0;
}

static int RunFormat(BOOLEAN WithNoPrompt, const WCHAR *FirstInput, const WCHAR *SecondInput)
{
    WCHAR Program[] = L"format";
    WCHAR DriveArg[] = L"Z:";
    WCHAR FileSystemArg[] = L"/FS:FAT";
    WCHAR LabelArg[] = L"/V:T";
    WCHAR QuickArg[] = L"/Q";
    WCHAR NoPromptArg[] = L"/Y";
    WCHAR *ArgumentsWithY[] = { Program, DriveArg, FileSystemArg, LabelArg, QuickArg, NoPromptArg };
    WCHAR *ArgumentsWithoutY[] = { Program, DriveArg, FileSystemArg, LabelArg, QuickArg };

    Reset();
    InputLines[0] = FirstInput;
    InputLines[1] = SecondInput;
    if (WithNoPrompt)
        return wmain(6, ArgumentsWithY);
    return wmain(5, ArgumentsWithoutY);
}

int main(void)
{
    int Result = RunFormat(TRUE, NULL, NULL);

    CHECK(Result == 0);
    CHECK(InputReads == 0);
    CHECK(FormatCalls == 1);
    CHECK(FormatCompleted);
    CHECK(!Error);
    CHECK(UnsupportedCallbacks == 0);

    Result = RunFormat(FALSE, L"OLD\n", L"Y\n");
    CHECK(Result == 0);
    CHECK(InputReads == 2);
    CHECK(FormatCalls == 1);
    CHECK(FormatCompleted);
    CHECK(!Error);
    CHECK(UnsupportedCallbacks == 0);

    Result = RunFormat(FALSE, L"OLD\n", L"N\n");
    CHECK(Result == 0);
    CHECK(InputReads == 2);
    CHECK(FormatCalls == 0);
    CHECK(!FormatCompleted);
    CHECK(!Error);
    CHECK(UnsupportedCallbacks == 0);

    return 0;
}
