/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for what a registry key inherits when its access list is set
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "precomp.h"
#include <aclapi.h>
#include <sddl.h>

#define PARENT L"Software\\LiberNTSetSecurityInfoKey"
#define KEY    PARENT L"\\Key"
#define CHILD  KEY L"\\Child"

static PCWSTR DaclOf(PCWSTR Path)
{
    static WCHAR Text[2][600];
    static ULONG Next;
    PWSTR Buffer = Text[Next++ % ARRAYSIZE(Text)], Sddl;
    PSECURITY_DESCRIPTOR Descriptor;
    WCHAR Name[200];

    Buffer[0] = 0;
    StringCchPrintfW(Name, ARRAYSIZE(Name), L"CURRENT_USER\\%s", Path);
    if (GetNamedSecurityInfoW(Name, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION, NULL, NULL, NULL, NULL,
                              &Descriptor) != ERROR_SUCCESS)
        return Buffer;
    if (ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &Sddl,
                                                             NULL))
    {
        StringCchCopyW(Buffer, 600, Sddl);
        LocalFree(Sddl);
    }
    LocalFree(Descriptor);
    return Buffer;
}

static DWORD Set(PCWSTR Path, SECURITY_INFORMATION Protection, PCWSTR Sddl, BOOL ByHandle)
{
    PSECURITY_DESCRIPTOR Descriptor;
    BOOL Present, Defaulted;
    WCHAR Name[200];
    DWORD Error;
    HKEY Key;
    PACL Acl;

    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(Sddl, SDDL_REVISION_1, &Descriptor, NULL), "error %lu\n",
       GetLastError());
    ok(GetSecurityDescriptorDacl(Descriptor, &Present, &Acl, &Defaulted), "error %lu\n", GetLastError());
    if (ByHandle)
    {
        Error = RegOpenKeyExW(HKEY_CURRENT_USER, Path, 0, KEY_READ | WRITE_DAC, &Key);
        ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
        Error = SetSecurityInfo(Key, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION | Protection, NULL, NULL, Acl, NULL);
        RegCloseKey(Key);
    }
    else
    {
        StringCchPrintfW(Name, ARRAYSIZE(Name), L"CURRENT_USER\\%s", Path);
        Error = SetNamedSecurityInfoW(Name, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION | Protection, NULL, NULL, Acl, NULL);
    }
    LocalFree(Descriptor);
    return Error;
}

#define UP   UNPROTECTED_DACL_SECURITY_INFORMATION
#define PROT PROTECTED_DACL_SECURITY_INFORMATION

static void TestInherit(BOOL ByHandle)
{
    static const struct
    {
        SECURITY_INFORMATION Protection;
        PCWSTR Sddl;
        PCWSTR Key;
        PCWSTR Child;
    } Tests[] =
    {
        /* the entries of the key above are added */
        { UP, L"D:(A;;KR;;;BG)", L"D:AI(A;;KR;;;BG)(A;CIID;KA;;;WD)(A;CIID;KR;;;AU)", L"D:AI(A;CIID;KA;;;WD)(A;CIID;KR;;;AU)" },
        { 0, L"D:(A;CI;KR;;;BU)", L"D:AI(A;CI;KR;;;BU)(A;CIID;KA;;;WD)(A;CIID;KR;;;AU)",
          L"D:AI(A;CIID;KR;;;BU)(A;CIID;KA;;;WD)(A;CIID;KR;;;AU)" },
        /* the inherited entries of the caller do not count */
        { UP, L"D:AI(A;;KR;;;BG)(A;CIID;KR;;;BU)", L"D:AI(A;;KR;;;BG)(A;CIID;KA;;;WD)(A;CIID;KR;;;AU)",
          L"D:AI(A;CIID;KA;;;WD)(A;CIID;KR;;;AU)" },
        { UP, L"D:", L"D:AI(A;CIID;KA;;;WD)(A;CIID;KR;;;AU)", L"D:AI(A;CIID;KA;;;WD)(A;CIID;KR;;;AU)" },
        /* a protected list stays as it is */
        { PROT, L"D:(A;CI;KA;;;WD)", L"D:PAI(A;CI;KA;;;WD)", L"D:AI(A;CIID;KA;;;WD)" },
        { 0, L"D:(A;CI;KA;;;WD)(A;;KR;;;BG)", L"D:PAI(A;CI;KA;;;WD)(A;;KR;;;BG)", L"D:AI(A;CIID;KA;;;WD)" },
        { UP, L"D:(A;;KR;;;BG)", L"D:AI(A;;KR;;;BG)(A;CIID;KA;;;WD)(A;CIID;KR;;;AU)", L"D:AI(A;CIID;KA;;;WD)(A;CIID;KR;;;AU)" },
    };
    DWORD Error;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%s %lu", ByHandle ? "handle" : "name", i);
        Error = Set(KEY, Tests[i].Protection, Tests[i].Sddl, ByHandle);
        ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
        ok(!wcscmp(DaclOf(KEY), Tests[i].Key), "key %s, expected %s\n", wine_dbgstr_w(DaclOf(KEY)), wine_dbgstr_w(Tests[i].Key));
        ok(!wcscmp(DaclOf(CHILD), Tests[i].Child), "child %s, expected %s\n", wine_dbgstr_w(DaclOf(CHILD)),
           wine_dbgstr_w(Tests[i].Child));
        winetest_pop_context();
    }
}

START_TEST(SetSecurityInfoKey)
{
    static const PCWSTR Keys[] = { KEY, CHILD };
    DWORD Error;
    HKEY Key;
    ULONG i;

    /* a run that failed may have left keys that nobody can change */
    Set(PARENT, PROT, L"D:(A;CI;KA;;;WD)", FALSE);
    for (i = 0; i < ARRAYSIZE(Keys); i++)
        Set(Keys[i], UP, L"D:", FALSE);
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, CHILD, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    RegCloseKey(Key);
    Error = Set(PARENT, PROT, L"D:(A;CI;KA;;;WD)(A;CI;KR;;;AU)", FALSE);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);

    TestInherit(FALSE);
    TestInherit(TRUE);

    ok(RegDeleteKeyW(HKEY_CURRENT_USER, CHILD) == ERROR_SUCCESS, "the child stays\n");
    ok(RegDeleteKeyW(HKEY_CURRENT_USER, KEY) == ERROR_SUCCESS, "the key stays\n");
    ok(RegDeleteKeyW(HKEY_CURRENT_USER, PARENT) == ERROR_SUCCESS, "the parent stays\n");
}
