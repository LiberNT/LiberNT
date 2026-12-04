/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a console window shows new output within 50 ms while a program keeps writing
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <wingdi.h>
#include <winuser.h>
#include <stdio.h>

#define MEASURE_MS 4000
#define STRIP_WIDTH 256
#define STRIP_HEIGHT 32
#define SAMPLE_MS 50
#define MIN_CHANGED_PERCENT 90

static volatile LONG StopWriting;

static DWORD WINAPI WriteLines(PVOID Parameter)
{
    HANDLE Output = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                OPEN_EXISTING, 0, NULL);
    CHAR Line[96];
    DWORD Written, Number = 0;
    if (Output == INVALID_HANDLE_VALUE)
        return GetLastError();
    while (!InterlockedCompareExchange(&StopWriting, 0, 0))
    {
        int Length = sprintf(Line, "line %08lu abcdefghijklmnopqrstuvwxyz 0123456789\r\n", ++Number);
        WriteConsoleA(Output, Line, Length, &Written, NULL);
    }
    CloseHandle(Output);
    return 0;
}

static UINT32 StripHash(HDC Screen, HDC Memory, const DWORD *Bits, LONG Left, LONG Top)
{
    UINT32 Hash = 2166136261u, i;
    BitBlt(Memory, 0, 0, STRIP_WIDTH, STRIP_HEIGHT, Screen, Left, Top, SRCCOPY);
    GdiFlush();
    for (i = 0; i < STRIP_WIDTH * STRIP_HEIGHT; ++i)
        Hash = (Hash ^ Bits[i]) * 16777619u;
    return Hash;
}

/* Windows 11 shows new output in every 50 ms of continuous writing, even on one processor */
START_TEST(ConsoleRepaintRate)
{
    HWND Window = GetConsoleWindow();
    BITMAPINFO Info = {0};
    HDC Screen, Memory;
    HBITMAP Bitmap;
    DWORD *Bits = NULL, Start, Next, Samples = 0, Changes = 0;
    UINT32 Previous;
    HANDLE Thread;
    RECT Client;

    if (!Window || !IsWindowVisible(Window))
    {
        skip("The test does not run in a visible console window\n");
        return;
    }
    SetForegroundWindow(Window);
    Sleep(300);
    GetClientRect(Window, &Client);
    MapWindowPoints(Window, NULL, (POINT *)&Client, 2);
    if (Client.right - Client.left < STRIP_WIDTH || Client.bottom - Client.top < STRIP_HEIGHT * 2)
    {
        skip("The console window is too small\n");
        return;
    }

    Screen = GetDC(NULL);
    Memory = CreateCompatibleDC(Screen);
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = STRIP_WIDTH;
    Info.bmiHeader.biHeight = -STRIP_HEIGHT;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Bitmap = CreateDIBSection(Screen, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(Screen && Memory && Bitmap && Bits, "cannot capture the screen\n");
    if (!Screen || !Memory || !Bitmap || !Bits)
        return;
    SelectObject(Memory, Bitmap);

    StopWriting = 0;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    Thread = CreateThread(NULL, 0, WriteLines, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Thread)
        return;
    Sleep(500);
    Previous = StripHash(Screen, Memory, Bits, Client.left, Client.bottom - STRIP_HEIGHT);
    Start = Next = GetTickCount();
    while (GetTickCount() - Start < MEASURE_MS)
    {
        UINT32 Hash;
        LONG Wait;
        Next += SAMPLE_MS;
        Wait = (LONG)(Next - GetTickCount());
        if (Wait > 0)
            Sleep(Wait);
        Hash = StripHash(Screen, Memory, Bits, Client.left, Client.bottom - STRIP_HEIGHT);
        ++Samples;
        if (Hash != Previous)
            ++Changes;
        Previous = Hash;
    }
    InterlockedExchange(&StopWriting, 1);
    WaitForSingleObject(Thread, 10000);
    CloseHandle(Thread);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);

    trace("%lu samples, %lu changes in %u ms\n", Samples, Changes, MEASURE_MS);
    ok(Samples >= MEASURE_MS / SAMPLE_MS / 2, "only %lu screen samples in %u ms\n", Samples, MEASURE_MS);
    ok(Samples && Changes * 100 / Samples >= MIN_CHANGED_PERCENT, "the window showed new output in %lu of %lu %u ms intervals\n",
       Changes, Samples, SAMPLE_MS);

    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}
