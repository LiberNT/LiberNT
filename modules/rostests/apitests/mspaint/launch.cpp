/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Open a layered picture in mspaint.exe and copy it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "layerfile.h"
#include "resource.h"
#include <apitest.h>
#include <windows.h>
#include <strsafe.h>

using namespace Paint;

static BOOL CALLBACK
FindMain(HWND Window, LPARAM Param)
{
    if (IsWindowVisible(Window) && !GetWindow(Window, GW_OWNER))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

static Pixel
ClipboardPixel(int *Width, int *Height)
{
    HANDLE Data;
    Pixel Result = 0;

    *Width = *Height = 0;
    if (!OpenClipboard(NULL))
        return 0;
    if ((Data = GetClipboardData(CF_DIBV5)))
    {
        const BITMAPV5HEADER *Header = (const BITMAPV5HEADER *)GlobalLock(Data);
        *Width = Header->bV5Width;
        *Height = Header->bV5Height;
        if (Header->bV5BitCount == 32)
            Result = *(const Pixel *)((const BYTE *)Header + Header->bV5Size);
        GlobalUnlock(Data);
    }
    CloseClipboard();
    return Result;
}

static COLORREF
WindowPixel(HWND Window, int X, int Y)
{
    int Dpi = GetDpiForWindow(Window);
    HDC Dc = GetDC(Window);
    COLORREF Color = GetPixel(Dc, MulDiv(X, Dpi, 96), MulDiv(Y, Dpi, 96));

    ReleaseDC(Window, Dc);
    return Color;
}

START_TEST(launch)
{
    WCHAR Folder[MAX_PATH], File[MAX_PATH], Program[MAX_PATH], Command[2 * MAX_PATH + 8];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    Document *Doc = Document::Create(24, 16, L"Background", true);
    List<uint8_t> Bytes;
    HWND Main = NULL;
    HANDLE Handle;
    DWORD Done;
    DWORD_PTR Result;
    int Width, Height;
    Pixel Color;

    GetSystemDirectoryW(Program, _countof(Program));
    StringCchCatW(Program, _countof(Program), L"\\mspaint.exe");
    if (GetFileAttributesW(Program) == INVALID_FILE_ATTRIBUTES)
    {
        skip("There is no %ls\n", Program);
        delete Doc;
        return;
    }
    Doc->Fill(0xFF80C0FF, NULL);
    Doc->AddLayer(L"Shade", NULL);
    Doc->Fill(0xFF808080, NULL);
    Doc->SetLayerBlend(1, Blend::Multiply);
    SaveLayers(Doc, &Bytes);
    GetTempPathW(_countof(Folder), Folder);
    StringCchPrintfW(File, _countof(File), L"%lslayers.lpaint", Folder);
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE && WriteFile(Handle, Bytes.Data(), Bytes.Count(), &Done, NULL),
       "Cannot write %ls\n", File);
    CloseHandle(Handle);

    if (OpenClipboard(NULL))
    {
        EmptyClipboard();
        CloseClipboard();
    }
    StringCchPrintfW(Command, _countof(Command), L"\"%ls\" \"%ls\"", Program, File);
    if (!CreateProcessW(Program, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "Cannot start %ls: %lu\n", Program, GetLastError());
        delete Doc;
        return;
    }
    ok_long(WaitForInputIdle(Process.hProcess, 10000), 0);
    EnumThreadWindows(Process.dwThreadId, FindMain, (LPARAM)&Main);
    ok(Main != NULL, "Paint shows no window\n");
    if (Main)
    {
        UpdateWindow(Main);
        ok_hex(WindowPixel(Main, 4, 500), RGB(0x2B, 0x2A, 0x28));
        ok_hex(WindowPixel(Main, 112, 130), RGB(0x1D, 0x1C, 0x1B));
        ok_hex(WindowPixel(Main, 61, 214), RGB(0xF0, 0xA3, 0x5E));
        ok(SendMessageTimeoutW(Main, WM_COMMAND, CMD_COPY_MERGED, 0, SMTO_NORMAL, 10000, &Result) != 0,
           "Paint does not answer\n");
        Color = ClipboardPixel(&Width, &Height);
        ok_int(Width, 24);
        ok_int(Height, 16);
        ok_hex(Color, Doc->Flat()->Data[0]);
        SendMessageTimeoutW(Main, WM_CLOSE, 0, 0, SMTO_NORMAL, 10000, &Result);
    }
    if (WaitForSingleObject(Process.hProcess, 10000) != WAIT_OBJECT_0)
    {
        ok(0, "Paint does not close\n");
        TerminateProcess(Process.hProcess, 0);
        WaitForSingleObject(Process.hProcess, INFINITE);
    }
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    DeleteFileW(File);
    delete Doc;
}
