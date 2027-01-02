/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Paint picture files and clipboard
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "codec.h"
#include <apitest.h>
#include <objidl.h>
#include <gdiplus.h>
#include <strsafe.h>

using namespace Paint;

static WCHAR Folder[MAX_PATH];

static bool
Close(Pixel A, Pixel B, int By)
{
    return abs((int)AlphaOf(A) - (int)AlphaOf(B)) <= By && abs((int)RedOf(A) - (int)RedOf(B)) <= By &&
           abs((int)GreenOf(A) - (int)GreenOf(B)) <= By && abs((int)BlueOf(A) - (int)BlueOf(B)) <= By;
}

static Image *
Halves(Pixel Left, Pixel Right)
{
    Image *Result = Image::Create(48, 32);

    for (int y = 0; Result && y < 32; y++)
    {
        for (int x = 0; x < 48; x++)
            Result->Row(y)[x] = x < 24 ? Left : Right;
    }
    return Result;
}

static void
TestFormats()
{
    static const struct
    {
        const wchar_t *Name;
        Pixel Right, Expected;
        int By;
    } Cases[] = {
        { L"a.png", 0xFF2060A0, 0xFF2060A0, 0 },  { L"b.png", 0x80400020, 0x80400020, 1 },
        { L"c.png", 0x00000000, 0x00000000, 0 },  { L"d.bmp", 0xFF2060A0, 0xFF2060A0, 0 },
        { L"e.bmp", 0x00000000, 0xFFFFFFFF, 0 },  { L"f.tif", 0xFF2060A0, 0xFF2060A0, 0 },
        { L"g.jpg", 0xFF2060A0, 0xFF2060A0, 6 },  { L"h.jpg", 0x00000000, 0xFFFFFFFF, 6 },
        { L"i.gif", 0xFF0000FF, 0xFF0000FF, 0 },  { L"j.lpaint", 0x80400020, 0x80400020, 0 },
        { L"k.psd", 0x80400020, 0x80400020, 0 },  { L"l.psd", 0x00000000, 0x00000000, 0 } };

    for (int i = 0; i < (int)_countof(Cases); i++)
    {
        WCHAR Path[MAX_PATH];
        Image *Picture = Halves(0xFFFF0000, Cases[i].Right);
        Document *Doc = Document::FromImage(Picture, L"Background"), *Copy = NULL;

        StringCchPrintfW(Path, _countof(Path), L"%lspaint_%ls", Folder, Cases[i].Name);
        DeleteFileW(Path);
        for (int Pass = 0; Pass < 2; Pass++)
            ok(SavePicture(Doc, Path), "%ls: save %d failed, error %lu\n", Cases[i].Name, Pass, GetLastError());
        ok_int((int)LoadPicture(Path, L"Background", &Copy), (int)LoadResult::Good);
        if (Copy)
        {
            const Image *Flat = Copy->Flat();
            ok_int(Copy->Width(), 48);
            ok_int(Copy->Height(), 32);
            ok(Close(Flat->Row(16)[8], 0xFFFF0000, Cases[i].By), "%ls: left is %08x\n", Cases[i].Name,
               Flat->Row(16)[8]);
            ok(Close(Flat->Row(16)[40], Cases[i].Expected, Cases[i].By), "%ls: right is %08x, expected %08x\n",
               Cases[i].Name, Flat->Row(16)[40], Cases[i].Expected);
        }
        delete Copy;
        delete Doc;
        DeleteFileW(Path);
    }
}

static void
TestBadFiles()
{
    static const char Garbage[] = "This is not a picture";
    WCHAR Path[MAX_PATH];
    Document *Doc = NULL;
    HANDLE File;
    DWORD Done;

    StringCchPrintfW(Path, _countof(Path), L"%lspaint_bad.png", Folder);
    DeleteFileW(Path);
    ok_int((int)LoadPicture(Path, L"Background", &Doc), (int)LoadResult::Failed);
    for (int Pass = 0; Pass < 2; Pass++)
    {
        File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "Cannot write %ls\n", Path);
        if (Pass)
            WriteFile(File, Garbage, sizeof(Garbage), &Done, NULL);
        CloseHandle(File);
        ok_int((int)LoadPicture(Path, L"Background", &Doc), (int)(Pass ? LoadResult::Failed : LoadResult::Empty));
        ok(Doc == NULL, "A bad file gave a document\n");
    }
    DeleteFileW(Path);
}

static void
TestClipboard()
{
    Image *Picture = Halves(0xFFFF0000, 0x80400020), *Copy;

    ok(CopyImage(NULL, Picture), "Cannot copy, error %lu\n", GetLastError());
    Copy = PasteClipboard(NULL);
    ok(Copy != NULL, "Cannot paste\n");
    if (Copy)
    {
        ok_int(Copy->Width, 48);
        ok_int(Copy->Height, 32);
        ok(Close(Copy->Row(5)[5], 0xFFFF0000, 0), "Left is %08x\n", Copy->Row(5)[5]);
        ok(Close(Copy->Row(5)[40], 0x80400020, 1), "Right is %08x\n", Copy->Row(5)[40]);
        Copy->Release();
    }
    Picture->Release();
}

START_TEST(pictures)
{
    Gdiplus::GdiplusStartupInput Input;
    ULONG_PTR Token = 0;

    ok_int((int)Gdiplus::GdiplusStartup(&Token, &Input, NULL), (int)Gdiplus::Ok);
    GetTempPathW(_countof(Folder), Folder);
    TestFormats();
    TestBadFiles();
    TestClipboard();
    Gdiplus::GdiplusShutdown(Token);
}
