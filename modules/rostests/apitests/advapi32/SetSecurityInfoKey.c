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

static void TestKeptEntries(BOOL ByHandle)
{
#define MIXED L"D:(A;CI;KR;;;WD)(A;OICIID;KA;;;WD)(A;CIID;KA;;;SY)"
#define OWN L"D:PAI(A;CI;KR;;;WD)(A;OICI;KA;;;WD)(A;CI;KA;;;SY)"
#define BELOW L"D:AI(A;CIID;KR;;;WD)(A;OICIID;KA;;;WD)(A;CIID;KA;;;SY)"
    static const struct
    {
        PCSTR Name;
        SECURITY_INFORMATION Before;
        SECURITY_INFORMATION Protection;
        PCWSTR Key;
        PCWSTR Child;
    } Tests[] =
    {
        { "protect", UP, PROT, OWN, BELOW },
        { "stay protected", PROT, 0, OWN, BELOW },
        { "unprotect", PROT, UP, L"D:AI(A;CI;KR;;;WD)(A;CIID;KA;;;WD)(A;CIID;KR;;;AU)",
          L"D:AI(A;CIID;KR;;;WD)(A;CIID;KA;;;WD)(A;CIID;KR;;;AU)" },
        { "stay unprotected", UP, 0, L"D:AI(A;CI;KR;;;WD)(A;CIID;KA;;;WD)(A;CIID;KR;;;AU)",
          L"D:AI(A;CIID;KR;;;WD)(A;CIID;KA;;;WD)(A;CIID;KR;;;AU)" },
    };
    PCWSTR Text;
    DWORD Error;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%s %s", ByHandle ? "handle" : "name", Tests[i].Name);
        Error = Set(KEY, Tests[i].Before, L"D:(A;CI;KA;;;WD)", FALSE);
        ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
        Error = Set(KEY, Tests[i].Protection, MIXED, ByHandle);
        ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
        Text = DaclOf(KEY);
        ok(!wcscmp(Text, Tests[i].Key), "key %s\n", wine_dbgstr_w(Text));
        Text = DaclOf(CHILD);
        ok(!wcscmp(Text, Tests[i].Child), "child %s\n", wine_dbgstr_w(Text));
        winetest_pop_context();
    }
}

static void TestMalformedSid(void)
{
    static const struct
    {
        PCSTR Name;
        UCHAR Revision;
        UCHAR Count;
        DWORD Expected;
    } Tests[] =
    {
        { "revision 0", 0, 1, ERROR_INVALID_PARAMETER },
        { "revision 2", 2, 1, ERROR_INVALID_PARAMETER },
        { "count past the entry", SID_REVISION, 15, ERROR_BAD_INHERITANCE_ACL },
        { "count past the limit", SID_REVISION, 16, ERROR_BAD_INHERITANCE_ACL },
    };
    struct
    {
        ACL Acl;
        ACCESS_ALLOWED_ACE Ace;
        ULONG Tail[2];
    } List;
    SID *Sid = (SID *)&List.Ace.SidStart;
    PCWSTR Text;
    DWORD Error;
    HKEY Key;
    ULONG i;

    Error = RegOpenKeyExW(HKEY_CURRENT_USER, KEY, 0, KEY_READ | WRITE_DAC, &Key);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Error = Set(KEY, PROT, L"D:(A;CI;KA;;;WD)", FALSE);
        ok(Error == ERROR_SUCCESS, "%s: error %lu\n", Tests[i].Name, Error);
        ZeroMemory(&List, sizeof(List));
        List.Acl.AclRevision = ACL_REVISION;
        List.Acl.AclSize = sizeof(List);
        List.Acl.AceCount = 1;
        List.Ace.Header.AceSize = sizeof(List) - sizeof(ACL);
        List.Ace.Mask = KEY_ALL_ACCESS;
        Sid->Revision = Tests[i].Revision;
        Sid->SubAuthorityCount = Tests[i].Count;
        Error = SetSecurityInfo(Key, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION | PROT, NULL, NULL, &List.Acl, NULL);
        ok(Error == Tests[i].Expected, "%s: error %lu, expected %lu\n", Tests[i].Name, Error, Tests[i].Expected);
        Text = DaclOf(KEY);
        ok(!wcscmp(Text, L"D:PAI(A;CI;KA;;;WD)"), "%s: key %s\n", Tests[i].Name, wine_dbgstr_w(Text));
    }
    RegCloseKey(Key);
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
    TestKeptEntries(FALSE);
    TestKeptEntries(TRUE);
    TestMalformedSid();

    ok(RegDeleteKeyW(HKEY_CURRENT_USER, CHILD) == ERROR_SUCCESS, "the child stays\n");
    ok(RegDeleteKeyW(HKEY_CURRENT_USER, KEY) == ERROR_SUCCESS, "the key stays\n");
    ok(RegDeleteKeyW(HKEY_CURRENT_USER, PARENT) == ERROR_SUCCESS, "the parent stays\n");
}
