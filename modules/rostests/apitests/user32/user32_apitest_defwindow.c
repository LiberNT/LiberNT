/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Program that reports where its default windows are for the DefaultWindowMonitor test
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <windows.h>
#include "defwindow.h"

static HWND
CreateAt(LONG X, LONG Width, DWORD Style)
{
    return CreateWindowExW(0, L"static", L"DefaultWindowMonitor", Style, X, 0, Width, HEIGHT, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
}

int WINAPI
wWinMain(HINSTANCE Instance, HINSTANCE Previous, PWSTR CommandLine, int Show)
{
    HANDLE Section = OpenFileMappingW(FILE_MAP_WRITE, FALSE, SHARED_NAME);
    PLACES *Places = Section ? MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, sizeof(*Places)) : NULL;
    STARTUPINFOW Startup;
    ULONG Index;

    if (Places == NULL)
        return 1;
    GetStartupInfoW(&Startup);
    Places->Flags = Startup.dwFlags;
    Places->Monitor = (HMONITOR)Startup.hStdOutput;
    if (Startup.dwFlags & STARTF_USEPOSITION)
        GetWindowRect(CreateAt(CW_USEDEFAULT, WIDTH, WS_OVERLAPPEDWINDOW), &Places->Placed);
    for (Index = 0; Index < CASCADE; Index++)
        GetWindowRect(CreateAt(CW_USEDEFAULT, WIDTH, WS_OVERLAPPEDWINDOW), &Places->Cascade[Index]);
    GetWindowRect(CreateAt(CW_USEDEFAULT, 8000, WS_OVERLAPPEDWINDOW), &Places->Wide);
    GetWindowRect(CreateAt(CW_USEDEFAULT, WIDTH, WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_MAXIMIZE), &Places->Maximized);
    return 0;
}
