/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A program whose fixed address is taken does not start, and leaves nothing of its process behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <ndk/psfuncs.h>

#define ATTEMPTS 8

static const ULONG Bases[] = { 0x7ffe0000, 0x00000000, 0xfff00000, 0xc0000000, 0x7fff0000 };

static BOOL
WriteFixedImage(PCWSTR Source, PCWSTR Destination, ULONG Base)
{
    HANDLE File, Mapping;
    PIMAGE_NT_HEADERS NtHeaders;
    PUCHAR View = NULL;

    if (!CopyFileW(Source, Destination, FALSE))
        return FALSE;
    File = CreateFileW(Destination, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Mapping = CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, 0, NULL);
    if (Mapping)
    {
        View = MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, 0);
        if (View)
        {
            NtHeaders = (PIMAGE_NT_HEADERS)(View + ((PIMAGE_DOS_HEADER)View)->e_lfanew);
            NtHeaders->FileHeader.Characteristics |= IMAGE_FILE_RELOCS_STRIPPED;
            NtHeaders->OptionalHeader.DllCharacteristics &= ~IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE;
            NtHeaders->OptionalHeader.ImageBase = Base;
            UnmapViewOfFile(View);
        }
        CloseHandle(Mapping);
    }
    CloseHandle(File);
    return View != NULL;
}

static BOOL
Start(PCWSTR Image, PDWORD ExitCode)
{
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    WCHAR CommandLine[MAX_PATH + 32];

    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" CreateProcessNoRoom child", Image);
    SetLastError(0xdeadbeef);
    if (!CreateProcessW(Image, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
        return FALSE;
    WaitForSingleObject(ProcessInfo.hProcess, INFINITE);
    GetExitCodeProcess(ProcessInfo.hProcess, ExitCode);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
    return TRUE;
}

static VOID
TestBase(PCWSTR Source, PCWSTR Fixed, ULONG Base)
{
    DWORD ExitCode, FirstCode = 0, FirstError = 0, Error;
    BOOL Started, FirstStarted = FALSE;
    ULONG i;

    if (!WriteFixedImage(Source, Fixed, Base))
    {
        skip("0x%lx: cannot write the image: %lu\n", Base, GetLastError());
        return;
    }
    for (i = 0; i < ATTEMPTS; i++)
    {
        ExitCode = 0;
        Started = Start(Fixed, &ExitCode);
        Error = Started ? 0 : GetLastError();
        if (i == 0)
        {
            FirstStarted = Started;
            FirstError = Error;
            FirstCode = ExitCode;
            ok(Started, "0x%lx: error %lu\n", Base, Error);
            ok(ExitCode == STATUS_INVALID_IMAGE_FORMAT, "0x%lx: exit code 0x%lx\n", Base, ExitCode);
        }
        ok(Started == FirstStarted && Error == FirstError && ExitCode == FirstCode,
           "0x%lx.%lu: %d, error %lu, exit code 0x%lx\n", Base, i, Started, Error, ExitCode);

        ExitCode = 0;
        ok(Start(Source, &ExitCode), "0x%lx.%lu: the next program did not start: %lu\n", Base, i, GetLastError());
        ok(ExitCode == 42, "0x%lx.%lu: the next program returned 0x%lx\n", Base, i, ExitCode);
    }
    ok(DeleteFileW(Fixed), "0x%lx: the image is still in use: %lu\n", Base, GetLastError());
}

static VOID
TestClone(PCWSTR Source)
{
    DWORD ExitCode;
    NTSTATUS Status, First = STATUS_SUCCESS;
    HANDLE Process;
    ULONG i;

    for (i = 0; i < ATTEMPTS; i++)
    {
        Process = NULL;
        Status = NtCreateProcessEx(&Process, PROCESS_ALL_ACCESS, NULL, NtCurrentProcess(), 0, NULL, NULL, NULL, 0);
        if (i == 0)
        {
            First = Status;
            trace("clone: 0x%lx\n", Status);
        }
        ok(Status == First, "clone %lu: 0x%lx, at first 0x%lx\n", i, Status, First);
        if (NT_SUCCESS(Status))
        {
            NtTerminateProcess(Process, 0);
            CloseHandle(Process);
        }
        ExitCode = 0;
        ok(Start(Source, &ExitCode), "clone %lu: the next program did not start: %lu\n", i, GetLastError());
        ok(ExitCode == 42, "clone %lu: the next program returned 0x%lx\n", i, ExitCode);
    }
}

START_TEST(CreateProcessNoRoom)
{
    WCHAR Source[MAX_PATH], Directory[MAX_PATH], Fixed[MAX_PATH];
    char **Arguments;
    ULONG i;

    if (winetest_get_mainargs(&Arguments) >= 3)
        ExitProcess(42);

    GetModuleFileNameW(NULL, Source, ARRAYSIZE(Source));
    GetTempPathW(ARRAYSIZE(Directory), Directory);
    StringCchPrintfW(Fixed, ARRAYSIZE(Fixed), L"%sno_room_%lu.exe", Directory, GetCurrentProcessId());
    for (i = 0; i < ARRAYSIZE(Bases); i++)
        TestBase(Source, Fixed, Bases[i]);
    TestClone(Source);
}
