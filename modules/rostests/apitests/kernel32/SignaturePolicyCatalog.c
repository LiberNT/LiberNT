/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a Microsoft-only signing policy admits an image that a Microsoft-signed catalog lists
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <wincrypt.h>
#include <mscat.h>

static const GUID DriverActionVerify = { 0xf750e6c3, 0x38ee, 0x11d1, { 0x85, 0xe5, 0x00, 0xc0, 0x4f, 0xc2, 0x95, 0xee } };

static void
LoadUnderPolicy(const char *Image)
{
    PROCESS_MITIGATION_BINARY_SIGNATURE_POLICY Policy = {0};
    HMODULE Module;

    Policy.MicrosoftSignedOnly = 1;
    if (!SetProcessMitigationPolicy(ProcessSignaturePolicy, &Policy, sizeof(Policy)))
        ExitProcess(GetLastError());
    Module = LoadLibraryExA(Image, NULL, DONT_RESOLVE_DLL_REFERENCES);
    ExitProcess(Module ? ERROR_SUCCESS : GetLastError());
}

static DWORD
RunLoadChild(const WCHAR *Image)
{
    WCHAR Application[MAX_PATH], Command[3 * MAX_PATH];
    STARTUPINFOW Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Process;
    DWORD Code = 0xffffffff;

    GetModuleFileNameW(NULL, Application, ARRAYSIZE(Application));
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" SignaturePolicyCatalog load \"%s\"", Application, Image);
    if (!CreateProcessW(Application, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcess: %lu\n", GetLastError());
        return Code;
    }
    ok(WaitForSingleObject(Process.hProcess, 60000) == WAIT_OBJECT_0, "The child did not exit\n");
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Code;
}

static BOOL
CorruptHeader(const WCHAR *Path)
{
    IMAGE_DOS_HEADER Dos;
    DWORD Read, Written;
    LONG Offset = sizeof(Dos) + 14;
    BYTE Byte;
    BOOL Ret = FALSE;
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    if (ReadFile(File, &Dos, sizeof(Dos), &Read, NULL) && Read == sizeof(Dos) && Dos.e_lfanew > Offset &&
        SetFilePointer(File, Offset, NULL, FILE_BEGIN) == (DWORD)Offset &&
        ReadFile(File, &Byte, 1, &Read, NULL) && Read == 1)
    {
        Byte ^= 0xff;
        Ret = SetFilePointer(File, Offset, NULL, FILE_BEGIN) == (DWORD)Offset &&
              WriteFile(File, &Byte, 1, &Written, NULL) && Written == 1;
    }
    CloseHandle(File);
    return Ret;
}

static BOOL
AddCatalog(const WCHAR *Catalog, HCATADMIN *Admin)
{
    HCATINFO Info;

    if (!CryptCATAdminAcquireContext(Admin, &DriverActionVerify, 0))
    {
        ok(0, "CryptCATAdminAcquireContext: %lu\n", GetLastError());
        return FALSE;
    }
    Info = CryptCATAdminAddCatalog(*Admin, (PWSTR)Catalog, (PWSTR)L"lntpolicycatalog.cat", 0);
    ok(Info != NULL, "CryptCATAdminAddCatalog: %lu\n", GetLastError());
    if (Info)
        CryptCATAdminReleaseCatalogContext(*Admin, Info, 0);
    return Info != NULL;
}

START_TEST(SignaturePolicyCatalog)
{
    WCHAR Image[MAX_PATH], Catalog[MAX_PATH], Temp[MAX_PATH], Copy[MAX_PATH] = L"", Modified[MAX_PATH] = L"";
    HCATADMIN Admin = NULL;
    BOOL Added;
    char **argv;
    int argc = winetest_get_mainargs(&argv);
    DWORD Code;

    if (argc >= 4 && !strcmp(argv[2], "load"))
    {
        LoadUnderPolicy(argv[3]);
        return;
    }
    if (argc < 4)
    {
        skip("No catalog-signed image and catalog were given\n");
        return;
    }

    MultiByteToWideChar(CP_ACP, 0, argv[2], -1, Image, ARRAYSIZE(Image));
    MultiByteToWideChar(CP_ACP, 0, argv[3], -1, Catalog, ARRAYSIZE(Catalog));
    Added = AddCatalog(Catalog, &Admin);

    GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!GetTempFileNameW(Temp, L"spc", 0, Copy) || !CopyFileW(Image, Copy, FALSE) ||
        !GetTempFileNameW(Temp, L"spd", 0, Modified) || !CopyFileW(Image, Modified, FALSE))
    {
        ok(0, "Copy %s: %lu\n", wine_dbgstr_w(Image), GetLastError());
    }
    else
    {
        ok(CorruptHeader(Modified), "The copy was not modified: %lu\n", GetLastError());

        Code = RunLoadChild(Copy);
        ok(Code == ERROR_SUCCESS, "The catalog-signed image failed with %lu\n", Code);

        Code = RunLoadChild(Modified);
        ok(Code == ERROR_INVALID_IMAGE_HASH, "The modified image loaded with %lu\n", Code);
    }

    DeleteFileW(Copy);
    DeleteFileW(Modified);
    if (Added)
        ok(CryptCATAdminRemoveCatalog(Admin, L"lntpolicycatalog.cat", 0), "CryptCATAdminRemoveCatalog: %lu\n", GetLastError());
    if (Admin)
        CryptCATAdminReleaseContext(Admin, 0);
}
