/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which child windows RedrawWindow paints and erases at once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define LEVELS 3

static HWND s_Windows[LEVELS];
static CHAR s_Log[128];

static LRESULT CALLBACK
LogProc(HWND hwnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    PAINTSTRUCT Paint;
    CHAR Kind = 0;
    UINT i;

    for (i = 0; i < LEVELS && s_Windows[i] != hwnd; i++)
        ;
    if (Message == WM_PAINT)
        Kind = 'P';
    else if (Message == WM_NCPAINT)
        Kind = 'N';
    else if (Message == WM_ERASEBKGND)
        Kind = 'E';
    if (Kind && i < LEVELS && strlen(s_Log) + 4 < sizeof(s_Log))
        sprintf(s_Log + strlen(s_Log), "%c%u ", Kind, i);
    if (Message == WM_PAINT)
    {
        BeginPaint(hwnd, &Paint);
        EndPaint(hwnd, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(hwnd, Message, wParam, lParam);
}

static void
Flush(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

/* Update paints every invalid child unless RDW_NOCHILDREN is set, erase alone stops at a window without WS_CLIPCHILDREN */
static void
Expect(PSTR Text, UINT Clip, UINT Operation, UINT Children, UINT First, BOOL Direct, BOOL Frame)
{
    BOOL Invalid[LEVELS], NonClient[LEVELS], Reached = TRUE;
    UINT i;

    Text[0] = 0;
    for (i = 0; i < LEVELS; i++)
    {
        Invalid[i] = i >= First;
        NonClient[i] = i > First || (i == First && Frame);
    }
    for (i = 1; Direct && i < LEVELS; i++)
    {
        if (!Invalid[i - 1] || ((Clip & (1 << (i - 1))) && !(Children & RDW_ALLCHILDREN)))
            Invalid[i] = FALSE;
    }
    for (i = 0; i < LEVELS && Reached; i++)
    {
        if (Invalid[i])
        {
            if (Operation & RDW_UPDATENOW)
                sprintf(Text + strlen(Text), "P%u ", i);
            if (NonClient[i])
                sprintf(Text + strlen(Text), "N%u ", i);
            sprintf(Text + strlen(Text), "E%u ", i);
        }
        if (Children & RDW_NOCHILDREN)
            Reached = FALSE;
        else if (!(Operation & RDW_UPDATENOW) && !(Children & RDW_ALLCHILDREN))
            Reached = (Clip & (1 << i)) != 0;
    }
}

static void
TestFamily(UINT Clip)
{
    static const UINT Operations[] = { RDW_UPDATENOW, RDW_ERASENOW, RDW_UPDATENOW | RDW_ERASENOW };
    static const UINT Children[] = { 0, RDW_ALLCHILDREN, RDW_NOCHILDREN };
    CHAR Expected[64];
    UINT i, Operation, Child, Case;

    for (i = 0; i < LEVELS; i++)
    {
        s_Windows[i] = CreateWindowExW(i == 0 ? WS_EX_TOPMOST : 0, L"RedrawChildren", L"",
                                       (i == 0 ? WS_POPUP : WS_CHILD) | WS_VISIBLE |
                                           ((Clip & (1 << i)) ? WS_CLIPCHILDREN : 0),
                                       i == 0 ? 50 : 10, i == 0 ? 50 : 10, 200 >> i, 200 >> i,
                                       i == 0 ? NULL : s_Windows[i - 1], NULL, GetModuleHandleW(NULL), NULL);
        ok(s_Windows[i] != NULL, "window %u was not created, error %lu\n", i, GetLastError());
    }
    for (Operation = 0; Operation < ARRAYSIZE(Operations); Operation++)
    {
        for (Child = 0; Child < ARRAYSIZE(Children); Child++)
        {
            for (Case = 0; Case < LEVELS + 2; Case++)
            {
                UINT Direct = Case < LEVELS ? 0 : RDW_INVALIDATE | RDW_ERASE | (Case == LEVELS ? 0 : RDW_FRAME);

                Flush();
                if (!Direct)
                    RedrawWindow(s_Windows[Case], NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
                s_Log[0] = 0;
                ok(RedrawWindow(s_Windows[0], NULL, NULL, Operations[Operation] | Children[Child] | Direct),
                   "RedrawWindow failed\n");
                Expect(Expected, Clip, Operations[Operation], Children[Child], Direct ? 0 : Case, Direct != 0,
                       (Direct & RDW_FRAME) != 0);
                ok(!strcmp(s_Log, Expected), "clip %u flags 0x%x case %u: got '%s' instead of '%s'\n", Clip,
                   Operations[Operation] | Children[Child] | Direct, Case, s_Log, Expected);
            }
        }
    }
    DestroyWindow(s_Windows[0]);
    ZeroMemory(s_Windows, sizeof(s_Windows));
}

START_TEST(RedrawChildren)
{
    WNDCLASSW Class = { 0 };
    UINT Clip;

    Class.lpfnWndProc = LogProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Class.lpszClassName = L"RedrawChildren";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    for (Clip = 0; Clip < 1 << LEVELS; Clip++)
        TestFamily(Clip);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
