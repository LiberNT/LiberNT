/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test VerifyConsoleIoHandle behavior and its kernel32/kernelbase export surface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef BOOL (WINAPI *PFN_VERIFY_CONSOLE_IO_HANDLE)(HANDLE);

typedef struct _NAMED_EXPORT_INFO
{
    BOOL Present;
    BOOL Forwarder;
    CHAR ForwarderTarget[MAX_PATH];
} NAMED_EXPORT_INFO;

static
BOOL
GetNamedExportInfo(
    _In_ PCWSTR ModuleName,
    _In_ PCSTR ExportName,
    _Out_ NAMED_EXPORT_INFO *Info)
{
    PIMAGE_EXPORT_DIRECTORY Directory;
    WCHAR Path[MAX_PATH];
    PULONG Names, Functions;
    PUSHORT Ordinals;
    HMODULE Module;
    PUCHAR Base;
    ULONG Size, Index;
    BOOL Result = FALSE;

    ZeroMemory(Info, sizeof(*Info));
    if (!GetSystemDirectoryW(Path, ARRAYSIZE(Path)))
        return FALSE;
    if (FAILED(StringCchCatW(Path, ARRAYSIZE(Path), L"\\")) ||
        FAILED(StringCchCatW(Path, ARRAYSIZE(Path), ModuleName)))
    {
        return FALSE;
    }

    Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_IMAGE_RESOURCE | LOAD_LIBRARY_AS_DATAFILE);
    if (!Module)
        return FALSE;

    Base = (PUCHAR)((ULONG_PTR)Module & ~(ULONG_PTR)3);
    Directory = RtlImageDirectoryEntryToData(Base, TRUE, IMAGE_DIRECTORY_ENTRY_EXPORT, &Size);
    if (Directory)
    {
        Names = (PULONG)(Base + Directory->AddressOfNames);
        Functions = (PULONG)(Base + Directory->AddressOfFunctions);
        Ordinals = (PUSHORT)(Base + Directory->AddressOfNameOrdinals);
        for (Index = 0; Index < Directory->NumberOfNames; Index++)
        {
            ULONG Rva, ExportRva;

            if (strcmp((PCSTR)(Base + Names[Index]), ExportName) != 0)
                continue;

            Info->Present = TRUE;
            Rva = Functions[Ordinals[Index]];
            ExportRva = (ULONG)((PUCHAR)Directory - Base);
            if (Rva >= ExportRva && Rva - ExportRva < Size)
            {
                Info->Forwarder = TRUE;
                lstrcpynA(Info->ForwarderTarget, (PCSTR)(Base + Rva), ARRAYSIZE(Info->ForwarderTarget));
            }
            break;
        }
        Result = TRUE;
    }

    FreeLibrary(Module);
    return Result;
}

static
BOOL
GetOldImportPath(
    _Out_writes_(MAX_PATH) PWSTR Path)
{
    PWSTR Separator;
    DWORD Length;

    Length = GetModuleFileNameW(NULL, Path, MAX_PATH);
    if (!Length || Length >= MAX_PATH)
        return FALSE;
    Separator = wcsrchr(Path, L'\\');
    if (!Separator)
        return FALSE;
    Separator[1] = L'\0';
    return SUCCEEDED(StringCchCatW(Path, MAX_PATH, L"kernel32_vcioldimport.dll"));
}

START_TEST(VerifyConsoleIoHandle)
{
    NAMED_EXPORT_INFO Kernel32Export, KernelBaseExport;
    PFN_VERIFY_CONSOLE_IO_HANDLE Kernel32Fn = NULL, KernelBaseFn = NULL, OldImportFn = NULL;
    WCHAR TempPath[MAX_PATH], TempFile[MAX_PATH], OldImportPath[MAX_PATH];
    HANDLE Console = INVALID_HANDLE_VALUE, FileHandle = INVALID_HANDLE_VALUE;
    HMODULE Kernel32, KernelBase = NULL, OldImport;
    DWORD Error = 0xdeadbeef, OldImportError;
    BOOL ConsoleAllocated = FALSE, HaveFile;
    BOOL RunningOnLiberNT = is_reactos();
    BOOL Success;

    Kernel32 = GetModuleHandleW(L"kernel32.dll");
    ok(Kernel32 != NULL, "kernel32.dll is not loaded\n");
    if (!Kernel32)
        return;

    Kernel32Fn = (PFN_VERIFY_CONSOLE_IO_HANDLE)GetProcAddress(Kernel32, "VerifyConsoleIoHandle");
    ok(Kernel32Fn != NULL, "kernel32.dll does not export VerifyConsoleIoHandle\n");

    KernelBase = LoadLibraryW(L"kernelbase.dll");
    ok(KernelBase != NULL, "kernelbase.dll failed to load: %lu\n", GetLastError());
    if (KernelBase)
        KernelBaseFn = (PFN_VERIFY_CONSOLE_IO_HANDLE)GetProcAddress(KernelBase, "VerifyConsoleIoHandle");
    if (RunningOnLiberNT)
        ok(KernelBaseFn != NULL, "the kernelbase compatibility forwarder does not resolve\n");
    else
        ok(KernelBaseFn == NULL, "Windows kernelbase.dll exports VerifyConsoleIoHandle by name\n");
    if (RunningOnLiberNT && Kernel32Fn && KernelBaseFn)
        ok(KernelBaseFn == Kernel32Fn, "the kernelbase compatibility resolution does not land in kernel32\n");

    Success = GetNamedExportInfo(L"kernel32.dll", "VerifyConsoleIoHandle", &Kernel32Export);
    ok(Success, "cannot inspect the kernel32.dll export table: %lu\n", GetLastError());
    if (Success)
    {
        ok(Kernel32Export.Present, "the kernel32.dll export table lacks VerifyConsoleIoHandle\n");
        if (RunningOnLiberNT && Kernel32Export.Present)
            ok(!Kernel32Export.Forwarder, "kernel32.dll forwards VerifyConsoleIoHandle instead of implementing it\n");
    }

    Success = GetNamedExportInfo(L"kernelbase.dll", "VerifyConsoleIoHandle", &KernelBaseExport);
    ok(Success, "cannot inspect the kernelbase.dll export table: %lu\n", GetLastError());
    if (Success)
    {
        if (RunningOnLiberNT)
        {
            ok(KernelBaseExport.Present, "the kernelbase.dll compatibility export is absent\n");
            if (KernelBaseExport.Present)
            {
                ok(KernelBaseExport.Forwarder, "kernelbase.dll exports a local VerifyConsoleIoHandle implementation\n");
                if (KernelBaseExport.Forwarder)
                    ok_str(KernelBaseExport.ForwarderTarget, "kernel32.VerifyConsoleIoHandle");
            }
        }
        else
        {
            ok(!KernelBaseExport.Present, "Windows kernelbase.dll has VerifyConsoleIoHandle in its export table\n");
        }
    }

    Console = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                          OPEN_EXISTING, 0, NULL);
    if (Console == INVALID_HANDLE_VALUE && AllocConsole())
    {
        ConsoleAllocated = TRUE;
        Console = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                              OPEN_EXISTING, 0, NULL);
    }
    ok(Console != INVALID_HANDLE_VALUE, "opening a live console handle failed with %lu\n", GetLastError());

    HaveFile = GetTempPathW(ARRAYSIZE(TempPath), TempPath) != 0;
    if (HaveFile)
        HaveFile = GetTempFileNameW(TempPath, L"vci", 0, TempFile) != 0;
    ok(HaveFile, "cannot create a temporary file name: %lu\n", GetLastError());
    if (HaveFile)
    {
        FileHandle = CreateFileW(TempFile, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        ok(FileHandle != INVALID_HANDLE_VALUE, "cannot open a file handle: %lu\n", GetLastError());
    }

    if (Kernel32Fn)
    {
        SetLastError(Error);
        ok(!Kernel32Fn((HANDLE)(ULONG_PTR)0xdeadbee0),
           "kernel32 VerifyConsoleIoHandle accepted an invalid handle\n");
        ok_long(GetLastError(), Error);

        if (Console != INVALID_HANDLE_VALUE)
        {
            if (RunningOnLiberNT)
                ok(Kernel32Fn(Console), "kernel32 VerifyConsoleIoHandle rejected a live console handle\n");
            else
                ok(!Kernel32Fn(Console), "kernel32 VerifyConsoleIoHandle accepted a live console handle\n");
        }

        if (FileHandle != INVALID_HANDLE_VALUE)
        {
            SetLastError(Error);
            ok(!Kernel32Fn(FileHandle), "kernel32 VerifyConsoleIoHandle accepted a file handle\n");
            ok_long(GetLastError(), Error);
        }
    }

    if (KernelBaseFn)
    {
        if (Console != INVALID_HANDLE_VALUE)
            ok(KernelBaseFn(Console), "the kernelbase compatibility resolution rejected a live console handle\n");
        ok(!KernelBaseFn((HANDLE)(ULONG_PTR)0xdeadbee0),
           "the kernelbase compatibility resolution accepted an invalid handle\n");
    }

    Success = GetOldImportPath(OldImportPath);
    ok(Success, "cannot construct the old-import caller path\n");
    if (Success)
    {
        OldImport = LoadLibraryW(OldImportPath);
        OldImportError = GetLastError();
        if (RunningOnLiberNT)
        {
            ok(OldImport != NULL, "the old-import caller failed to load: %lu\n", OldImportError);
            if (OldImport)
            {
                OldImportFn = (PFN_VERIFY_CONSOLE_IO_HANDLE)GetProcAddress(OldImport, "VerifyConsoleIoHandleOldImport");
                ok(OldImportFn != NULL, "the old-import caller lacks its call thunk\n");
                if (OldImportFn)
                {
                    if (Console != INVALID_HANDLE_VALUE)
                        ok(OldImportFn(Console), "the old-import caller rejected a live console handle\n");
                    ok(!OldImportFn((HANDLE)(ULONG_PTR)0xdeadbee0),
                       "the old-import caller accepted an invalid handle\n");
                }
                FreeLibrary(OldImport);
            }
        }
        else
        {
            ok(OldImport == NULL, "the old-import caller loads on Windows\n");
            ok_long(OldImportError, ERROR_PROC_NOT_FOUND);
        }
    }

    if (FileHandle != INVALID_HANDLE_VALUE)
        CloseHandle(FileHandle);
    if (HaveFile)
        DeleteFileW(TempFile);
    if (Console != INVALID_HANDLE_VALUE)
        CloseHandle(Console);
    if (ConsoleAllocated)
        FreeConsole();
    if (KernelBase)
        FreeLibrary(KernelBase);
}
