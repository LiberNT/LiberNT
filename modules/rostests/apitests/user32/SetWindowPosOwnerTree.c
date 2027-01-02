/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test how SetWindowPos lays out the whole owner tree of a window
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include "ownertree_cases.h"

static const char Names[] = "OABCPQ";
static HWND Windows[W_COUNT];
static HWND hwndActive;
static BOOL Logging;
static char Log[512];

static int
WindowIndex(HWND hWnd)
{
    int i;

    for (i = 0; i < W_COUNT; i++)
    {
        if (hWnd && Windows[i] == hWnd)
            return i;
    }
    return -1;
}

static void
Append(const char *Text)
{
    if (strlen(Log) + strlen(Text) + 2 < sizeof(Log))
    {
        if (Log[0])
            strcat(Log, " ");
        strcat(Log, Text);
    }
}

static LRESULT CALLBACK
OwnerTreeWndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    int Index = WindowIndex(hWnd);

    if (Logging && Index >= 0 && (Msg == WM_WINDOWPOSCHANGING || Msg == WM_WINDOWPOSCHANGED))
    {
        WINDOWPOS *Pos = (WINDOWPOS *)lParam;
        char Text[16];

        if (Msg == WM_WINDOWPOSCHANGED)
        {
            sprintf(Text, "%c!", Names[Index]);
        }
        else
        {
            int After = WindowIndex(Pos->hwndInsertAfter);
            char AfterName = After >= 0 ? Names[After] : '?';

            if (Pos->hwndInsertAfter == HWND_BOTTOM)
                sprintf(Text, "%c>BOTTOM", Names[Index]);
            else
                sprintf(Text, "%c>%c", Names[Index], AfterName);
            if (Pos->flags & SWP_NOZORDER)
                strcat(Text, "/nz");
        }
        Append(Text);
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static void
FlushMessages(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static void
GetZOrder(char *Buffer)
{
    HWND hWnd;
    int Index, Length = 0;

    for (hWnd = GetTopWindow(NULL); hWnd; hWnd = GetWindow(hWnd, GW_HWNDNEXT))
    {
        Index = WindowIndex(hWnd);
        if (Index >= 0 && !(GetWindowLongPtrW(hWnd, GWL_EXSTYLE) & WS_EX_TOPMOST))
            Buffer[Length++] = Names[Index];
    }
    Buffer[Length] = 0;
}

static void
DestroyTree(void)
{
    int i;

    for (i = W_COUNT - 1; i >= 0; i--)
    {
        if (Windows[i])
            DestroyWindow(Windows[i]);
        Windows[i] = NULL;
    }
    FlushMessages();
}

static HWND
CreateTreeWindow(int Index, HWND hwndOwner)
{
    HWND hWnd = CreateWindowExW(0, L"SetWindowPosOwnerTree", L"tree", WS_OVERLAPPEDWINDOW,
                                20 + 60 * Index, 60 + 20 * Index, 160, 120, hwndOwner, NULL, NULL, NULL);

    ShowWindow(hWnd, SW_SHOWNA);
    return hWnd;
}

static void
Arrange(const char *Spec)
{
    int i;

    for (i = (int)strlen(Spec) - 1; i >= 0; i--)
    {
        SetWindowPos(Windows[strchr(Names, Spec[i]) - Names], HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
}

static BOOL
SetupTree(const OWNER_TREE_CASE *Case)
{
    HWND hwndWant;

    DestroyTree();
    Windows[W_O] = CreateTreeWindow(W_O, NULL);
    if (strchr(Case->Spec, 'A'))
        Windows[W_A] = CreateTreeWindow(W_A, Windows[W_O]);
    if (strchr(Case->Spec, 'B'))
        Windows[W_B] = CreateTreeWindow(W_B, Windows[W_O]);
    if (strchr(Case->Spec, 'C'))
        Windows[W_C] = CreateTreeWindow(W_C, Windows[W_A]);
    Windows[W_P] = CreateTreeWindow(W_P, NULL);
    if (strchr(Case->Spec, 'Q'))
        Windows[W_Q] = CreateTreeWindow(W_Q, NULL);
    Arrange(Case->Spec);

    hwndWant = Case->Active == '-' ? hwndActive : Windows[strchr(Names, Case->Active) - Names];
    SetForegroundWindow(hwndWant);
    SetActiveWindow(hwndWant);
    if (Case->Active != '-')
        Arrange(Case->Spec);
    FlushMessages();
    return GetActiveWindow() == hwndWant && (Case->Active == '-' || GetForegroundWindow() == hwndWant);
}

static void
RunCase(const OWNER_TREE_CASE *Case)
{
    char Before[W_COUNT + 1], After[W_COUNT + 1];
    HWND hwndAfter;

    if (!SetupTree(Case))
    {
        skip("%c %s %c op %d: the window could not be activated\n", Case->Active, Case->Spec, Case->Target, Case->Op);
        return;
    }
    GetZOrder(Before);
    if (strcmp(Before, Case->Spec))
    {
        skip("%c %s %c op %d: the setup gave %s\n", Case->Active, Case->Spec, Case->Target, Case->Op, Before);
        return;
    }

    switch (Case->Op)
    {
        case OP_NOTOPMOST: hwndAfter = HWND_NOTOPMOST; break;
        case OP_TOP: hwndAfter = HWND_TOP; break;
        case OP_BOTTOM: hwndAfter = HWND_BOTTOM; break;
        case OP_AFTER_P: hwndAfter = Windows[W_P]; break;
        case OP_AFTER_Q: hwndAfter = Windows[W_Q]; break;
        case OP_AFTER_O: hwndAfter = Windows[W_O]; break;
        case OP_AFTER_A: hwndAfter = Windows[W_A]; break;
        case OP_AFTER_B: hwndAfter = Windows[W_B]; break;
        default: hwndAfter = Windows[W_C]; break;
    }

    Log[0] = 0;
    Logging = TRUE;
    SetWindowPos(Windows[strchr(Names, Case->Target) - Names], hwndAfter, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    FlushMessages();
    Logging = FALSE;

    GetZOrder(After);
    ok(!strcmp(After, Case->ZOrder), "%c %s %c op %d: z-order %s, expected %s\n",
       Case->Active, Case->Spec, Case->Target, Case->Op, After, Case->ZOrder);
    ok(!strcmp(Log, Case->Messages), "%c %s %c op %d: messages \"%s\", expected \"%s\"\n",
       Case->Active, Case->Spec, Case->Target, Case->Op, Log, Case->Messages);
}

START_TEST(SetWindowPosOwnerTree)
{
    WNDCLASSW Class = { 0 };
    UINT i;

    Class.lpfnWndProc = OwnerTreeWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"SetWindowPosOwnerTree";
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    RegisterClassW(&Class);

    hwndActive = CreateWindowExW(WS_EX_TOPMOST, L"SetWindowPosOwnerTree", L"active", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                 700, 400, 160, 120, NULL, NULL, NULL, NULL);
    ok(hwndActive != NULL, "CreateWindowEx failed, error %lu\n", GetLastError());
    if (!hwndActive)
        return;

    for (i = 0; i < _countof(Cases); i++)
        RunCase(&Cases[i]);

    DestroyTree();
    DestroyWindow(hwndActive);
    UnregisterClassW(L"SetWindowPosOwnerTree", GetModuleHandleW(NULL));
}
