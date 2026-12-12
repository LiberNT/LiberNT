/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test FormatEx on a volume that is in use
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winioctl.h>
#include <ndk/rtlfuncs.h>
#include <fmifs/fmifs.h>

#define SCRATCH_LABEL L"LNTFMTTEST"
#define FORMAT_LABEL L"LNTFMTNTFS"
#define MAX_COMMANDS 64

typedef VOID (NTAPI *PFORMATEX)(PWCHAR, FMIFS_MEDIA_FLAG, PWCHAR, PWCHAR, BOOLEAN, ULONG, PFMIFSCALLBACK);

typedef enum _HOLDER
{
    HoldVolumeData,
    HoldFile,
    HoldVolumeAttributes,
} HOLDER;

static PFORMATEX pFormatEx;
static CALLBACKCOMMAND Commands[MAX_COMMANDS];
static ULONG CommandCount;
static ULONG InUseCount;
static ULONG DoneCount;
static BOOLEAN DoneSuccess;

static BOOLEAN NTAPI
FormatCallback(
    _In_ CALLBACKCOMMAND Command,
    _In_ ULONG SubAction,
    _In_ PVOID ActionInfo)
{
    if (Command == PROGRESS || Command == STRUCTUREPROGRESS)
        return TRUE;
    if (CommandCount < MAX_COMMANDS)
        Commands[CommandCount] = Command;
    CommandCount++;
    if (Command == VOLUMEINUSE)
        InUseCount++;
    if (Command == DONE)
    {
        DoneCount++;
        DoneSuccess = *(PBOOLEAN)ActionInfo;
    }
    return TRUE;
}

static WCHAR
FindScratchVolume(VOID)
{
    WCHAR Root[] = L"?:\\";
    WCHAR Label[MAX_PATH + 1];
    WCHAR Letter;

    for (Letter = L'C'; Letter <= L'Z'; Letter++)
    {
        Root[0] = Letter;
        if (GetDriveTypeW(Root) != DRIVE_FIXED)
            continue;
        if (!GetVolumeInformationW(Root, Label, ARRAYSIZE(Label), NULL, NULL, NULL, NULL, 0))
            continue;
        if (_wcsicmp(Label, SCRATCH_LABEL) == 0 || _wcsicmp(Label, FORMAT_LABEL) == 0)
            return Letter;
    }
    return UNICODE_NULL;
}

static VOID
FormatHeld(
    _In_ WCHAR Letter,
    _In_ HOLDER Holder)
{
    WCHAR Root[] = L"?:\\";
    WCHAR Device[] = L"\\\\.\\?:";
    WCHAR File[] = L"?:\\held.txt";
    WCHAR FileSystem[MAX_PATH + 1];
    WCHAR OldFileSystem[MAX_PATH + 1];
    WCHAR Label[MAX_PATH + 1];
    BYTE Sector[512];
    HANDLE Held;
    DWORD Read;
    BOOL Ret;

    Root[0] = Letter;
    Device[4] = Letter;
    File[0] = Letter;
    OldFileSystem[0] = UNICODE_NULL;
    GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, OldFileSystem, ARRAYSIZE(OldFileSystem));

    if (Holder == HoldVolumeData)
        Held = CreateFileW(Device, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    else if (Holder == HoldFile)
        Held = CreateFileW(File, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_ALWAYS, 0, NULL);
    else
        Held = CreateFileW(Device, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    ok(Held != INVALID_HANDLE_VALUE, "Holder %d: CreateFile failed, error %lu\n", Holder, GetLastError());
    if (Held == INVALID_HANDLE_VALUE)
        return;

    CommandCount = 0;
    InUseCount = 0;
    DoneCount = 0;
    DoneSuccess = FALSE;
    pFormatEx(Root, FMIFS_HARDDISK, L"NTFS", FORMAT_LABEL, TRUE, 0, FormatCallback);
    ok(DoneCount == 1, "Holder %d: DONE was reported %lu times\n", Holder, DoneCount);

    if (Holder == HoldVolumeAttributes)
    {
        ok(InUseCount == 0, "Holder %d: VOLUMEINUSE was reported %lu times\n", Holder, InUseCount);
        ok(DoneSuccess == TRUE, "Holder %d: FormatEx reported failure\n", Holder);
    }
    else
    {
        ok(CommandCount == 2, "Holder %d: %lu callbacks were reported\n", Holder, CommandCount);
        ok(Commands[0] == VOLUMEINUSE, "Holder %d: first callback is %d\n", Holder, Commands[0]);
        ok(Commands[1] == DONE, "Holder %d: second callback is %d\n", Holder, Commands[1]);
        ok(DoneSuccess == FALSE, "Holder %d: FormatEx reported success\n", Holder);
    }

    if (Holder == HoldVolumeData)
    {
        SetFilePointer(Held, 0, NULL, FILE_BEGIN);
        Ret = ReadFile(Held, Sector, sizeof(Sector), &Read, NULL);
        ok(Ret, "Holder %d: the held volume handle no longer reads, error %lu\n", Holder, GetLastError());
    }
    CloseHandle(Held);
    if (Holder == HoldFile)
        DeleteFileW(File);

    Label[0] = UNICODE_NULL;
    FileSystem[0] = UNICODE_NULL;
    Ret = GetVolumeInformationW(Root, Label, ARRAYSIZE(Label), NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem));
    ok(Ret, "Holder %d: GetVolumeInformation failed, error %lu\n", Holder, GetLastError());
    if (!Ret)
        return;
    if (Holder == HoldVolumeAttributes)
    {
        ok(wcscmp(FileSystem, L"NTFS") == 0, "Holder %d: file system is %ls\n", Holder, FileSystem);
        ok(_wcsicmp(Label, FORMAT_LABEL) == 0, "Holder %d: label is %ls\n", Holder, Label);
    }
    else
    {
        ok(wcscmp(FileSystem, OldFileSystem) == 0, "Holder %d: file system changed from %ls to %ls\n",
           Holder, OldFileSystem, FileSystem);
    }
}

START_TEST(FormatEx)
{
    HMODULE Module;
    WCHAR Letter;

    Letter = FindScratchVolume();
    if (Letter == UNICODE_NULL)
    {
        skip("No fixed volume labelled %ls or %ls\n", SCRATCH_LABEL, FORMAT_LABEL);
        return;
    }

    Module = LoadLibraryW(L"fmifs.dll");
    ok(Module != NULL, "LoadLibrary(fmifs.dll) failed, error %lu\n", GetLastError());
    if (Module == NULL)
        return;
    pFormatEx = (PFORMATEX)GetProcAddress(Module, "FormatEx");
    ok(pFormatEx != NULL, "FormatEx is not exported\n");
    if (pFormatEx == NULL)
        return;

    FormatHeld(Letter, HoldVolumeData);
    FormatHeld(Letter, HoldFile);
    FormatHeld(Letter, HoldVolumeAttributes);

    FreeLibrary(Module);
}
