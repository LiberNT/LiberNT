/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test pinning folders to Quick access with the pintohome verb
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <shellutils.h>

#define QUICK_ACCESS L"shell:::{679F85CB-0220-4080-B29B-5540CC05AAB6}"

static HRESULT
ItemMenu(IShellItem *Item, IContextMenu **Menu, HMENU *Popup)
{
    HRESULT hr;

    *Popup = NULL;
    hr = Item->BindToHandler(NULL, BHID_SFUIObject, IID_PPV_ARG(IContextMenu, Menu));
    if (FAILED(hr))
        return hr;
    *Popup = CreatePopupMenu();
    hr = (*Menu)->QueryContextMenu(*Popup, 0, 1, 0x7FFF, CMF_NORMAL);
    return FAILED(hr) ? hr : S_OK;
}

static UINT
FindVerb(IContextMenu *Menu, HMENU Popup, PCWSTR Verb)
{
    WCHAR Name[64];
    int Count = GetMenuItemCount(Popup);

    for (int i = 0; i < Count; i++)
    {
        UINT Id = GetMenuItemID(Popup, i);

        if (Id == (UINT)-1 || Id < 1 || Id > 0x7FFF)
            continue;
        Name[0] = UNICODE_NULL;
        if (SUCCEEDED(Menu->GetCommandString(Id - 1, GCS_VERBW, NULL, (LPSTR)Name, _countof(Name))) &&
            !lstrcmpiW(Name, Verb))
            return Id;
    }
    return 0;
}

static HRESULT
InvokeMenuId(IContextMenu *Menu, UINT Id)
{
    CMINVOKECOMMANDINFO Info = { sizeof(Info) };

    Info.lpVerb = MAKEINTRESOURCEA(Id - 1);
    Info.nShow = SW_SHOWNORMAL;
    return Menu->InvokeCommand(&Info);
}

static HRESULT
PinVerb(IShellItem *Item, PWSTR Text, UINT TextLength)
{
    CComPtr<IContextMenu> Menu;
    HMENU Popup;
    UINT Id;
    HRESULT hr;

    Text[0] = UNICODE_NULL;
    hr = ItemMenu(Item, &Menu, &Popup);
    if (FAILED(hr))
    {
        if (Popup)
            DestroyMenu(Popup);
        return hr;
    }
    Id = FindVerb(Menu, Popup, L"pintohome");
    if (Id)
    {
        GetMenuStringW(Popup, Id, Text, TextLength, MF_BYCOMMAND);
        hr = InvokeMenuId(Menu, Id);
    }
    else
    {
        hr = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    }
    DestroyMenu(Popup);
    return hr;
}

static UINT
QuickAccessItems(IShellItem **Items, PWSTR *Names, UINT Limit)
{
    CComPtr<IShellItem> Home;
    CComPtr<IEnumShellItems> Enum;
    IShellItem *Item;
    UINT Count = 0;

    if (FAILED(SHCreateItemFromParsingName(QUICK_ACCESS, NULL, IID_PPV_ARG(IShellItem, &Home))) ||
        FAILED(Home->BindToHandler(NULL, BHID_EnumItems, IID_PPV_ARG(IEnumShellItems, &Enum))))
        return 0;
    while (Count < Limit && Enum->Next(1, &Item, NULL) == S_OK)
    {
        Names[Count] = NULL;
        if (FAILED(Item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &Names[Count])))
            Names[Count] = NULL;
        Items[Count++] = Item;
    }
    return Count;
}

static void
FreeItems(IShellItem **Items, PWSTR *Names, UINT Count)
{
    for (UINT i = 0; i < Count; i++)
    {
        Items[i]->Release();
        CoTaskMemFree(Names[i]);
    }
}

static int
FindPin(PCWSTR Path, IShellItem **Found, UINT *Total)
{
    IShellItem *Items[64];
    PWSTR Names[64];
    UINT Count = QuickAccessItems(Items, Names, _countof(Items));
    int Index = -1;

    for (UINT i = 0; i < Count; i++)
    {
        if (Index < 0 && Names[i] && !lstrcmpiW(Names[i], Path))
        {
            Index = (int)i;
            if (Found)
            {
                *Found = Items[i];
                Items[i]->AddRef();
            }
        }
    }
    if (Total)
        *Total = Count;
    FreeItems(Items, Names, Count);
    return Index;
}

static void
TestDefaultPins(void)
{
    static const int Folders[] =
    {
        CSIDL_DESKTOPDIRECTORY, -1, CSIDL_PERSONAL, CSIDL_MYPICTURES, CSIDL_MYMUSIC, CSIDL_MYVIDEO
    };
    IShellItem *Items[64];
    PWSTR Names[64];
    WCHAR Path[MAX_PATH];
    PWSTR Downloads = NULL;
    UINT Count = QuickAccessItems(Items, Names, _countof(Items));

    ok(Count >= _countof(Folders), "Quick access lists %u folders instead of at least the %u default pins\n", Count,
       (UINT)_countof(Folders));
    for (UINT i = 0; i < _countof(Folders) && i < Count; i++)
    {
        if (Folders[i] < 0)
        {
            if (FAILED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, NULL, &Downloads)))
                Downloads = NULL;
            ok(Downloads && Names[i] && !lstrcmpiW(Names[i], Downloads), "Pin %u is '%S' instead of Downloads '%S'\n",
               i, Names[i] ? Names[i] : L"(none)", Downloads ? Downloads : L"(none)");
            CoTaskMemFree(Downloads);
            continue;
        }
        Path[0] = UNICODE_NULL;
        SHGetFolderPathW(NULL, Folders[i], NULL, SHGFP_TYPE_CURRENT, Path);
        ok(Names[i] && !lstrcmpiW(Names[i], Path), "Pin %u is '%S' instead of '%S'\n", i,
           Names[i] ? Names[i] : L"(none)", Path);
    }
    FreeItems(Items, Names, Count);
}

static void
TestQuickAccessFolder(void)
{
    CComHeapPtr<ITEMIDLIST> Pidl;
    CComPtr<IShellItem> Home;
    PWSTR Name = NULL;
    SFGAOF Attributes = SFGAO_FOLDER | SFGAO_NONENUMERATED;
    HRESULT hr;

    hr = SHParseDisplayName(QUICK_ACCESS, NULL, &Pidl, Attributes, &Attributes);
    ok_hr(hr, S_OK);
    ok(Attributes & SFGAO_FOLDER, "Quick access is not a folder (0x%lx)\n", Attributes);
    ok(Attributes & SFGAO_NONENUMERATED, "Quick access is listed on the desktop (0x%lx)\n", Attributes);
    hr = SHCreateItemFromParsingName(QUICK_ACCESS, NULL, IID_PPV_ARG(IShellItem, &Home));
    ok_hr(hr, S_OK);
    if (Home && PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH &&
        SUCCEEDED(Home->GetDisplayName(SIGDN_NORMALDISPLAY, &Name)))
    {
        ok(!lstrcmpW(Name, L"Home"), "Quick access is named '%S' instead of Home\n", Name);
        CoTaskMemFree(Name);
    }
}

START_TEST(QuickAccessPin)
{
    WCHAR Folder[MAX_PATH], File[MAX_PATH], FolderText[64], PinText[64];
    CComPtr<IShellItem> FolderItem, FileItem, Pin;
    CComPtr<IContextMenu> Menu;
    HMENU Popup = NULL;
    UINT Total = 0, Id;
    HANDLE Handle;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok_hr(hr, S_OK);

    TestQuickAccessFolder();
    TestDefaultPins();

    GetTempPathW(_countof(Folder), Folder);
    PathAppendW(Folder, L"QuickAccessPin.dir");
    CreateDirectoryW(Folder, NULL);
    ok(GetLongPathNameW(Folder, Folder, _countof(Folder)) != 0, "The test folder has no long path (%lu)\n",
       GetLastError());
    lstrcpynW(File, Folder, _countof(File));
    PathAppendW(File, L"file.txt");
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "The test file could not be created (%lu)\n", GetLastError());
    if (Handle != INVALID_HANDLE_VALUE)
        CloseHandle(Handle);
    hr = SHCreateItemFromParsingName(Folder, NULL, IID_PPV_ARG(IShellItem, &FolderItem));
    ok_hr(hr, S_OK);
    hr = SHCreateItemFromParsingName(File, NULL, IID_PPV_ARG(IShellItem, &FileItem));
    ok_hr(hr, S_OK);
    if (!FolderItem || !FileItem)
        goto Cleanup;
    if (FindPin(Folder, NULL, NULL) >= 0)
        PinVerb(FolderItem, FolderText, _countof(FolderText));
    ok(FindPin(Folder, NULL, NULL) < 0, "The test folder is pinned before the test\n");

    hr = ItemMenu(FileItem, &Menu, &Popup);
    ok_hr(hr, S_OK);
    if (Popup)
    {
        ok(FindVerb(Menu, Popup, L"pintohome") == 0, "A file offers to be pinned to Quick access\n");
        DestroyMenu(Popup);
    }
    Menu.Release();

    hr = PinVerb(FolderItem, FolderText, _countof(FolderText));
    ok_hr(hr, S_OK);
    ok(FindPin(Folder, NULL, &Total) == (int)Total - 1, "The pinned folder is not the last of %u pins\n", Total);

    hr = PinVerb(FolderItem, PinText, _countof(PinText));
    ok_hr(hr, S_OK);
    ok(!lstrcmpW(PinText, FolderText), "The pinned folder offers '%S' instead of '%S'\n", PinText, FolderText);
    ok(FindPin(Folder, NULL, NULL) < 0, "Pinning a pinned folder again did not unpin it\n");

    hr = PinVerb(FolderItem, FolderText, _countof(FolderText));
    ok_hr(hr, S_OK);
    ok(FindPin(Folder, &Pin, NULL) >= 0, "The folder was not pinned again\n");
    if (Pin)
    {
        hr = ItemMenu(Pin, &Menu, &Popup);
        ok_hr(hr, S_OK);
        if (Popup)
        {
            Id = FindVerb(Menu, Popup, L"unpinfromhome");
            ok(Id != 0, "The Quick access item has no unpinfromhome verb\n");
            ok(FindVerb(Menu, Popup, L"pintohome") == 0, "The Quick access item offers pintohome\n");
            ok(FindVerb(Menu, Popup, L"delete") == 0, "The Quick access item offers Delete\n");
            ok(FindVerb(Menu, Popup, L"rename") == 0, "The Quick access item offers Rename\n");
            ok(FindVerb(Menu, Popup, L"cut") == 0, "The Quick access item offers Cut\n");
            PinText[0] = UNICODE_NULL;
            if (Id)
            {
                GetMenuStringW(Popup, Id, PinText, _countof(PinText), MF_BYCOMMAND);
                ok(lstrcmpW(PinText, FolderText) != 0, "The Quick access item offers '%S' like the folder\n", PinText);
                hr = InvokeMenuId(Menu, Id);
                ok_hr(hr, S_OK);
            }
            DestroyMenu(Popup);
        }
        ok(FindPin(Folder, NULL, NULL) < 0, "Unpinning from the Quick access item left the folder pinned\n");
    }

Cleanup:
    if (FolderItem && FindPin(Folder, NULL, NULL) >= 0)
        PinVerb(FolderItem, FolderText, _countof(FolderText));
    DeleteFileW(File);
    RemoveDirectoryW(Folder);
    CoUninitialize();
}
