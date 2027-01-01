/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the code page of 8-bit names after SetFileApisToOEM and SetFileApisToANSI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

HANDLE WINAPI OpenJobObjectW(DWORD, BOOL, LPCWSTR);

#define KEPT 0xdead

static WCHAR Wide;
static CHAR Input, Output;
static WCHAR Folder[MAX_PATH];

static BOOL
Exists(WCHAR Name)
{
    WCHAR Path[MAX_PATH];

    StringCchPrintfW(Path, MAX_PATH, L"%s%c", Folder, Name);
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

/* The last character of the returned text, or the one before the given number of characters */
#define ok_last(Text, Back) \
    ok(strlen(Text) > (Back) && (Text)[strlen(Text) - 1 - (Back)] == Output, "last characters %02x %02x\n", \
       strlen(Text) > 1 ? (BYTE)(Text)[strlen(Text) - 2] : 0, strlen(Text) ? (BYTE)(Text)[strlen(Text) - 1] : 0)

static void
TestFiles(void)
{
    const CHAR Name[] = { Input, 0 }, Other[] = { Input, 'm', 0 };
    WCHAR Path[MAX_PATH], Text[MAX_PATH];
    CHAR Buffer[MAX_PATH], *Part;
    WIN32_FILE_ATTRIBUTE_DATA Data;
    WIN32_FIND_DATAA Found;
    OFSTRUCT Open;
    HANDLE Handle;
    HFILE Legacy;

    Handle = CreateFileA(Name, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    CloseHandle(Handle);
    ok(Exists(Wide), "the file has another name\n");
    ok(GetFileAttributesA(Name) != INVALID_FILE_ATTRIBUTES, "error %lu\n", GetLastError());
    ok(GetFileAttributesExA(Name, GetFileExInfoStandard, &Data), "error %lu\n", GetLastError());
    ok(SetFileAttributesA(Name, FILE_ATTRIBUTE_ARCHIVE), "error %lu\n", GetLastError());

    /* The full path comes back as ANSI text and is then read as OEM text */
    Legacy = OpenFile(Name, &Open, OF_EXIST);
    ok((Legacy != HFILE_ERROR) == AreFileApisANSI(), "opened %d, error %lu\n", Legacy, GetLastError());
    ok_last(Open.szPathName, 0);

    ZeroMemory(&Found, sizeof(Found));
    Handle = FindFirstFileA(Name, &Found);
    ok(Handle != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    FindClose(Handle);
    ok_last(Found.cFileName, 0);

    Handle = CreateFileA(Name, 0, 0, NULL, OPEN_EXISTING, 0, NULL);
    ZeroMemory(Buffer, sizeof(Buffer));
    ok(GetFinalPathNameByHandleA(Handle, Buffer, MAX_PATH, 0) == strlen(Buffer), "error %lu\n", GetLastError());
    ok_last(Buffer, 0);
    CloseHandle(Handle);

    ZeroMemory(Buffer, sizeof(Buffer));
    ok(GetFullPathNameA(Name, MAX_PATH, Buffer, &Part) == strlen(Buffer), "error %lu\n", GetLastError());
    ok_last(Buffer, 0);
    ok(Part == Buffer + strlen(Buffer) - 1, "part at %d\n", (int)(Part - Buffer));
    ZeroMemory(Buffer, sizeof(Buffer));
    ok(SearchPathA(NULL, Name, NULL, MAX_PATH, Buffer, NULL) != 0, "error %lu\n", GetLastError());
    ok_last(Buffer, 0);
    ZeroMemory(Buffer, sizeof(Buffer));
    ok(GetLongPathNameA(Name, Buffer, MAX_PATH) == 1, "error %lu\n", GetLastError());
    ok_last(Buffer, 0);

    ok(CopyFileA(Name, Other, TRUE), "error %lu\n", GetLastError());
    ok(DeleteFileA(Name), "error %lu\n", GetLastError());
    ok(!Exists(Wide), "the file is still there\n");
    ok(MoveFileA(Other, Name), "error %lu\n", GetLastError());
    ok(Exists(Wide), "the file has another name\n");
    ok(CopyFileExA(Name, Other, NULL, NULL, NULL, 0), "error %lu\n", GetLastError());
    ok(ReplaceFileA(Name, Other, NULL, 0, NULL, NULL), "error %lu\n", GetLastError());
    ok(Exists(Wide), "the file has another name\n");
    ok(MoveFileExA(Name, Other, 0), "error %lu\n", GetLastError());
    ok(MoveFileWithProgressA(Other, Name, NULL, NULL, 0), "error %lu\n", GetLastError());
    ok(Exists(Wide), "the file has another name\n");
    ok(DeleteFileA(Name), "error %lu\n", GetLastError());

    ok(CreateDirectoryA(Name, NULL), "error %lu\n", GetLastError());
    ok(Exists(Wide), "the directory has another name\n");
    ok(SetCurrentDirectoryA(Name), "error %lu\n", GetLastError());
    ZeroMemory(Buffer, sizeof(Buffer));
    ok(GetCurrentDirectoryA(MAX_PATH, Buffer) == strlen(Buffer), "error %lu\n", GetLastError());
    ok_last(Buffer, 0);
    SetCurrentDirectoryW(Folder);
    ok(RemoveDirectoryA(Name), "error %lu\n", GetLastError());

    /* The environment is ANSI in both modes */
    StringCchPrintfW(Path, MAX_PATH, L"%s%c", Folder, Wide);
    GetEnvironmentVariableW(L"TMP", Text, MAX_PATH);
    SetEnvironmentVariableW(L"TMP", Path);
    ZeroMemory(Buffer, sizeof(Buffer));
    ok(GetTempPathA(MAX_PATH, Buffer) == strlen(Buffer), "error %lu\n", GetLastError());
    ok_last(Buffer, 1);
    ZeroMemory(Buffer, sizeof(Buffer));
    ok(GetEnvironmentVariableA("TMP", Buffer, MAX_PATH) == strlen(Buffer), "error %lu\n", GetLastError());
    ok_last(Buffer, 0);
    SetEnvironmentVariableW(L"TMP", Text);

    ok(DefineDosDeviceA(DDD_RAW_TARGET_PATH, "k32page", Name), "error %lu\n", GetLastError());
    ok(QueryDosDeviceW(L"k32page", Text, MAX_PATH) && Text[0] == Wide, "target %04x\n", Text[0]);
    ZeroMemory(Buffer, sizeof(Buffer));
    ok(QueryDosDeviceA("k32page", Buffer, MAX_PATH) != 0, "error %lu\n", GetLastError());
    ok_last(Buffer, 0);
    DefineDosDeviceW(DDD_REMOVE_DEFINITION, L"k32page", NULL);
}

static void
CheckObject(PCSTR Type, HANDLE Made, HANDLE Opened, HANDLE OpenedWide)
{
    ok(Made != NULL, "%s: not made\n", Type);
    ok(Opened != NULL, "%s: not found by the same name\n", Type);
    ok(OpenedWide != NULL, "%s: has another name\n", Type);
    if (OpenedWide)
        CloseHandle(OpenedWide);
    if (Opened)
        CloseHandle(Opened);
    if (Made)
        CloseHandle(Made);
}

static void
TestObjects(void)
{
    const CHAR Name[] = { Input, 0 }, Pipe[] = { '\\', '\\', '.', '\\', 'p', 'i', 'p', 'e', '\\', Input, 0 };
    const WCHAR WideName[] = { Wide, 0 }, WidePipe[] = { '\\', '\\', '.', '\\', 'p', 'i', 'p', 'e', '\\', Wide, 0 };
    HANDLE Made;

    Made = CreateEventA(NULL, TRUE, FALSE, Name);
    CheckObject("event", Made, OpenEventA(SYNCHRONIZE, FALSE, Name), OpenEventW(SYNCHRONIZE, FALSE, WideName));
    Made = CreateMutexA(NULL, FALSE, Name);
    CheckObject("mutex", Made, OpenMutexA(SYNCHRONIZE, FALSE, Name), OpenMutexW(SYNCHRONIZE, FALSE, WideName));
    Made = CreateSemaphoreA(NULL, 1, 1, Name);
    CheckObject("semaphore", Made, OpenSemaphoreA(SYNCHRONIZE, FALSE, Name), OpenSemaphoreW(SYNCHRONIZE, FALSE, WideName));
    Made = CreateWaitableTimerA(NULL, FALSE, Name);
    CheckObject("timer", Made, OpenWaitableTimerA(SYNCHRONIZE, FALSE, Name), OpenWaitableTimerW(SYNCHRONIZE, FALSE, WideName));
    Made = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 0x1000, Name);
    CheckObject("mapping", Made, OpenFileMappingA(FILE_MAP_READ, FALSE, Name), OpenFileMappingW(FILE_MAP_READ, FALSE, WideName));
    Made = CreateJobObjectA(NULL, Name);
    CheckObject("job", Made, OpenJobObjectA(SYNCHRONIZE, FALSE, Name), OpenJobObjectW(SYNCHRONIZE, FALSE, WideName));

    Made = CreateNamedPipeA(Pipe, PIPE_ACCESS_DUPLEX, 0, 1, 16, 16, 0, NULL);
    ok(Made != INVALID_HANDLE_VALUE, "pipe: error %lu\n", GetLastError());
    ok(WaitNamedPipeA(Pipe, 1), "pipe: error %lu\n", GetLastError());
    ok(WaitNamedPipeW(WidePipe, 1), "pipe: error %lu\n", GetLastError());
    CloseHandle(Made);
}

#define ok_fails(Call, Failure, Error) \
    do \
    { \
        SetLastError(KEPT); \
        ok((Call) == (Failure), "%lu characters: " #Call " worked\n", Length); \
        ok(GetLastError() == (Error), "%lu characters: " #Call ": error %lu\n", Length, GetLastError()); \
    } while (0)

/* A name that is too long for a counted string fails before it is used */
static void
TestLength(ULONG Length, DWORD Error)
{
    PSTR Name = HeapAlloc(GetProcessHeap(), 0, Length + 1);
    WIN32_FIND_DATAA Found;

    FillMemory(Name, Length, 'a');
    Name[Length] = ANSI_NULL;
    ok_fails(GetFileAttributesA(Name), INVALID_FILE_ATTRIBUTES, Error);
    ok_fails(CreateFileA(Name, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL), INVALID_HANDLE_VALUE, Error);
    ok_fails(FindFirstFileA(Name, &Found), INVALID_HANDLE_VALUE, Error);
    ok_fails(DeleteFileA(Name), FALSE, Error);
    ok_fails(CreateDirectoryA(Name, NULL), FALSE, Error);
    ok_fails(CopyFileA(Name, "z", FALSE), FALSE, Error);
    ok_fails(CopyFileA("nofile", Name, FALSE), FALSE, Error);
    ok_fails(MoveFileA(Name, "z"), FALSE, Error);
    ok_fails(MoveFileA("nofile", Name), FALSE, Error);
    ok_fails(ReplaceFileA(Name, "z", NULL, 0, NULL, NULL), FALSE, Error);
    ok_fails(ReplaceFileA("nofile", "z", Name, 0, NULL, NULL), FALSE, Error);
    ok_fails(GetDriveTypeA(Name), DRIVE_NO_ROOT_DIR, Error);
    ok_fails(GetVolumeInformationA(Name, NULL, 0, NULL, NULL, NULL, NULL, 0), FALSE, Error);
    ok_fails(SetCurrentDirectoryA(Name), FALSE, Error);
    ok_fails(CreateMailslotA(Name, 0, 0, NULL), INVALID_HANDLE_VALUE, Error);
    ok_fails(FindFirstChangeNotificationA(Name, FALSE, FILE_NOTIFY_CHANGE_FILE_NAME), INVALID_HANDLE_VALUE, Error);
    ok_fails(CreateEventA(NULL, FALSE, FALSE, Name), NULL, Error);
    ok_fails(OpenEventA(SYNCHRONIZE, FALSE, Name), NULL, Error);
    ok_fails(OpenMutexA(SYNCHRONIZE, FALSE, Name), NULL, Error);
    ok_fails(OpenFileMappingA(FILE_MAP_READ, FALSE, Name), NULL, Error);
    ok_fails(OpenJobObjectA(SYNCHRONIZE, FALSE, Name), NULL, Error);
    ok_fails(CreateNamedPipeA(Name, PIPE_ACCESS_DUPLEX, 0, 1, 16, 16, 0, NULL), INVALID_HANDLE_VALUE, Error);
    ok_fails(WaitNamedPipeA(Name, 1), FALSE, Error);
    HeapFree(GetProcessHeap(), 0, Name);
}

/* A longer name than MAX_PATH is no trouble by itself */
static void
TestLongObject(void)
{
    CHAR Name[301];
    WCHAR WideName[301];
    HANDLE Made;
    ULONG i;

    for (i = 0; i < 300; i++)
        Name[i] = WideName[i] = 'b';
    Name[300] = WideName[300] = 0;
    Made = CreateEventA(NULL, TRUE, FALSE, Name);
    CheckObject("long event", Made, OpenEventA(SYNCHRONIZE, FALSE, Name), OpenEventW(SYNCHRONIZE, FALSE, WideName));
}

static void
TestRedirection(void)
{
#ifdef _WIN64
    PVOID Old = &Old;

    SetLastError(KEPT);
    ok(!Wow64DisableWow64FsRedirection(&Old), "disabled\n");
    ok_long(GetLastError(), ERROR_INVALID_FUNCTION);
    ok(Old == &Old, "the value was changed\n");
    SetLastError(KEPT);
    ok(!Wow64RevertWow64FsRedirection(NULL), "reverted\n");
    ok_long(GetLastError(), ERROR_INVALID_FUNCTION);
    SetLastError(KEPT);
    ok(!Wow64EnableWow64FsRedirection(TRUE), "enabled\n");
    ok_long(GetLastError(), ERROR_INVALID_FUNCTION);
#endif
}

START_TEST(FileApisCodePage)
{
    GetModuleFileNameW(NULL, Folder, MAX_PATH);
    wcscpy(wcsrchr(Folder, L'\\') + 1, L"k32page");
    CreateDirectoryW(Folder, NULL);
    wcscat(Folder, L"\\");
    ok(SetCurrentDirectoryW(Folder), "error %lu\n", GetLastError());

    ok(AreFileApisANSI(), "not ANSI at the start\n");
    TestRedirection();
    TestLongObject();
    TestLength(33000, ERROR_INVALID_PARAMETER);
    TestLength(66000, ERROR_FILENAME_EXCED_RANGE);
    TestLength(131073, ERROR_FILENAME_EXCED_RANGE);

    if (GetACP() != 1252 || GetOEMCP() != 437)
    {
        skip("Code pages %u and %u\n", GetACP(), GetOEMCP());
    }
    else
    {
        /* U+00E9 is 82 in the OEM code page and E9 in the ANSI one, and the way back is always ANSI */
        Wide = 0xE9;
        Output = (CHAR)0xE9;
        Input = (CHAR)0xE9;
        TestFiles();
        TestObjects();

        SetLastError(KEPT);
        SetFileApisToOEM();
        ok_long(GetLastError(), KEPT);
        ok(!AreFileApisANSI(), "still ANSI\n");
        Input = (CHAR)0x82;
        TestFiles();
        TestObjects();

        /* U+0398 is E9 in the OEM code page and has no character of its own in the ANSI one */
        Wide = 0x398;
        Output = 'T';
        Input = (CHAR)0xE9;
        TestFiles();
        TestObjects();
        SetFileApisToANSI();
        ok(AreFileApisANSI(), "still OEM\n");
    }

    SetCurrentDirectoryW(L"\\");
    ok(RemoveDirectoryW(Folder), "error %lu\n", GetLastError());
}
