/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a failed file store open keeps no handle to the file
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <wincrypt.h>

START_TEST(FileStoreOpen)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    HCERTSTORE Store;
    HANDLE File;
    DWORD Written;

    ok(GetTempPathW(ARRAYSIZE(Directory), Directory) != 0, "GetTempPathW failed: %lu\n", GetLastError());
    ok(GetTempFileNameW(Directory, L"cfs", 0, Path) != 0, "GetTempFileNameW failed: %lu\n", GetLastError());
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    ok(WriteFile(File, "ordinary text", 13, &Written, NULL) && Written == 13, "WriteFile failed: %lu\n", GetLastError());
    ok(SetFilePointer(File, 0, NULL, FILE_BEGIN) == 0, "SetFilePointer failed: %lu\n", GetLastError());
    Store = CertOpenStore(CERT_STORE_PROV_FILE, 0, 0, 0, File);
    ok(Store == NULL, "a text file opened as store %p\n", Store);
    if (Store)
        CertCloseStore(Store, 0);
    CloseHandle(File);

    ok(DeleteFileW(Path), "the file is still open: %lu\n", GetLastError());
}
