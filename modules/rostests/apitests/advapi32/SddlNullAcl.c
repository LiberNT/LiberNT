/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for access lists that are missing, empty or NULL in SDDL strings
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "precomp.h"
#include <sddl.h>

static void TestParse(void)
{
    static const struct
    {
        PCWSTR Sddl;
        BOOL Valid;
        BOOL Present;
        BOOL Null;
        SECURITY_DESCRIPTOR_CONTROL Control;
        PCWSTR Back;
    } Tests[] =
    {
        { L"O:BA", TRUE, FALSE, TRUE, 0, L"" },
        { L"D:", TRUE, TRUE, FALSE, SE_DACL_PRESENT, L"D:" },
        { L"D:P", TRUE, TRUE, FALSE, SE_DACL_PRESENT | SE_DACL_PROTECTED, L"D:P" },
        { L"D:NO_ACCESS_CONTROL", TRUE, TRUE, TRUE, SE_DACL_PRESENT, L"D:NO_ACCESS_CONTROL" },
        { L"O:BAG:BAD:NO_ACCESS_CONTROL", TRUE, TRUE, TRUE, SE_DACL_PRESENT, L"D:NO_ACCESS_CONTROL" },
        { L"D:PNO_ACCESS_CONTROL", TRUE, TRUE, TRUE, SE_DACL_PRESENT | SE_DACL_PROTECTED, L"D:PNO_ACCESS_CONTROL" },
        { L"D:PAINO_ACCESS_CONTROL", TRUE, TRUE, TRUE, SE_DACL_PRESENT | SE_DACL_PROTECTED | SE_DACL_AUTO_INHERITED,
          L"D:PAINO_ACCESS_CONTROL" },
        { L"D:NO_ACCESS_CONTROLP", FALSE },
        { L"D:NO_ACCESS_CONTROL(A;;GA;;;WD)", FALSE },
        { L"D:NO_ACCESS", FALSE },
        { L"D:X", FALSE },
    };
    PSECURITY_DESCRIPTOR Descriptor;
    SECURITY_DESCRIPTOR_CONTROL Control;
    BOOL Result, Present, Defaulted;
    ULONG i, Size;
    DWORD Revision;
    PWSTR Back;
    PACL Acl;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%s", wine_dbgstr_w(Tests[i].Sddl));
        Descriptor = NULL;
        SetLastError(0xdeadbeef);
        Result = ConvertStringSecurityDescriptorToSecurityDescriptorW(Tests[i].Sddl, SDDL_REVISION_1, &Descriptor, &Size);
        ok(Result == Tests[i].Valid, "result %d, error %lu\n", Result, GetLastError());
        if (Result && Tests[i].Valid)
        {
            Acl = (PACL)0xdeadbeef;
            ok(GetSecurityDescriptorDacl(Descriptor, &Present, &Acl, &Defaulted), "error %lu\n", GetLastError());
            ok(Present == Tests[i].Present, "present %d\n", Present);
            if (Present)
            {
                ok((Acl == NULL) == Tests[i].Null, "list %p\n", Acl);
                ok(Acl == NULL || Acl->AceCount == 0, "%u entries\n", Acl != NULL ? Acl->AceCount : 0);
            }
            ok(GetSecurityDescriptorControl(Descriptor, &Control, &Revision), "error %lu\n", GetLastError());
            ok(Control == (Tests[i].Control | SE_SELF_RELATIVE), "control %x\n", Control);
            ok(Size == GetSecurityDescriptorLength(Descriptor), "size %lu, length %lu\n", Size,
               GetSecurityDescriptorLength(Descriptor));
            Back = NULL;
            ok(ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION,
                                                                    &Back, NULL), "error %lu\n", GetLastError());
            ok(Back != NULL && !wcscmp(Back, Tests[i].Back), "string %s\n", wine_dbgstr_w(Back));
            LocalFree(Back);
        }
        else if (!Result)
        {
            ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
        }
        LocalFree(Descriptor);
        winetest_pop_context();
    }
}

static void TestSacl(void)
{
    static const PCWSTR Tests[] = { L"S:", L"S:P", L"S:PNO_ACCESS_CONTROL", L"S:NO_ACCESS_CONTROL" };
    PSECURITY_DESCRIPTOR Descriptor;
    BOOL Result, Present, Defaulted;
    PWSTR Back;
    PACL Acl;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%s", wine_dbgstr_w(Tests[i]));
        Descriptor = NULL;
        Result = ConvertStringSecurityDescriptorToSecurityDescriptorW(Tests[i], SDDL_REVISION_1, &Descriptor, NULL);
        ok(Result && Descriptor != NULL, "result %d, error %lu\n", Result, GetLastError());
        if (!Result || Descriptor == NULL)
        {
            winetest_pop_context();
            continue;
        }
        ok(GetSecurityDescriptorSacl(Descriptor, &Present, &Acl, &Defaulted), "error %lu\n", GetLastError());
        ok(Present, "not present\n");
        ok((Acl == NULL) == (wcsstr(Tests[i], L"NO_") != NULL), "list %p\n", Acl);
        Back = NULL;
        ok(ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor, SDDL_REVISION_1, SACL_SECURITY_INFORMATION,
                                                                &Back, NULL), "error %lu\n", GetLastError());
        ok(Back != NULL && !wcscmp(Back, Tests[i]), "string %s\n", wine_dbgstr_w(Back));
        LocalFree(Back);
        LocalFree(Descriptor);
        winetest_pop_context();
    }
}

START_TEST(SddlNullAcl)
{
    TestParse();
    TestSacl();
}
