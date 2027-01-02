/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Who closes the key that comes with the folder of a menu
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "menuworld.h"

/* The menu takes the key of its folder, and closes it when it goes */
static void TestTaken()
{
    HOST_BAND Menu;

    HOST_CHECK(Menu.SetFolder(1, HOST_KEY(1), SMSET_TOP, 3) == S_OK);
    HOST_CHECK(!HostClosed[1]);
    Menu.Finish();
    HOST_CHECK_MSG(HostClosed[1] == 1, "closed %u times", HostClosed[1]);
}

/* The key lives as long as the menu, not only as long as its window */
static void TestShown()
{
    HOST_BAND Menu;

    HostCurrent = &Menu;
    HOST_CHECK(Menu.SetFolder(1, HOST_KEY(1)) == S_OK);
    Menu.Open();
    Menu.Band->ShowDW(FALSE);
    Menu.Band->CloseDW(0);
    HOST_CHECK(!HostClosed[1]);
    Menu.Finish();
    HOST_CHECK_MSG(HostClosed[1] == 1, "closed %u times", HostClosed[1]);
}

static void TestNoKey()
{
    HOST_BAND Menu;

    HOST_CHECK(Menu.SetFolder(1) == S_OK);
    Menu.Finish();
    for (UINT i = 0; i < _countof(HostClosed); i++)
        HOST_CHECK(!HostClosed[i]);
}

/* Another folder does not bring another key: the first one stays, and the caller keeps the new one. The flags stay as well */
static void TestSecond()
{
    CComPtr<IShellFolder> Folder;
    LPITEMIDLIST Item = NULL;
    DWORD Flags = 0;
    HOST_BAND Menu;

    HOST_CHECK(Menu.SetFolder(1, HOST_KEY(1), SMSET_TOP, 3) == S_OK);
    HOST_CHECK(Menu.SetFolder(2, HOST_KEY(2), SMSET_BOTTOM, 4) == S_OK);
    HOST_CHECK(!HostClosed[1] && !HostClosed[2]);
    /* The folder and the one around it */
    HOST_CHECK(HostFolders == 2);
    HOST_CHECK(Menu.Band->GetShellFolder(&Flags, &Item, IID_PPV_ARGS(&Folder)) == S_OK);
    HOST_CHECK(Folder && static_cast<HostFolder *>(Folder.p)->Number == 2 && HostNumber(Item) == 4);
    HOST_CHECK_MSG(Flags == SMSET_TOP, "flags %x", Flags);
    ILFree(Item);
    Folder.Release();
    HOST_CHECK(Menu.SetFolder(3, NULL) == S_OK);
    Menu.Finish();
    HOST_CHECK_MSG(HostClosed[1] == 1 && !HostClosed[2], "closed %u and %u times", HostClosed[1], HostClosed[2]);
}

/* A menu without a key does not get one later either */
static void TestLateKey()
{
    HOST_BAND Menu;

    HOST_CHECK(Menu.SetFolder(1) == S_OK);
    HOST_CHECK(Menu.SetFolder(2, HOST_KEY(2)) == S_OK);
    Menu.Finish();
    HOST_CHECK(!HostClosed[2]);
}

/* The first call counts even without a folder. A later one needs a folder */
static void TestNoFolder()
{
    CComPtr<IShellFolder> Folder;
    DWORD Flags = 0;
    HOST_BAND Menu;

    HostCurrent = &Menu;
    HOST_CHECK(Menu.Band->SetShellFolder(NULL, NULL, HOST_KEY(1), SMSET_BOTTOM) == S_OK);
    HOST_CHECK(Menu.Band->GetShellFolder(&Flags, NULL, IID_NULL, NULL) == S_OK && Flags == SMSET_BOTTOM);
    HOST_CHECK(Menu.Band->GetShellFolder(NULL, NULL, IID_PPV_ARGS(&Folder)) == E_FAIL && !Folder);
    HOST_CHECK(Menu.Band->SetShellFolder(NULL, NULL, HOST_KEY(2), SMSET_TOP) == E_INVALIDARG);
    Menu.Open();
    HOST_CHECK(Menu.Buttons() && !Menu.Buttons()->Count);
    HOST_CHECK(Menu.SetFolder(2, HOST_KEY(2), SMSET_TOP) == S_OK);
    HOST_CHECK(Menu.Band->GetShellFolder(&Flags, NULL, IID_PPV_ARGS(&Folder)) == S_OK && Folder && Flags == SMSET_BOTTOM);
    Folder.Release();
    Menu.Finish();
    HOST_CHECK_MSG(HostClosed[1] == 1 && !HostClosed[2], "closed %u and %u times", HostClosed[1], HostClosed[2]);
}

/* Who gets a failure still has the key */
static void TestRefused()
{
    HOST_BAND Menu;

    HostNoMemory = TRUE;
    HOST_CHECK(Menu.SetFolder(1, HOST_KEY(1), SMSET_TOP, 3) == E_OUTOFMEMORY);
    HostNoMemory = FALSE;
    HOST_CHECK(!HostFolders);
    HOST_CHECK(Menu.SetFolder(2, HOST_KEY(2), SMSET_TOP, 3) == S_OK);
    Menu.Finish();
    HOST_CHECK_MSG(!HostClosed[1] && HostClosed[2] == 1, "closed %u and %u times", HostClosed[1], HostClosed[2]);
}

/* The menu has the key from the moment it has the folder. That the site has lost its window since then does not matter */
static void TestLostSite()
{
    HOST_BAND Menu;

    Menu.Site.Attach(new HostSite);
    HOST_CHECK(Menu.Band->SetSite(Menu.Site) == S_OK);
    Menu.Site->Lost = TRUE;
    HOST_CHECK(Menu.SetFolder(1, HOST_KEY(1)) == S_OK);
    HOST_CHECK(!HostClosed[1]);
    Menu.Finish();
    HOST_CHECK_MSG(HostClosed[1] == 1, "closed %u times", HostClosed[1]);
}

int main()
{
    HOST_RUN(TestTaken);
    HOST_RUN(TestShown);
    HOST_RUN(TestNoKey);
    HOST_RUN(TestSecond);
    HOST_RUN(TestLateKey);
    HOST_RUN(TestNoFolder);
    HOST_RUN(TestRefused);
    HOST_RUN(TestLostSite);
    return HOST_CHECK_DONE();
}
