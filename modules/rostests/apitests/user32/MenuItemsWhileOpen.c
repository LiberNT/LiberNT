/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the selected item of an open menu whose items change
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

#define FIRST_ID 100
#define ITEM_COUNT 6

typedef enum _MENU_CHANGE
{
    NoChange,
    RemoveBefore,
    RemoveSelected,
    RemoveAfter,
    InsertBefore,
    InsertAfter,
    HiliteOther,
    HiliteOtherByPosition,
    UnhiliteSelected,
    HiliteForOther,
    HiliteSelected,
    UnhiliteOther,
    ChangeCount
} MENU_CHANGE;

static const struct
{
    const char *Name;
    UINT Chosen;
    const char *Selected;
} Expected[ChangeCount] =
{
    { "no change", 103, " 100 101 102 103" },
    { "remove an item before", 103, " 100 101 102 103" },
    { "remove the selected item", 100, " 100 101 102 100" },
    { "remove an item after", 103, " 100 101 102 103" },
    { "insert an item before", 103, " 100 101 102 103" },
    { "insert an item after", 103, " 100 101 102 103" },
    { "highlight another item", 103, " 100 101 102 104 103" },
    { "highlight another position", 103, " 100 101 102 104 103" },
    { "remove the highlight", 103, " 100 101 102 103" },
    { "highlight for another window", 103, " 100 101 102 103" },
    { "highlight the selected item", 103, " 100 101 102 103" },
    { "remove another highlight", 103, " 100 101 102 103" },
};

static HMENU Menu;
static MENU_CHANGE Change;
static UINT Selected[16];
static UINT SelectedCount;
static UINT Keys;
static BOOL Changed;
static HWND Other;
static UINT OtherSelected;

static void
ApplyChange(HWND Window)
{
    Changed = TRUE;
    switch (Change)
    {
        case RemoveBefore: RemoveMenu(Menu, 0, MF_BYPOSITION); break;
        case RemoveSelected: RemoveMenu(Menu, 2, MF_BYPOSITION); break;
        case RemoveAfter: RemoveMenu(Menu, 4, MF_BYPOSITION); break;
        case InsertBefore: InsertMenuW(Menu, 0, MF_BYPOSITION | MF_STRING, 90, L"New"); break;
        case InsertAfter: InsertMenuW(Menu, 4, MF_BYPOSITION | MF_STRING, 90, L"New"); break;
        case HiliteOther: HiliteMenuItem(Window, Menu, FIRST_ID + 4, MF_BYCOMMAND | MF_HILITE); break;
        case HiliteOtherByPosition: HiliteMenuItem(Window, Menu, 4, MF_BYPOSITION | MF_HILITE); break;
        case UnhiliteSelected: HiliteMenuItem(Window, Menu, 2, MF_BYPOSITION | MF_UNHILITE); break;
        case HiliteForOther: HiliteMenuItem(Other, Menu, 4, MF_BYPOSITION | MF_HILITE); break;
        case HiliteSelected: HiliteMenuItem(Window, Menu, 2, MF_BYPOSITION | MF_HILITE); break;
        case UnhiliteOther:
            CheckMenuItem(Menu, 4, MF_BYPOSITION | MF_CHECKED);
            HiliteMenuItem(Window, Menu, 4, MF_BYPOSITION | MF_UNHILITE);
            break;
        default: break;
    }
}

static LRESULT CALLBACK
OtherProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_MENUSELECT)
        OtherSelected++;
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static LRESULT CALLBACK
OwnerProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
        case WM_MENUSELECT:
            if ((HMENU)LParam == Menu && SelectedCount < ARRAYSIZE(Selected))
                Selected[SelectedCount++] = LOWORD(WParam);
            break;
        case WM_ENTERIDLE:
            if (Keys == 3 && !Changed)
                ApplyChange(Window);
            if (Keys < 4)
                PostMessageW(Window, WM_KEYDOWN, VK_DOWN, 1);
            else if (Keys == 4)
                PostMessageW(Window, WM_KEYDOWN, VK_RETURN, 1);
            else
                EndMenu();
            Keys++;
            break;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

START_TEST(MenuItemsWhileOpen)
{
    static const WCHAR ClassName[] = L"MenuItemsWhileOpen";
    WNDCLASSW Class = { 0 };
    WCHAR Text[16];
    char Seen[128];
    HWND Window;
    UINT Index;
    UINT Chosen;

    Class.lpfnWndProc = OwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = ClassName;
    RegisterClassW(&Class);
    Window = CreateWindowExW(0, ClassName, L"Menu", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 300, 50, 300, 200, NULL, NULL,
                             Class.hInstance, NULL);
    Other = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, Class.hInstance, NULL);
    SetWindowLongPtrW(Other, GWLP_WNDPROC, (LONG_PTR)OtherProc);
    SetForegroundWindow(Window);
    for (Change = NoChange; Change < ChangeCount; Change++)
    {
        Menu = CreatePopupMenu();
        for (Index = 0; Index < ITEM_COUNT; Index++)
        {
            wsprintfW(Text, L"Item %u", Index);
            AppendMenuW(Menu, MF_STRING, FIRST_ID + Index, Text);
        }
        SelectedCount = Keys = 0;
        Changed = FALSE;
        Chosen = TrackPopupMenu(Menu, TPM_RETURNCMD, 10, 10, 0, Window, NULL);
        Seen[0] = 0;
        for (Index = 0; Index < SelectedCount; Index++)
            sprintf(Seen + strlen(Seen), " %u", Selected[Index]);
        ok(Changed, "%s: not changed\n", Expected[Change].Name);
        ok(Chosen == Expected[Change].Chosen, "%s: chosen %u\n", Expected[Change].Name, Chosen);
        ok(strcmp(Seen, Expected[Change].Selected) == 0, "%s: selected%s\n", Expected[Change].Name, Seen);
        DestroyMenu(Menu);
    }
    ok(OtherSelected == 1, "The other window was told %u times\n", OtherSelected);

    SelectedCount = 0;
    Menu = CreatePopupMenu();
    AppendMenuW(Menu, MF_STRING, FIRST_ID, L"Item");
    HiliteMenuItem(Window, Menu, 0, MF_BYPOSITION | MF_HILITE);
    ok(GetMenuState(Menu, 0, MF_BYPOSITION) == MF_HILITE, "State 0x%x\n", GetMenuState(Menu, 0, MF_BYPOSITION));
    HiliteMenuItem(Window, Menu, 0, MF_BYPOSITION | MF_HILITE);
    HiliteMenuItem(Window, Menu, 0, MF_BYPOSITION | MF_UNHILITE);
    ok(SelectedCount == 1, "A menu that is not open told %u selections\n", SelectedCount);
    DestroyMenu(Menu);
    Menu = CreateMenu();
    AppendMenuW(Menu, MF_STRING, FIRST_ID, L"Item");
    SetMenu(Window, Menu);
    HiliteMenuItem(Window, Menu, 0, MF_BYPOSITION | MF_HILITE);
    ok(SelectedCount == 2, "A menu bar told %u selections\n", SelectedCount);
    DestroyWindow(Other);
    DestroyWindow(Window);
    UnregisterClassW(ClassName, Class.hInstance);
}
