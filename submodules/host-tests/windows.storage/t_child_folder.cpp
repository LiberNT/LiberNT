/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A folder that could not be set up is not handed out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fsfolder.h"

#define KNOWN_TEXT L"{11111111-2222-3333-4444-555555555555}"

static void Created(void)
{
    LPITEMIDLIST Root = MakeList(L"C:\\dir"), Item = MakeItem(L"sub", FILE_ATTRIBUTE_DIRECTORY);
    PERSIST_FOLDER_TARGET_INFO Info = {};
    CComPtr<IShellFolder> Folder;

    CLSIDFromString(KNOWN_TEXT, &KnownClass);
    HOST_CHECK(SHELL32_CoCreateInitSF(Root, NULL, Item, &CLSID_ShellFSFolder, IID_PPV_ARG(IShellFolder, &Folder)) == S_OK);
    HOST_CHECK(ShownAs(Folder, NULL, SHGDN_FORPARSING, L"C:\\dir\\sub"));
    Folder.Release();
    HOST_CHECK(SHELL32_CoCreateInitSF(Root, &CLSID_ShellFSFolder, CSIDL_PERSONAL, IID_PPV_ARG(IShellFolder, &Folder)) == S_OK);
    HOST_CHECK(ShownAs(Folder, NULL, SHGDN_FORPARSING, L"C:\\Users\\Me\\Documents"));
    Folder.Release();

    /* The desktop needs its two folders also where the directories are missing */
    HOST_CHECK(SHELL32_CoCreateInitSF(Root, &CLSID_ShellFSFolder, CSIDL_DESKTOPDIRECTORY, IID_PPV_ARG(IShellFolder, &Folder)) == S_OK);
    HOST_CHECK(Folder != NULL);
    Folder.Release();
    HOST_CHECK(SHELL32_CoCreateInitSF(Root, NULL, Item, &IID_IUnknown, IID_PPV_ARG(IShellFolder, &Folder)) == REGDB_E_CLASSNOTREG);
    HOST_CHECK(!Folder);

    /* With a target and without one, the folder's no is the answer */
    for (int Way = 0; Way < 2; Way++)
    {
        InitializeResult = E_ACCESSDENIED;
        HOST_CHECK_MSG(SHELL32_CoCreateInitSF(Root, Way ? &Info : NULL, Item, &KnownClass, IID_PPV_ARG(IShellFolder, &Folder)) ==
                       E_ACCESSDENIED, "way %d", Way);
        HOST_CHECK_MSG(!Folder, "way %d", Way);
        Folder.Release();
        HOST_CHECK_MSG(SHELL32_BindToSF(Root, Way ? &Info : NULL, Item, &KnownClass, IID_PPV_ARG(IShellFolder, &Folder)) ==
                       E_ACCESSDENIED, "way %d", Way);
        HOST_CHECK_MSG(!Folder, "way %d", Way);
        Folder.Release();
        InitializeResult = S_OK;
    }
    for (int Allocations = 0; Allocations < 3; Allocations++)
    {
        FailAllocationAfter = Allocations;
        HOST_CHECK_MSG(SHELL32_CoCreateInitSF(Root, NULL, Item, &CLSID_ShellFSFolder, IID_PPV_ARG(IShellFolder, &Folder)) ==
                       E_OUTOFMEMORY, "allocation %d", Allocations);
        FailAllocationAfter = -1;
        HOST_CHECK_MSG(!Folder, "allocation %d", Allocations);
        Folder.Release();
    }
    ILFree(Root);
    ILFree(Item);
    Forget();
}

/* A directory whose own class says no is still a directory */
static void OwnClass(void)
{
    LPITEMIDLIST Item = MakeItem(L"own", FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_SYSTEM);
    CComPtr<CFSFolder> Folder;
    CComPtr<IShellFolder> Child;

    CLSIDFromString(KNOWN_TEXT, &KnownClass);
    AddIni(L"C:\\dir\\own\\desktop.ini", L".ShellClassInfo", L"CLSID", KNOWN_TEXT);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    InitializeResult = E_ACCESSDENIED;
    HOST_CHECK(Folder->BindToObject(Item, NULL, IID_PPV_ARG(IShellFolder, &Child)) == S_OK);
    HOST_CHECK(Asked.Handlers == 1);
    HOST_CHECK(Child && ShownAs(Child, NULL, SHGDN_FORPARSING, L"C:\\dir\\own"));
    InitializeResult = S_OK;
    Child.Release();
    Folder.Release();
    ILFree(Item);
    Forget();
}

int main(void)
{
    Created();
    OwnClass();
    return HOST_CHECK_DONE();
}
