/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the permissions of a key in the registry editor
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <apitest.h>
#include <winreg.h>
#include <aclapi.h>
#include <sddl.h>

#include <objbase.h>
#include <prsht.h>
#include <aclui.h>
#include <strsafe.h>

typedef BOOL (WINAPI *EDIT_SECURITY)(HWND Owner, ISecurityInformation *Info);
void UseEditSecurity(EDIT_SECURITY Function);
BOOL RegKeyEditPermissions(HWND hWndOwner, HKEY hKey, LPCWSTR lpMachine, LPCWSTR lpKeyName);

HINSTANCE hInst;

#define KEY_PATH L"Software\\LiberNTRegeditSecurity"

static PCWSTR NewSddl;
static HRESULT SaveResult;
static BOOL DeleteFirst;
static WCHAR Name[100];
static SI_ACCESS Rights[20];
static ULONG RightCount;
static WCHAR Before[600];

static PCWSTR DaclOf(PCWSTR Path)
{
    static WCHAR Text[600];
    PSECURITY_DESCRIPTOR Descriptor;
    PWSTR Sddl;

    Text[0] = 0;
    if (GetNamedSecurityInfoW((PWSTR)Path, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION, NULL, NULL, NULL, NULL,
                              &Descriptor) != ERROR_SUCCESS)
        return Text;
    if (ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &Sddl,
                                                             NULL))
    {
        StringCchCopyW(Text, ARRAYSIZE(Text), Sddl);
        LocalFree(Sddl);
    }
    LocalFree(Descriptor);
    return Text;
}

/* what the security page does with the object */
static BOOL WINAPI FakeEditSecurity(HWND Owner, ISecurityInformation *Info)
{
    const ISecurityInformationVtbl *Table = Info->lpVtbl;
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    SI_OBJECT_INFO Object;
    PSI_ACCESS Access;
    ULONG Default;
    PWSTR Sddl;
    BOOL Made;
    HRESULT hr;

    hr = Table->GetObjectInformation(Info, &Object);
    ok(hr == S_OK, "GetObjectInformation 0x%lx\n", hr);
    if (hr != S_OK)
        return FALSE;
    StringCchCopyW(Name, ARRAYSIZE(Name), Object.pszObjectName != NULL ? Object.pszObjectName : L"(null)");

    hr = Table->GetAccessRights(Info, &GUID_NULL, 0, &Access, &RightCount, &Default);
    ok(hr == S_OK, "GetAccessRights 0x%lx\n", hr);
    if (hr != S_OK)
        return FALSE;
    CopyMemory(Rights, Access, min(RightCount, ARRAYSIZE(Rights)) * sizeof(*Access));

    Before[0] = 0;
    hr = Table->GetSecurity(Info, DACL_SECURITY_INFORMATION, &Descriptor, FALSE);
    ok(hr == S_OK, "GetSecurity 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        if (ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION,
                                                                 &Sddl, NULL))
        {
            StringCchCopyW(Before, ARRAYSIZE(Before), Sddl);
            LocalFree(Sddl);
        }
        LocalFree(Descriptor);
    }
    if (NewSddl == NULL)
        return FALSE;
    Made = ConvertStringSecurityDescriptorToSecurityDescriptorW(NewSddl, SDDL_REVISION_1, &Descriptor, NULL);
    ok(Made, "error %lu\n", GetLastError());
    if (!Made)
        return FALSE;
    if (DeleteFirst)
        ok(RegDeleteKeyW(HKEY_CURRENT_USER, KEY_PATH L"\\Child") == ERROR_SUCCESS, "not deleted\n");
    SaveResult = Table->SetSecurity(Info, DACL_SECURITY_INFORMATION, Descriptor);
    LocalFree(Descriptor);
    return TRUE;
}

static void TestSave(void)
{
    static const WCHAR Parent[] = L"CURRENT_USER\\" KEY_PATH, Child[] = L"CURRENT_USER\\" KEY_PATH L"\\Child";
    BOOL Result;

    /* nothing is saved: nothing changed */
    NewSddl = NULL;
    Result = RegKeyEditPermissions(NULL, HKEY_CURRENT_USER, NULL, KEY_PATH);
    ok(Result == FALSE, "result %d\n", Result);
    ok(!wcscmp(Before, DaclOf(Parent)), "the page got %s, the key has %s\n", wine_dbgstr_w(Before),
       wine_dbgstr_w(DaclOf(Parent)));
    ok(!wcscmp(Name, L"LiberNTRegeditSecurity"), "name %s\n", wine_dbgstr_w(Name));

    /* a protected list, which the keys below get too */
    NewSddl = L"D:P(A;CI;KA;;;WD)(A;CI;KR;;;BG)";
    Result = RegKeyEditPermissions(NULL, HKEY_CURRENT_USER, NULL, KEY_PATH);
    ok(Result == TRUE, "result %d\n", Result);
    ok(SaveResult == S_OK, "SetSecurity 0x%lx\n", SaveResult);
    ok(wcsstr(DaclOf(Parent), L"D:P") != NULL, "the key has %s\n", wine_dbgstr_w(DaclOf(Parent)));
    ok(wcsstr(DaclOf(Parent), L"(A;CI;KA;;;WD)(A;CI;KR;;;BG)") != NULL, "the key has %s\n", wine_dbgstr_w(DaclOf(Parent)));
    ok(wcsstr(DaclOf(Child), L"(A;CIID;KA;;;WD)(A;CIID;KR;;;BG)") != NULL, "the key below has %s\n",
       wine_dbgstr_w(DaclOf(Child)));

    /* and one that gets the entries of the key above again */
    NewSddl = L"D:(A;;KR;;;BG)";
    Result = RegKeyEditPermissions(NULL, HKEY_CURRENT_USER, NULL, KEY_PATH);
    ok(Result == TRUE, "result %d\n", Result);
    ok(SaveResult == S_OK, "SetSecurity 0x%lx\n", SaveResult);
    ok(wcsstr(DaclOf(Parent), L"D:P") == NULL, "the key has %s\n", wine_dbgstr_w(DaclOf(Parent)));
    ok(wcsstr(DaclOf(Parent), L"(A;;KR;;;BG)") != NULL, "the key has %s\n", wine_dbgstr_w(DaclOf(Parent)));
    ok(wcsstr(DaclOf(Parent), L"ID;") != NULL, "the key has %s\n", wine_dbgstr_w(DaclOf(Parent)));
    ok(wcsstr(DaclOf(Child), L";;;BG)") == NULL, "the key below has %s\n", wine_dbgstr_w(DaclOf(Child)));
}

static void TestSaveFails(void)
{
    BOOL Result;

    /* the key goes away while the page is open */
    NewSddl = L"D:(A;;KR;;;BG)";
    DeleteFirst = TRUE;
    Result = RegKeyEditPermissions(NULL, HKEY_CURRENT_USER, NULL, KEY_PATH L"\\Child");
    ok(Result == FALSE, "result %d\n", Result);
    ok(SaveResult == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "SetSecurity 0x%lx\n", SaveResult);
    ok(!wcscmp(Name, L"Child"), "name %s\n", wine_dbgstr_w(Name));
}

static void TestRights(void)
{
    ULONG i, General = 0;

    for (i = 0; i < min(RightCount, ARRAYSIZE(Rights)); i++)
    {
        if (!(Rights[i].dwFlags & SI_ACCESS_GENERAL))
            continue;
        General++;
        ok((Rights[i].dwFlags & (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE)) == CONTAINER_INHERIT_ACE,
           "right %lu has the flags 0x%lx\n", i, Rights[i].dwFlags);
    }
    ok(General == 2, "%lu general rights\n", General);
}

START_TEST(RegeditSecurity)
{
    HKEY Key, Child;
    LSTATUS Status;

    Status = RegCreateKeyExW(HKEY_CURRENT_USER, KEY_PATH, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok(Status == ERROR_SUCCESS, "no key, error %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        return;
    Status = RegCreateKeyExW(Key, L"Child", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Child, NULL);
    ok(Status == ERROR_SUCCESS, "no key below, error %ld\n", Status);
    if (Status == ERROR_SUCCESS)
    {
        RegCloseKey(Child);
        UseEditSecurity(FakeEditSecurity);
        TestSave();
        TestRights();
        TestSaveFails();
        RegDeleteKeyW(Key, L"Child");
    }
    RegCloseKey(Key);
    Status = RegDeleteKeyW(HKEY_CURRENT_USER, KEY_PATH);
    ok(Status == ERROR_SUCCESS, "the key stays, error %ld\n", Status);
}
