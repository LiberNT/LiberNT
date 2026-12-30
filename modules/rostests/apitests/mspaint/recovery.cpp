/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Paint pictures that come back after a crash
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "device.h"
#include "codec.h"
#include "recovery.h"
#include <strsafe.h>

using namespace Paint;

static WCHAR Folder[MAX_PATH];

static int
Files(const wchar_t *Pattern, bool Delete)
{
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW Item;
    HANDLE Search;
    int Count = 0;

    StringCchPrintfW(Path, _countof(Path), L"%ls\\%ls", Folder, Pattern);
    Search = FindFirstFileW(Path, &Item);
    if (Search == INVALID_HANDLE_VALUE)
        return 0;
    do
    {
        if (Item.cFileName[0] == '.')
            continue;
        Count++;
        StringCchPrintfW(Path, _countof(Path), L"%ls\\%ls", Folder, Item.cFileName);
        if (Delete)
            DeleteFileW(Path);
    } while (FindNextFileW(Search, &Item));
    FindClose(Search);
    return Count;
}

static void
Leave(const wchar_t *Name, Pixel Color)
{
    WCHAR Path[MAX_PATH];
    Document *Doc = Document::Create(16, 8, L"Background", true);

    Doc->Fill(Color, NULL);
    StringCchPrintfW(Path, _countof(Path), L"%ls\\%ls", Folder, Name);
    ok(SavePicture(Doc, Path), "Cannot write %ls\n", Path);
    delete Doc;
}

START_TEST(recovery)
{
    WCHAR Path[MAX_PATH];
    FakeDevice Screen;
    HANDLE Lock;

    GetTempPathW(_countof(Folder), Folder);
    StringCchCatW(Folder, _countof(Folder), L"paint_recovery");
    CreateDirectoryW(Folder, NULL);
    Files(L"*", true);
    Leave(L"7-1.lpaint", 0xFF112233);
    Leave(L"11-1.lpaint", 0xFF445566);
    StringCchPrintfW(Path, _countof(Path), L"%ls\\11.lock", Folder);
    Lock = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(Lock != INVALID_HANDLE_VALUE, "No lock\n");
    StringCchPrintfW(Path, _countof(Path), L"%ls\\7-1.txt", Folder);
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Done;
    WriteFile(File, L"boat", 8, &Done, NULL);
    CloseHandle(File);

    {
        Studio Window(&Screen);
        Recovery Keeper;
        Window.Resize(1280, 800, 1);
        ok(Keeper.Open(Folder), "The folder does not open\n");
        ok_int(Keeper.Restore(&Window, L"%s (recovered)"), 1);
        ok_int(Window.TabCount(), 1);
        if (Window.TabCount() == 1)
        {
            ok_hex(Window.Doc()->Flat()->Row(3)[3], 0xFF112233);
            ok_wstr(Window.At(0)->Title, L"boat (recovered)");
            ok(Window.Doc()->Modified(), "The recovered picture counts as saved\n");
        }
        ok_int(Files(L"*.lpaint", false), 2);
        ok_int(Files(L"11-1.lpaint", false), 1);
        ok_int(Files(L"7-1.*", false), 0);

        Window.AddTab(Document::Create(16, 8, L"Background", true), L"", NULL);
        Keeper.Save(&Window, 1000);
        Window.Command(CMD_FILL);
        Keeper.Save(&Window, 60999);
        ok_int(Files(L"*.lpaint", false), 2);
        Keeper.Save(&Window, 61000);
        ok_int(Files(L"*.lpaint", false), 3);
        ok_int(Files(L"*.txt", false), 2);
        Keeper.Forget(Window.At(1));
        ok_int(Files(L"*.lpaint", false), 2);
        Keeper.Forget(Window.At(0));
        ok_int(Files(L"*.lpaint", false), 1);
        ok_int(Files(L"*.lock", false), 2);
    }
    ok_int(Files(L"*.lock", false), 1);
    CloseHandle(Lock);
    {
        Studio Window(&Screen);
        Recovery Keeper;
        Window.Resize(1280, 800, 1);
        ok(Keeper.Open(Folder), "The folder does not open\n");
        ok_int(Keeper.Restore(&Window, L"%s"), 1);
        if (Window.TabCount() == 1)
            ok_hex(Window.Doc()->Flat()->Row(3)[3], 0xFF445566);
    }
    Files(L"*", true);
    RemoveDirectoryW(Folder);
}
