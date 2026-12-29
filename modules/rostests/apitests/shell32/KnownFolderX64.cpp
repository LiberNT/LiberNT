/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests the known folder manager with the 64-bit program folders
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <knownfolders.h>
#include <shobjidl.h>

static void TestFolder(IKnownFolderManager *Manager, REFKNOWNFOLDERID Id, REFKNOWNFOLDERID Native, PCWSTR Name)
{
    IKnownFolder *Folder = NULL, *Named = NULL;
    KNOWNFOLDER_DEFINITION Definition = {};
    KNOWNFOLDERID *Ids = NULL, FolderId = {};
    KF_CATEGORY Category = (KF_CATEGORY)0;
    PWSTR Path = NULL, Expected = NULL;
    UINT Count = 0, Found = 0, i;
    HRESULT hr;

    hr = SHGetKnownFolderPath(Native, 0, NULL, &Expected);
    ok(hr == S_OK && Expected != NULL, "%ls: SHGetKnownFolderPath returned %#lx for the native folder\n", Name, hr);
    hr = SHGetKnownFolderPath(Id, 0, NULL, &Path);
    ok(hr == S_OK && Path && !lstrcmpiW(Path, Expected), "%ls: SHGetKnownFolderPath returned %#lx, %ls\n", Name, hr, Path ? Path : L"(null)");
    CoTaskMemFree(Path);

    hr = Manager->GetFolderIds(&Ids, &Count);
    ok(hr == S_OK, "%ls: GetFolderIds returned %#lx\n", Name, hr);
    for (i = 0; Ids && i < Count; i++)
        Found += Ids[i] == Id;
    ok(Found == 1, "%ls: listed %u times\n", Name, Found);
    CoTaskMemFree(Ids);

    hr = Manager->GetFolderByName(Name, &Named);
    ok(hr == S_OK && Named != NULL, "%ls: GetFolderByName returned %#lx\n", Name, hr);
    if (Named)
    {
        hr = Named->GetId(&FolderId);
        ok(hr == S_OK && FolderId == Id, "%ls: GetId returned %#lx\n", Name, hr);
        Named->Release();
    }

    hr = Manager->GetFolder(Id, &Folder);
    ok(hr == S_OK && Folder != NULL, "%ls: GetFolder returned %#lx\n", Name, hr);
    if (Folder)
    {
        static const DWORD Flags[] = { 0, KF_FLAG_NO_ALIAS, KF_FLAG_DONT_VERIFY, KF_FLAG_DONT_VERIFY | KF_FLAG_NO_ALIAS };

        for (i = 0; i < _countof(Flags); i++)
        {
            Path = NULL;
            hr = Folder->GetPath(Flags[i], &Path);
            ok(hr == S_OK && Path && !lstrcmpiW(Path, Expected), "%ls: GetPath(%#lx) returned %#lx, %ls\n", Name, Flags[i], hr, Path ? Path : L"(null)");
            CoTaskMemFree(Path);
        }
        hr = Folder->GetCategory(&Category);
        ok(hr == S_OK && Category == KF_CATEGORY_FIXED, "%ls: GetCategory returned %#lx, %d\n", Name, hr, Category);
        hr = Folder->GetFolderDefinition(&Definition);
        ok(hr == S_OK && Definition.pszName && !lstrcmpW(Definition.pszName, Name), "%ls: GetFolderDefinition returned %#lx\n", Name, hr);
        ok(Definition.category == KF_CATEGORY_FIXED && Definition.fidParent == GUID_NULL && !Definition.pszRelativePath && !Definition.pszParsingName,
           "%ls: unexpected definition\n", Name);
        if (hr == S_OK)
            FreeKnownFolderDefinitionFields(&Definition);
        Folder->Release();
    }
    CoTaskMemFree(Expected);
}

START_TEST(KnownFolderX64)
{
    IKnownFolderManager *Manager = NULL;
    HRESULT hr;

    if (sizeof(void *) != 8)
    {
        skip("The folders exist for 64-bit programs only\n");
        return;
    }
    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned %#lx\n", hr);
    hr = CoCreateInstance(CLSID_KnownFolderManager, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Manager));
    ok(hr == S_OK && Manager != NULL, "CoCreateInstance returned %#lx\n", hr);
    if (Manager)
    {
        TestFolder(Manager, FOLDERID_ProgramFilesX64, FOLDERID_ProgramFiles, L"ProgramFilesX64");
        TestFolder(Manager, FOLDERID_ProgramFilesCommonX64, FOLDERID_ProgramFilesCommon, L"ProgramFilesCommonX64");
        Manager->Release();
    }
    CoUninitialize();
}
