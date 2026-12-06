/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test IsValidRelativeSecurityDescriptor
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <sddl.h>

typedef BOOL (WINAPI *PFN_IS_VALID_RELATIVE_SD)(PSECURITY_DESCRIPTOR, ULONG, SECURITY_INFORMATION);

START_TEST(IsValidRelativeSecurityDescriptor)
{
    PFN_IS_VALID_RELATIVE_SD pIsValid;
    PSECURITY_DESCRIPTOR Relative = NULL, NoGroup = NULL;
    SECURITY_DESCRIPTOR Absolute;
    ULONG Size = 0, NoGroupSize = 0;
    BYTE Garbage[64];
    BOOL Ret;

    pIsValid = (PFN_IS_VALID_RELATIVE_SD)GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "IsValidRelativeSecurityDescriptor");
    ok(pIsValid != NULL, "kernelbase does not export IsValidRelativeSecurityDescriptor\n");
    if (!pIsValid)
        return;

    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:BAG:SYD:(A;;GA;;;WD)", SDDL_REVISION_1, &Relative, &Size),
       "building the descriptor failed\n");
    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:BAD:(A;;GA;;;WD)", SDDL_REVISION_1, &NoGroup, &NoGroupSize),
       "building the descriptor without a group failed\n");
    if (!Relative || !NoGroup)
        return;

    ok(pIsValid(Relative, Size, 0), "valid descriptor, nothing required: %lu\n", GetLastError());
    ok(pIsValid(Relative, Size, OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION),
       "valid descriptor, owner group and DACL required: %lu\n", GetLastError());
    ok(pIsValid(Relative, Size + 16, OWNER_SECURITY_INFORMATION), "longer buffer: %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Ret = pIsValid(Relative, Size, SACL_SECURITY_INFORMATION);
    ok(Ret, "a missing SACL that was required failed the descriptor: %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Ret = pIsValid(NoGroup, NoGroupSize, GROUP_SECURITY_INFORMATION);
    ok(!Ret && GetLastError() == ERROR_INVALID_SECURITY_DESCR, "missing group: %d, %lu\n", Ret, GetLastError());
    ok(pIsValid(NoGroup, NoGroupSize, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION), "no group, not required: %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Ret = pIsValid(Relative, Size - 1, 0);
    ok(!Ret && GetLastError() == ERROR_INVALID_SECURITY_DESCR, "one byte short: %d, %lu\n", Ret, GetLastError());
    SetLastError(0xdeadbeef);
    Ret = pIsValid(Relative, 0, 0);
    ok(!Ret && GetLastError() == ERROR_INVALID_SECURITY_DESCR, "zero length: %d, %lu\n", Ret, GetLastError());

    InitializeSecurityDescriptor(&Absolute, SECURITY_DESCRIPTOR_REVISION);
    SetLastError(0xdeadbeef);
    Ret = pIsValid(&Absolute, sizeof(Absolute), 0);
    ok(!Ret && GetLastError() == ERROR_INVALID_SECURITY_DESCR, "absolute descriptor: %d, %lu\n", Ret, GetLastError());

    memset(Garbage, 0x5a, sizeof(Garbage));
    SetLastError(0xdeadbeef);
    Ret = pIsValid(Garbage, sizeof(Garbage), 0);
    ok(!Ret && GetLastError() == ERROR_INVALID_SECURITY_DESCR, "garbage: %d, %lu\n", Ret, GetLastError());

    LocalFree(Relative);
    LocalFree(NoGroup);
}
