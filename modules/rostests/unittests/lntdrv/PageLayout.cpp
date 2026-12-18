/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The install page of the driver installer starts at its top
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include "resource.h"

#define INSTALL_SUBTITLE_ID 2013

static INT_PTR CALLBACK
PageProc(HWND, UINT, WPARAM, LPARAM)
{
    return FALSE;
}

START_TEST(PageLayout)
{
    static const LANGID Languages[] =
    {
        MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US),
        MAKELANGID(LANG_FRENCH, SUBLANG_NEUTRAL),
        MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT),
        MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED),
    };
    WCHAR Path[MAX_PATH];
    HMODULE Module;
    HWND Parent;

    GetSystemDirectoryW(Path, MAX_PATH);
    lstrcatW(Path, L"\\lntdrv.exe");
    Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    ok(Module != NULL, "LoadLibraryExW(%ls) failed with %lu\n", Path, GetLastError());
    if (!Module)
        return;

    Parent = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 640, 480, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    for (LANGID Language : Languages)
    {
        HRSRC Resource = FindResourceExW(Module, RT_DIALOG, MAKEINTRESOURCEW(IDD_PROGRESS), Language);
        HGLOBAL Data = Resource ? LoadResource(Module, Resource) : NULL;
        HWND Page;
        RECT Text;

        ok(Data != NULL, "%04x: no install page template\n", Language);
        if (!Data)
            continue;
        Page = CreateDialogIndirectParamW(Module, (LPCDLGTEMPLATEW)LockResource(Data), Parent, PageProc, 0);
        ok(Page != NULL, "%04x: CreateDialogIndirectParamW failed with %lu\n", Language, GetLastError());
        if (!Page)
            continue;
        GetWindowRect(GetDlgItem(Page, IDC_PROGRESS_TEXT), &Text);
        MapWindowPoints(HWND_DESKTOP, Page, (LPPOINT)&Text, 2);
        ok(Text.top == 0, "%04x: the install status starts %ld pixels below the top of its page\n",
           Language, Text.top);
        DestroyWindow(Page);

        WORD Length = 0;
        Resource = FindResourceExW(Module, RT_STRING, MAKEINTRESOURCEW(INSTALL_SUBTITLE_ID / 16 + 1), Language);
        ok(Resource != NULL, "%04x: no string block for the page texts\n", Language);
        if (Resource)
        {
            const WORD *Strings = (const WORD *)LockResource(LoadResource(Module, Resource));
            for (UINT Index = 0; Strings && Index < INSTALL_SUBTITLE_ID % 16; Index++)
                Strings += 1 + Strings[0];
            Length = Strings ? Strings[0] : 0;
        }
        ok(Length == 0, "%04x: the install page still has a subtitle of %u characters\n", Language, Length);
    }
    DestroyWindow(Parent);
    FreeLibrary(Module);
}
