/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for RtlQueryPackageClaims in a process without a package
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef NTSTATUS (NTAPI *PRTL_QUERY_PACKAGE_CLAIMS)(HANDLE, PWSTR, PSIZE_T, PWSTR, PSIZE_T, LPGUID, PVOID, PULONG64);

START_TEST(RtlQueryPackageClaims)
{
    PRTL_QUERY_PACKAGE_CLAIMS Routine;
    WCHAR FullName[64], AppId[64];
    SIZE_T FullNameSize, AppIdSize;
    UCHAR Claim[16];
    ULONG64 Attributes;
    GUID DynamicId;
    HANDLE Token;
    NTSTATUS Status;

    Routine = (PRTL_QUERY_PACKAGE_CLAIMS)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlQueryPackageClaims");
    ok(Routine != NULL, "ntdll does not export RtlQueryPackageClaims\n");
    if (Routine == NULL)
        return;

    memset(Claim, 0xCC, sizeof(Claim));
    Attributes = 0xCCCCCCCCCCCCCCCCULL;
    Status = Routine(GetCurrentProcessToken(), NULL, NULL, NULL, NULL, NULL, Claim, &Attributes);
    ok_ntstatus(Status, STATUS_NOT_FOUND);
    ok_hex(Claim[0], 0xCC);
    ok(Attributes == 0, "Attributes is %I64x\n", Attributes);

    memset(FullName, 0xCC, sizeof(FullName));
    memset(AppId, 0xCC, sizeof(AppId));
    memset(&DynamicId, 0xCC, sizeof(DynamicId));
    FullNameSize = sizeof(FullName);
    AppIdSize = sizeof(AppId);
    Status = Routine(GetCurrentProcessToken(), FullName, &FullNameSize, AppId, &AppIdSize, &DynamicId, NULL, NULL);
    ok_ntstatus(Status, STATUS_NOT_FOUND);
    ok_size_t(FullNameSize, sizeof(FullName));
    ok_size_t(AppIdSize, sizeof(AppId));
    ok_hex(FullName[0], 0xCCCC);
    ok_hex(AppId[0], 0xCCCC);
    ok_hex(DynamicId.Data1, 0xCCCCCCCC);

    Status = Routine(GetCurrentProcessToken(), NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    ok_ntstatus(Status, STATUS_NOT_FOUND);

    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token), "OpenProcessToken failed with %lu\n", GetLastError());
    Status = Routine(Token, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    ok_ntstatus(Status, STATUS_NOT_FOUND);
    CloseHandle(Token);

    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE, &Token), "OpenProcessToken failed with %lu\n", GetLastError());
    Attributes = 0xCCCCCCCCCCCCCCCCULL;
    Status = Routine(Token, NULL, NULL, NULL, NULL, NULL, NULL, &Attributes);
    ok_ntstatus(Status, STATUS_ACCESS_DENIED);
    ok(Attributes == 0, "Attributes is %I64x\n", Attributes);
    CloseHandle(Token);

    Attributes = 0xCCCCCCCCCCCCCCCCULL;
    Status = Routine(NULL, NULL, NULL, NULL, NULL, NULL, NULL, &Attributes);
    ok_ntstatus(Status, STATUS_INVALID_HANDLE);
    ok(Attributes == 0, "Attributes is %I64x\n", Attributes);

    Status = Routine(GetCurrentProcess(), NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    ok_ntstatus(Status, STATUS_OBJECT_TYPE_MISMATCH);
}
