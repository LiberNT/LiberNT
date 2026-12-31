/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests the known folder manager in both COM apartment types
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <knownfolders.h>
#include <shobjidl.h>

static void TestManager(DWORD Model, PCSTR Name)
{
    IKnownFolderManager *Manager = NULL;
    IClientSecurity *Proxy = NULL;
    IKnownFolder *Folder = NULL;
    KNOWNFOLDERID *Ids = NULL, Id = {};
    PWSTR Path = NULL;
    WCHAR Windows[MAX_PATH];
    UINT Count = 0, Found = 0, i;
    int Csidl = -1;
    HRESULT hr;

    hr = CoInitializeEx(NULL, Model);
    ok(hr == S_OK, "%s: CoInitializeEx returned %#lx\n", Name, hr);
    hr = CoCreateInstance(CLSID_KnownFolderManager, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Manager));
    ok(hr == S_OK && Manager != NULL, "%s: CoCreateInstance returned %#lx\n", Name, hr);
    if (Manager)
    {
        hr = Manager->QueryInterface(IID_PPV_ARGS(&Proxy));
        ok(hr == E_NOINTERFACE && Proxy == NULL, "%s: the manager is a proxy, %#lx\n", Name, hr);
        if (Proxy)
            Proxy->Release();

        hr = Manager->GetFolderIds(&Ids, &Count);
        ok(hr == S_OK && Ids != NULL, "%s: GetFolderIds returned %#lx, %p\n", Name, hr, Ids);
        for (i = 0; Ids && i < Count; i++)
            Found += Ids[i] == FOLDERID_Windows || Ids[i] == FOLDERID_Documents;
        ok(Found == 2, "%s: found %u of 2 folders\n", Name, Found);
        CoTaskMemFree(Ids);

        hr = Manager->FolderIdFromCsidl(CSIDL_WINDOWS, &Id);
        ok(hr == S_OK && Id == FOLDERID_Windows, "%s: FolderIdFromCsidl returned %#lx\n", Name, hr);
        hr = Manager->FolderIdToCsidl(FOLDERID_Windows, &Csidl);
        ok(hr == S_OK && Csidl == CSIDL_WINDOWS, "%s: FolderIdToCsidl returned %#lx, %d\n", Name, hr, Csidl);

        hr = Manager->GetFolder(FOLDERID_Windows, &Folder);
        ok(hr == S_OK && Folder != NULL, "%s: GetFolder returned %#lx\n", Name, hr);
        if (Folder)
        {
            hr = Folder->GetPath(0, &Path);
            GetWindowsDirectoryW(Windows, _countof(Windows));
            ok(hr == S_OK && Path && !lstrcmpiW(Path, Windows), "%s: GetPath returned %#lx, %ls\n", Name, hr, Path ? Path : L"(null)");
            CoTaskMemFree(Path);
            Folder->Release();
        }
        Manager->Release();
    }
    CoUninitialize();
}

START_TEST(KnownFolderThreading)
{
    WCHAR Model[32] = L"";
    DWORD Size = sizeof(Model);
    LONG Error;

    Error = RegGetValueW(HKEY_CLASSES_ROOT, L"CLSID\\{4df0c730-df9d-4ae3-9153-aa6b82e9795a}\\InprocServer32",
                         L"ThreadingModel", RRF_RT_REG_SZ, NULL, Model, &Size);
    ok(Error == ERROR_SUCCESS, "RegGetValueW returned %ld\n", Error);
    ok(!lstrcmpiW(Model, L"Both"), "The threading model is %ls\n", Model);

    TestManager(COINIT_APARTMENTTHREADED, "single-threaded");
    TestManager(COINIT_MULTITHREADED, "multithreaded");
}
