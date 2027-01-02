/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NtUserGetWindowCompositionAttribute through the caller's own request layout
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../win32nt.h"

typedef struct _COMPOSITION_REQUEST
{
    DWORD Attribute;
    PVOID Data;
    SIZE_T DataSize;
} COMPOSITION_REQUEST;

typedef BOOL (WINAPI *PFN_NTUSERGETWCA)(HWND, COMPOSITION_REQUEST *);

static PFN_NTUSERGETWCA pNtUserGetWindowCompositionAttribute;

static BOOL
Query(HWND hWnd, DWORD Attribute, PVOID Data, SIZE_T DataSize, PDWORD Error)
{
    COMPOSITION_REQUEST Request;
    BOOL Result;

    Request.Attribute = Attribute;
    Request.Data = Data;
    Request.DataSize = DataSize;
    SetLastError(0xdeadbeef);
    Result = pNtUserGetWindowCompositionAttribute(hWnd, &Request);
    *Error = GetLastError();
    return Result;
}

static VOID
CheckWindow(HWND hWnd, PCSTR Kind)
{
    BYTE Data[16];
    DWORD Error;
    BOOL Result;

    memset(Data, 0xcc, sizeof(Data));
    Result = Query(hWnd, 1, Data, 4, &Error);
    ok(Result && Error == 0xdeadbeef && *(DWORD *)Data == 1, "%s attribute 1: %d %lu %lu\n", Kind, Result, Error, *(DWORD *)Data);
    ok(*(DWORD *)(Data + 4) == 0xcccccccc, "%s attribute 1 wrote past 4 bytes\n", Kind);

    memset(Data, 0xcc, sizeof(Data));
    Result = Query(hWnd, 21, Data, 4, &Error);
    ok(Result && Error == 0xdeadbeef && *(DWORD *)Data == 1, "%s attribute 21: %d %lu %lu\n", Kind, Result, Error, *(DWORD *)Data);

    memset(Data, 0xcc, sizeof(Data));
    Result = Query(hWnd, 18, Data, 2, &Error);
    ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER, "%s attribute 18 size 2: %d %lu\n", Kind, Result, Error);
    ok(*(DWORD *)Data == 0xcccccccc, "%s attribute 18 size 2 wrote %08lx\n", Kind, *(DWORD *)Data);

    memset(Data, 0xcc, sizeof(Data));
    Result = Query(hWnd, 20, Data, 4, &Error);
    ok(Result && *(DWORD *)Data == 0, "%s attribute 20: %d %lu %lu\n", Kind, Result, Error, *(DWORD *)Data);
}

START_TEST(NtUserGetWindowCompositionAttribute)
{
    WNDCLASSW WndClass = { 0 };
    BYTE Data[16];
    HMODULE Win32u;
    DWORD Error;
    BOOL Result;
    HWND hWnd;

    Win32u = LoadLibraryW(L"win32u.dll");
    ok(Win32u != NULL, "win32u did not load: %lu\n", GetLastError());
    if (Win32u == NULL)
        return;
    pNtUserGetWindowCompositionAttribute = (PFN_NTUSERGETWCA)GetProcAddress(Win32u, "NtUserGetWindowCompositionAttribute");
    ok(pNtUserGetWindowCompositionAttribute != NULL, "NtUserGetWindowCompositionAttribute is missing\n");
    if (pNtUserGetWindowCompositionAttribute == NULL)
        return;

    WndClass.lpfnWndProc = DefWindowProcW;
    WndClass.hInstance = GetModuleHandleW(NULL);
    WndClass.lpszClassName = L"NtUserGetWindowCompositionAttribute";
    ok(RegisterClassW(&WndClass) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    hWnd = CreateWindowExW(0, WndClass.lpszClassName, L"Composition", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 100,
                           NULL, NULL, WndClass.hInstance, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (hWnd != NULL)
    {
        CheckWindow(hWnd, "own class");
        DestroyWindow(hWnd);

        memset(Data, 0xcc, sizeof(Data));
        Result = Query(hWnd, 18, Data, 4, &Error);
        ok(!Result && Error == ERROR_INVALID_HANDLE, "destroyed window attribute 18: %d %lu\n", Result, Error);
        Result = Query(hWnd, 1, Data, 4, &Error);
        ok(!Result && Error == ERROR_INVALID_HANDLE, "destroyed window attribute 1: %d %lu\n", Result, Error);
        ok(*(DWORD *)Data == 0xcccccccc, "destroyed window wrote %08lx\n", *(DWORD *)Data);
    }

    hWnd = CreateWindowExW(0, L"BUTTON", L"Composition", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 100, NULL, NULL,
                           WndClass.hInstance, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (hWnd != NULL)
    {
        CheckWindow(hWnd, "button");
        DestroyWindow(hWnd);
    }

    UnregisterClassW(WndClass.lpszClassName, WndClass.hInstance);
}
