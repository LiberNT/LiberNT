/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a console window answers and shows new output while programs keep writing
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <wingdi.h>
#include <winuser.h>
#include <stdio.h>

#define STRIP_WIDTH 256
#define STRIP_HEIGHT 32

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

#define FLOOD_WRITERS 4
#define HANG_GUARD_MS 10000

static volatile LONG LinesWritten;

static DWORD WINAPI FloodLines(PVOID Parameter)
{
    HANDLE Output = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                OPEN_EXISTING, 0, NULL);
    CHAR Line[96];
    DWORD Written;
    LONG Number;
    if (Output == INVALID_HANDLE_VALUE)
        return GetLastError();
    while (!InterlockedCompareExchange(&StopWriting, 0, 0))
    {
        Number = InterlockedIncrement(&LinesWritten);
        WriteConsoleA(Output, Line, sprintf(Line, "flood %08ld abcdefghijklmnopqrstuvwxyz 0123456789\r\n", Number), &Written, NULL);
    }
    CloseHandle(Output);
    return 0;
}

/* The console window keeps answering messages while programs write to it without pause */
static void TestWindowAnswersDuringFlood(HWND Window)
{
    HANDLE Threads[FLOOD_WRITERS];
    DWORD_PTR Result = 0;
    ULONGLONG Deadline;
    LRESULT Answered;
    ULONG Index, Started = 0;

    StopWriting = 0;
    LinesWritten = 0;
    for (Index = 0; Index < FLOOD_WRITERS; ++Index)
    {
        Threads[Started] = CreateThread(NULL, 0, FloodLines, NULL, 0, NULL);
        ok(Threads[Started] != NULL, "CreateThread failed with %lu\n", GetLastError());
        if (Threads[Started])
            ++Started;
    }

    /* The flood is under way once every writer has had lines through */
    Deadline = GetTickCount64() + HANG_GUARD_MS;
    while (InterlockedCompareExchange(&LinesWritten, 0, 0) < 64 * FLOOD_WRITERS && GetTickCount64() < Deadline)
        Sleep(1);
    ok(LinesWritten >= 64 * FLOOD_WRITERS, "the writers got only %ld lines through\n", LinesWritten);

    Answered = SendMessageTimeoutW(Window, WM_NULL, 0, 0, SMTO_NORMAL, HANG_GUARD_MS, &Result);
    ok(Answered != 0, "the console window did not answer while the output kept coming, error %lu\n", GetLastError());

    InterlockedExchange(&StopWriting, 1);
    for (Index = 0; Index < Started; ++Index)
    {
        ok(WaitForSingleObject(Threads[Index], HANG_GUARD_MS) == WAIT_OBJECT_0, "a writer did not stop\n");
        CloseHandle(Threads[Index]);
    }
}

START_TEST(ConsoleRepaintRate)
{
    HWND Window = GetConsoleWindow();
    BITMAPINFO Info = {0};
    HDC Screen, Memory;
    HBITMAP Bitmap;
    DWORD *Bits = NULL;
    ULONGLONG Deadline;
    UINT32 Previous;
    HANDLE Thread;
    RECT Client;
    BOOL Changed = FALSE;

    if (!Window)
    {
        skip("The test does not run in a console window\n");
        return;
    }
    TestWindowAnswersDuringFlood(Window);

    if (!IsWindowVisible(Window))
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

    /* New output reaches the window while a program keeps writing */
    Previous = StripHash(Screen, Memory, Bits, Client.left, Client.bottom - STRIP_HEIGHT);
    StopWriting = 0;
    Thread = CreateThread(NULL, 0, WriteLines, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Thread)
        return;
    Deadline = GetTickCount64() + HANG_GUARD_MS;
    while (!Changed && GetTickCount64() < Deadline)
    {
        Sleep(10);
        Changed = StripHash(Screen, Memory, Bits, Client.left, Client.bottom - STRIP_HEIGHT) != Previous;
    }
    ok(Changed, "the window never showed the new output\n");
    /* TODO: repaint rate needs a non-timing check */
    InterlockedExchange(&StopWriting, 1);
    WaitForSingleObject(Thread, HANG_GUARD_MS);
    CloseHandle(Thread);

    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}
