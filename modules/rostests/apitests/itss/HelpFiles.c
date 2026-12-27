/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read a compressed member of help files whose sizes do not fit together
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <objbase.h>
#include <initguid.h>
#include <wine/itss.h>
#include "HelpFile.h"
#include "HelpFileCases.h"

static IStorage *
OpenHelpFile(const HELP_FILE_CASE *Case, PCWSTR Path)
{
    IStorage *Storage = NULL;
    IITStorage *Factory;
    DWORD Written;
    HANDLE File;
    PUCHAR Data;
    ULONG Size;
    HRESULT hr;

    Data = VirtualAlloc(NULL, HELP_FILE_SIZE, MEM_COMMIT, PAGE_READWRITE);
    Size = BuildHelpFile(Data, &Case->Options);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    ok(WriteFile(File, Data, Size, &Written, NULL) && Written == Size, "WriteFile failed with %lu\n", GetLastError());
    CloseHandle(File);
    VirtualFree(Data, 0, MEM_RELEASE);

    hr = CoCreateInstance(&CLSID_ITStorage, NULL, CLSCTX_INPROC_SERVER, &IID_IITStorage, (void **)&Factory);
    ok(hr == S_OK, "CoCreateInstance returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return NULL;
    hr = IITStorage_StgOpenStorage(Factory, Path, NULL, STGM_READ | STGM_SHARE_DENY_WRITE, NULL, 0, &Storage);
    trace("%s: StgOpenStorage returned 0x%08lx\n", Case->Name, hr);
    if (Case->Length)
        ok(hr == S_OK, "%s: StgOpenStorage returned 0x%08lx\n", Case->Name, hr);
    IITStorage_Release(Factory);
    return SUCCEEDED(hr) ? Storage : NULL;
}

static void
ReadMember(const HELP_FILE_CASE *Case, IStorage *Storage, ULONG Index)
{
    PUCHAR Output = VirtualAlloc(NULL, Case->Request, MEM_COMMIT, PAGE_READWRITE);
    IStream *Stream;
    ULONG Read = 0;
    HRESULT hr;

    hr = IStorage_OpenStream(Storage, L"a.txt", NULL, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, &Stream);
    if (Case->Length)
        ok(hr == S_OK, "%s: OpenStream returned 0x%08lx\n", Case->Name, hr);
    if (SUCCEEDED(hr))
    {
        hr = IStream_Read(Stream, Output, Case->Request, &Read);
        trace("%s: Read %lu returned 0x%08lx, %lu bytes\n", Case->Name, Index, hr, Read);
        ok(Read == Case->Length, "%s: read %lu gave %lu bytes instead of %lu\n", Case->Name, Index, Read, Case->Length);
        ok(CheckContent(Case, Output, Read), "%s: read %lu gave other bytes\n", Case->Name, Index);
        IStream_Release(Stream);
    }
    VirtualFree(Output, 0, MEM_RELEASE);
}

static void
RunCase(const HELP_FILE_CASE *Case)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    IStorage *Storage;

    GetTempPathW(_countof(Directory), Directory);
    GetTempFileNameW(Directory, L"chm", 0, Path);
    CoInitialize(NULL);
    Storage = OpenHelpFile(Case, Path);
    if (Storage)
    {
        ReadMember(Case, Storage, 0);
        ok(HeapValidate(GetProcessHeap(), 0, NULL), "%s: the heap is damaged\n", Case->Name);
        ReadMember(Case, Storage, 1);
        IStorage_Release(Storage);
        ok(HeapValidate(GetProcessHeap(), 0, NULL), "%s: the heap is damaged after closing\n", Case->Name);
    }
    CoUninitialize();
    DeleteFileW(Path);
}

START_TEST(HelpFiles)
{
    char Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    char **Arguments;
    DWORD ExitCode;
    ULONG Index;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        RunCase(&HelpFileCases[atoi(Arguments[2])]);
        return;
    }
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    GetModuleFileNameA(NULL, Path, _countof(Path));
    for (Index = 0; Index < _countof(HelpFileCases); Index++)
    {
        sprintf(CommandLine, "\"%s\" HelpFiles %lu", Path, Index);
        ok(CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
           "%s: CreateProcessA failed with %lu\n", HelpFileCases[Index].Name, GetLastError());
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok(ExitCode == 0, "%s: ended with 0x%08lx\n", HelpFileCases[Index].Name, ExitCode);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}
