/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The menu of the favorites that the menu band of the internet toolbar asks for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "toolbarworld.h"

static CComPtr<IShellMenu> Menu;

static HRESULT Ask(UINT Id = FCIDM_MENU_FAVORITES, REFIID Interface = IID_IShellMenu)
{
    SMDATA Data = {};

    Menu.Release();
    Data.punk = static_cast<IDeskBand *>(HostMenuBand);
    Data.uId = Id;
    return HostMenuBand->Callback->CallbackSM(&Data, SMC_GETOBJECT, (WPARAM)&Interface, (LPARAM)&Menu);
}

/* Puts the favorites at a place in the main menu, with the entry that says there are none */
static HOST_MENU *Place(UINT Index)
{
    HOST_MENU *Child = HostMainMenu->Items[Index].Menu;

    HostMainMenu->Items[Index].Id = FCIDM_MENU_FAVORITES;
    HostAddItem(Child, IDM_FAVORITES_EMPTY);
    return Child;
}

static void Finish(HOST_TOOLBAR &Bar, UINT Keys)
{
    Menu.Release();
    Bar.Object->CloseDW(0);
    Bar.Drop();
    HOST_CHECK(!HostBandObjects && !HostFolders && !HostItemLists);
    HOST_CHECK(HostKeys == Keys);
}

/* The user's favorites and those of all users are one folder, which goes by the user's item */
static void TestBoth()
{
    HOST_TOOLBAR Bar;
    HOST_MENU *Child = Place(3);

    HOST_CHECK(Ask() == S_OK && Menu && HostFavorites && HostFavorites->FolderId == CSIDL_FAVORITES);
    HOST_CHECK(HostNameSpaces == (0xFF00U << 16 | 1));
    HOST_CHECK(HostFavorites->Menu == (HMENU)Child && HostFavorites->Order);
    HOST_CHECK(Child->Count == 1);
    HOST_CHECK(Ask() == S_OK && Menu == static_cast<IShellMenu *>(HostFavorites));
    HOST_CHECK(HostItemLists == 0);
    Finish(Bar, 1);
}

static void TestUserOnly()
{
    HOST_TOOLBAR Bar;

    Place(3);
    HostNoCommon = TRUE;
    HOST_CHECK(Ask() == S_OK && Menu && HostFavorites && HostFavorites->FolderId == CSIDL_FAVORITES && !HostNameSpaces);
    Finish(Bar, 1);
}

static void TestCommonOnly()
{
    HOST_TOOLBAR Bar;

    Place(3);
    HostNoUser = TRUE;
    HOST_CHECK(Ask() == S_OK && Menu && HostFavorites && HostFavorites->FolderId == CSIDL_COMMON_FAVORITES);
    Finish(Bar, 1);
}

static void TestNone()
{
    HOST_TOOLBAR Bar;

    Place(3);
    HostNoUser = HostNoCommon = TRUE;
    HOST_CHECK(FAILED(Ask()) && !Menu);
    Finish(Bar, 0);
}

/* Without the merged folder the user's own favorites are left */
static void TestNoMerge()
{
    HOST_TOOLBAR Bar;

    Place(3);
    HostNoMerge = TRUE;
    HOST_CHECK(Ask() == S_OK && Menu && HostFavorites && HostFavorites->FolderId == CSIDL_FAVORITES);
    Finish(Bar, 1);
}

static void TestMergeFails()
{
    HOST_TOOLBAR Bar;

    Place(3);
    HostMergeResult = E_OUTOFMEMORY;
    HOST_CHECK(Ask() == S_OK && Menu && HostFavorites && HostFavorites->FolderId == CSIDL_FAVORITES);
    Finish(Bar, 1);
}

/* The order of the entries is lost, the entries are not */
static void TestNoKey()
{
    HOST_TOOLBAR Bar;

    Place(3);
    HostNoKey = TRUE;
    HOST_CHECK(Ask() == S_OK && Menu && HostFavorites && !HostFavorites->Order);
    Finish(Bar, 0);
}

/* A menu that does not take the folder does not take the key either */
static void TestFolderRefused()
{
    HOST_TOOLBAR Bar;

    Place(3);
    HostFolderResult = E_FAIL;
    HOST_CHECK(FAILED(Ask()) && !Menu);
    Finish(Bar, 0);
}

/* The favorites are found by their command, wherever the browser has them */
static void TestOtherPlace()
{
    HOST_TOOLBAR Bar;
    HOST_MENU *Child = Place(1);

    HOST_CHECK(Ask() == S_OK && HostFavorites && HostFavorites->Menu == (HMENU)Child && Child->Count == 1);
    HOST_CHECK(HostMainMenu->Items[3].Menu->Count == 1);
}

static void TestOthers()
{
    HOST_TOOLBAR Bar;
    IShellMenuCallback *Callback = HostMenuBand->Callback;
    SMDATA Data = {};
    SMINFO Info = {};

    HOST_CHECK(FAILED(Ask()) && !Menu);
    Place(3);
    HOST_CHECK(FAILED(Ask(4711)) && FAILED(Ask(FCIDM_MENU_FAVORITES, IID_IDeskBand)) && !HostFavorites);

    Info.dwMask = SMIM_FLAGS | SMIM_ICON;
    Data.uId = FCIDM_MENU_FAVORITES;
    HOST_CHECK(Callback->CallbackSM(&Data, SMC_GETINFO, 0, (LPARAM)&Info) == S_OK);
    HOST_CHECK(Info.dwFlags == SMIF_DROPCASCADE && Info.iIcon == -1);
    Info.dwFlags = 0;
    Data.uId = 4711;
    HOST_CHECK(Callback->CallbackSM(&Data, SMC_GETINFO, 0, (LPARAM)&Info) == S_OK && Info.dwFlags == SMIF_TRACKPOPUP);
    HOST_CHECK(Callback->CallbackSM(&Data, SMC_EXEC, 0, 0) == S_FALSE && HostPosts == 1);
    HOST_CHECK(Callback->CallbackSM(&Data, SMC_INITMENU, 0, 0) == S_FALSE);
}

int main()
{
    HOST_RUN(TestBoth);
    HOST_RUN(TestUserOnly);
    HOST_RUN(TestCommonOnly);
    HOST_RUN(TestNone);
    HOST_RUN(TestNoMerge);
    HOST_RUN(TestMergeFails);
    HOST_RUN(TestNoKey);
    HOST_RUN(TestFolderRefused);
    HOST_RUN(TestOtherPlace);
    HOST_RUN(TestOthers);
    return HOST_CHECK_DONE();
}
