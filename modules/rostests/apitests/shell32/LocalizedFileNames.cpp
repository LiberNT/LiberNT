/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the display names that desktop.ini gives to the items of a folder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <strsafe.h>

#define RESOURCE "@%SystemRoot%\\system32\\shell32.dll,-8964"
#define RESOURCE_INI \
    "[LocalizedFileNames]\r\n" \
    "item.txt=" RESOURCE "\r\nitem.lnk=" RESOURCE "\r\nsub=" RESOURCE "\r\n"

static const struct
{
    PCWSTR Name;
    PCWSTR Plain;
} s_Items[] =
{
    { L"item.txt", L"item.txt" },
    { L"item.lnk", L"item" },
    { L"sub", L"sub" },
};

static const struct
{
    PCSTR What;
    PCSTR Ini;
    PCSTR SubIni;
    DWORD Attributes;
    PCWSTR Names[_countof(s_Items)];
} s_Cases[] =
{
    { "resource", RESOURCE_INI, NULL,
      FILE_ATTRIBUTE_READONLY, { L"@", L"@", L"@" } },
    { "system folder", RESOURCE_INI, NULL,
      FILE_ATTRIBUTE_SYSTEM, { L"@", L"@", L"@" } },
    { "normal folder", RESOURCE_INI, NULL,
      FILE_ATTRIBUTE_NORMAL, { NULL, NULL, NULL } },
    { "text", "[LocalizedFileNames]\r\nitem.txt=Some name\r\nitem.lnk=Some.name\r\nsub=Some folder\r\n", NULL,
      FILE_ATTRIBUTE_READONLY, { L"Some name", L"Some.name", L"Some folder" } },
    { "missing resource", "[LocalizedFileNames]\r\nitem.txt=@%SystemRoot%\\system32\\shell32.dll,-64999\r\n"
      "item.lnk=@libernt-no-such-file.dll,-1\r\n", NULL,
      FILE_ATTRIBUTE_READONLY, { NULL, NULL, NULL } },
    { "other case", "[localizedfilenames]\r\nITEM.TXT=" RESOURCE
      "\r\nItem.Lnk=" RESOURCE "\r\nSUB=" RESOURCE "\r\n", NULL,
      FILE_ATTRIBUTE_READONLY, { L"@", L"@", L"@" } },
    { "no extension", "[LocalizedFileNames]\r\nitem=" RESOURCE "\r\n", NULL,
      FILE_ATTRIBUTE_READONLY, { NULL, NULL, NULL } },
    { "empty", "[LocalizedFileNames]\r\nitem.txt=\r\nitem.lnk=\r\nsub=\r\n", NULL,
      FILE_ATTRIBUTE_READONLY, { NULL, NULL, NULL } },
    { "both files", "[LocalizedFileNames]\r\nsub=Outer\r\n",
      "[.ShellClassInfo]\r\nLocalizedResourceName=" RESOURCE "\r\n",
      FILE_ATTRIBUTE_READONLY, { NULL, NULL, L"@" } },
};

static void WriteTextFile(PCWSTR Path, PCSTR Text)
{
    DWORD Written;
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed: %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteFile(File, Text, lstrlenA(Text), &Written, NULL);
    CloseHandle(File);
}

static void CheckNames(PCSTR What, PCWSTR Folder, PCWSTR Name, PCWSTR Expected)
{
    static const DWORD Flags[] =
    {
        SHGDN_NORMAL, SHGDN_INFOLDER, SHGDN_INFOLDER | SHGDN_FOREDITING, SHGDN_FORADDRESSBAR
    };
    WCHAR Path[MAX_PATH], Result[MAX_PATH];
    CComHeapPtr<ITEMIDLIST> Pidl;
    CComPtr<IShellFolder> Parent;
    PCUITEMID_CHILD Child;
    SHFILEINFOW Info = {};
    STRRET Str;
    HRESULT hr;

    PathCombineW(Path, Folder, Name);
    hr = SHParseDisplayName(Path, NULL, &Pidl, 0, NULL);
    ok(hr == S_OK, "%s: SHParseDisplayName(%ls) returned 0x%lx\n", What, Name, hr);
    if (FAILED(hr))
        return;
    hr = SHBindToParent(Pidl, IID_PPV_ARGS(&Parent), &Child);
    ok(hr == S_OK, "%s: SHBindToParent(%ls) returned 0x%lx\n", What, Name, hr);
    if (FAILED(hr))
        return;

    for (UINT i = 0; i < _countof(Flags); i++)
    {
        Result[0] = UNICODE_NULL;
        hr = Parent->GetDisplayNameOf(Child, Flags[i], &Str);
        if (SUCCEEDED(hr))
            StrRetToBufW(&Str, Child, Result, _countof(Result));
        ok(hr == S_OK && !wcscmp(Result, Expected), "%s: %ls, flags 0x%lx: hr 0x%lx, got '%ls', expected '%ls'\n",
           What, Name, Flags[i], hr, Result, Expected);
    }

    Result[0] = UNICODE_NULL;
    hr = Parent->GetDisplayNameOf(Child, SHGDN_INFOLDER | SHGDN_FORPARSING, &Str);
    if (SUCCEEDED(hr))
        StrRetToBufW(&Str, Child, Result, _countof(Result));
    ok(hr == S_OK && !wcscmp(Result, Name), "%s: %ls for parsing: hr 0x%lx, got '%ls'\n", What, Name, hr, Result);

    ok(SHGetFileInfoW(Path, 0, &Info, sizeof(Info), SHGFI_DISPLAYNAME) != 0, "%s: SHGetFileInfoW failed\n", What);
    ok(!wcscmp(Info.szDisplayName, Expected), "%s: %ls: file info has '%ls', expected '%ls'\n",
       What, Name, Info.szDisplayName, Expected);
}

START_TEST(LocalizedFileNames)
{
    WCHAR Temp[MAX_PATH], Folder[MAX_PATH], Path[MAX_PATH], Resource[MAX_PATH], Plain[MAX_PATH];
    SHELLSTATE State = {};
    HRESULT hr;

    CoInitialize(NULL);
    hr = SHLoadIndirectString(L"@%SystemRoot%\\system32\\shell32.dll,-8964", Resource, _countof(Resource), NULL);
    ok(hr == S_OK, "SHLoadIndirectString returned 0x%lx\n", hr);
    SHGetSetSettings(&State, SSF_SHOWEXTENSIONS, FALSE);
    GetTempPathW(_countof(Temp), Temp);

    for (UINT i = 0; SUCCEEDED(hr) && i < _countof(s_Cases); i++)
    {
        StringCchPrintfW(Folder, _countof(Folder), L"%slfn%lx_%lx_%u", Temp, GetCurrentProcessId(), GetTickCount(), i);
        ok(CreateDirectoryW(Folder, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());
        WriteTextFile(PathCombineW(Path, Folder, L"item.txt"), "x");
        WriteTextFile(PathCombineW(Path, Folder, L"item.lnk"), "x");
        WriteTextFile(PathCombineW(Path, Folder, L"desktop.ini"), s_Cases[i].Ini);
        CreateDirectoryW(PathCombineW(Path, Folder, L"sub"), NULL);
        if (s_Cases[i].SubIni)
        {
            WriteTextFile(PathCombineW(Path, Folder, L"sub\\desktop.ini"), s_Cases[i].SubIni);
            SetFileAttributesW(PathCombineW(Path, Folder, L"sub"), FILE_ATTRIBUTE_READONLY);
        }
        SetFileAttributesW(Folder, s_Cases[i].Attributes);

        for (UINT j = 0; j < _countof(s_Items); j++)
        {
            PCWSTR Expected = s_Cases[i].Names[j];

            if (!Expected)
            {
                StringCchCopyW(Plain, _countof(Plain), s_Items[j].Plain);
                if (!State.fShowExtensions)
                    PathRemoveExtensionW(Plain);
                Expected = Plain;
            }
            else if (Expected[0] == L'@')
            {
                Expected = Resource;
            }
            CheckNames(s_Cases[i].What, Folder, s_Items[j].Name, Expected);
        }

        SetFileAttributesW(Folder, FILE_ATTRIBUTE_NORMAL);
        SetFileAttributesW(PathCombineW(Path, Folder, L"sub"), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(PathCombineW(Path, Folder, L"sub\\desktop.ini"));
        RemoveDirectoryW(PathCombineW(Path, Folder, L"sub"));
        DeleteFileW(PathCombineW(Path, Folder, L"desktop.ini"));
        DeleteFileW(PathCombineW(Path, Folder, L"item.lnk"));
        DeleteFileW(PathCombineW(Path, Folder, L"item.txt"));
        ok(RemoveDirectoryW(Folder), "RemoveDirectoryW failed: %lu\n", GetLastError());
    }
    CoUninitialize();
}
