/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which parent messages common controls send to paint their background
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <msgtrace.h>

static WNDPROC OldChildProc;

static LRESULT CALLBACK
ParentProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    RECT Rect;
    HBRUSH Brush;

    if (Msg == WM_ERASEBKGND || Msg == WM_PRINTCLIENT ||
        (Msg >= WM_CTLCOLORMSGBOX && Msg <= WM_CTLCOLORSTATIC))
    {
        RECORD_MESSAGE(0, Msg, SENT, 0, 0);
    }

    if (Msg == WM_ERASEBKGND)
    {
        Brush = CreateSolidBrush(RGB(255, 0, 0));
        GetClientRect(hWnd, &Rect);
        FillRect((HDC)wParam, &Rect, Brush);
        DeleteObject(Brush);
        return 1;
    }
    if (Msg >= WM_CTLCOLORMSGBOX && Msg <= WM_CTLCOLORSTATIC)
        return (LRESULT)GetStockObject(GRAY_BRUSH);

    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static LRESULT CALLBACK
ChildProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    LRESULT Result;

    if (Msg == WM_ERASEBKGND || Msg == WM_PAINT)
        RECORD_MESSAGE(1, Msg, SENT, 0, 0);
    Result = CallWindowProcW(OldChildProc, hWnd, Msg, wParam, lParam);
    if (Msg == WM_ERASEBKGND || Msg == WM_PAINT)
        RECORD_MESSAGE(1, Msg, SENT_RET, 0, 0);
    return Result;
}

static void
Flush(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static HWND
CreateChild(HWND Parent, PCWSTR ClassName, DWORD Style, BOOL Unthemed)
{
    HWND Child;

    Child = CreateWindowW(ClassName, L"    ", WS_CHILD | WS_VISIBLE | Style,
                          0, 0, 50, 100, Parent, NULL, NULL, NULL);
    ok(Child != NULL, "CreateWindowW(%ls) failed, error %lu\n", ClassName, GetLastError());
    if (!Child)
        return NULL;
    if (Unthemed)
        ok(SetWindowTheme(Child, L"", L"") == S_OK, "SetWindowTheme failed\n");
    Flush();
    OldChildProc = (WNDPROC)SetWindowLongPtrW(Child, GWLP_WNDPROC, (LONG_PTR)ChildProc);
    EMPTY_CACHE();
    RedrawWindow(Child, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ERASENOW | RDW_FRAME);
    return Child;
}

static MSG_ENTRY ChildOnly[] =
{
    {1, WM_PAINT},
    {1, WM_ERASEBKGND},
    {1, WM_ERASEBKGND, SENT_RET},
    {1, WM_PAINT, SENT_RET},
    {0, 0}
};

static MSG_ENTRY ParentBackgroundInPaint[] =
{
    {1, WM_PAINT},
    {1, WM_ERASEBKGND},
    {1, WM_ERASEBKGND, SENT_RET},
    {0, WM_ERASEBKGND},
    {0, WM_PRINTCLIENT},
    {1, WM_PAINT, SENT_RET},
    {0, 0}
};

static MSG_ENTRY ParentEraseInPaint[] =
{
    {1, WM_PAINT},
    {1, WM_ERASEBKGND},
    {1, WM_ERASEBKGND, SENT_RET},
    {0, WM_ERASEBKGND},
    {1, WM_PAINT, SENT_RET},
    {0, 0}
};

static MSG_ENTRY ListBoxPaint[] =
{
    {1, WM_PAINT},
    {1, WM_ERASEBKGND},
    {0, WM_CTLCOLORLISTBOX},
    {1, WM_ERASEBKGND, SENT_RET},
    {0, WM_CTLCOLORLISTBOX},
    {1, WM_PAINT, SENT_RET},
    {0, 0}
};

static MSG_ENTRY ComboBoxPaint[] =
{
    {1, WM_PAINT},
    {1, WM_ERASEBKGND},
    {1, WM_ERASEBKGND, SENT_RET},
    {0, WM_ERASEBKGND},
    {0, WM_PRINTCLIENT},
    {0, WM_CTLCOLOREDIT},
    {1, WM_PAINT, SENT_RET},
    {0, WM_CTLCOLORLISTBOX},
    {0, WM_CTLCOLORLISTBOX},
    {0, WM_CTLCOLOREDIT},
    {0, 0}
};

static MSG_ENTRY PushBoxThemed[] =
{
    {1, WM_PAINT},
    {1, WM_ERASEBKGND},
    {1, WM_ERASEBKGND, SENT_RET},
    {0, WM_ERASEBKGND},
    {0, WM_PRINTCLIENT},
    {0, WM_CTLCOLORSTATIC},
    {1, WM_PAINT, SENT_RET},
    {0, 0}
};

static MSG_ENTRY PushBoxClassic[] =
{
    {1, WM_PAINT},
    {1, WM_ERASEBKGND},
    {1, WM_ERASEBKGND, SENT_RET},
    {0, WM_CTLCOLORSTATIC},
    {1, WM_PAINT, SENT_RET},
    {0, 0}
};

typedef struct _BACKGROUND_CASE
{
    PCWSTR ClassName;
    DWORD Style;
    BOOL Unthemed;
    MSG_ENTRY *Expected;
    COLORREF Pixel;
} BACKGROUND_CASE;

static BACKGROUND_CASE Cases[] =
{
    {HOTKEY_CLASSW, 0, FALSE, ChildOnly, 0xffffff},
    {HOTKEY_CLASSW, 0, TRUE, ChildOnly, 0xffffff},
    {DATETIMEPICK_CLASSW, 0, FALSE, ParentBackgroundInPaint, CLR_INVALID},
    {DATETIMEPICK_CLASSW, 0, TRUE, ChildOnly, CLR_INVALID},
    {ANIMATE_CLASSW, 0, FALSE, ChildOnly, 0xff},
    {ANIMATE_CLASSW, 0, TRUE, ChildOnly, 0xff},
    {TOOLBARCLASSNAMEW, 0, FALSE, ChildOnly, 0xf0f0f0},
    {TOOLBARCLASSNAMEW, TBSTYLE_FLAT, FALSE, ParentEraseInPaint, 0xff},
    {TOOLBARCLASSNAMEW, 0, TRUE, ChildOnly, 0xf0f0f0},
    {WC_LISTBOXW, 0, FALSE, ListBoxPaint, 0x808080},
    {WC_LISTBOXW, 0, TRUE, ListBoxPaint, 0x808080},
    {WC_COMBOBOXW, 0, FALSE, ComboBoxPaint, 0x808080},
    {WC_BUTTONW, BS_PUSHBOX, FALSE, PushBoxThemed, 0x808080},
    {WC_BUTTONW, BS_PUSHBOX, TRUE, PushBoxClassic, 0x808080},
};

static COLORREF
ChildPixel(HWND Child, int x, int y)
{
    HDC Dc;
    COLORREF Color;

    Dc = GetDC(Child);
    Color = GetPixel(Dc, x, y);
    ReleaseDC(Child, Dc);
    return Color;
}

static BOOL
SameContent(HWND First, HWND Second)
{
    HDC FirstDc, SecondDc;
    BOOL Same = TRUE;
    int x, y;

    FirstDc = GetDC(First);
    SecondDc = GetDC(Second);
    for (y = 0; y < 100 && Same; y++)
    {
        for (x = 0; x < 50; x++)
        {
            if (GetPixel(FirstDc, x, y) != GetPixel(SecondDc, x, y))
            {
                Same = FALSE;
                break;
            }
        }
    }
    ReleaseDC(Second, SecondDc);
    ReleaseDC(First, FirstDc);
    return Same;
}

static HWND
CreateLook(int x, DWORD Style, BOOL Unthemed, WPARAM State, BOOL Disabled)
{
    HWND Parent, Child;

    Parent = CreateWindowW(L"BackgroundParent", L"", WS_POPUP | WS_VISIBLE, x, 210, 60, 100, NULL, NULL, NULL, NULL);
    Child = CreateWindowW(WC_BUTTONW, L"    ", WS_CHILD | WS_VISIBLE | Style, 0, 0, 50, 100, Parent, NULL, NULL, NULL);
    if (Unthemed)
        SetWindowTheme(Child, L"", L"");
    if (State)
        SendMessageW(Child, BM_SETCHECK, State, 0);
    if (Disabled)
        EnableWindow(Child, FALSE);
    Flush();
    RedrawWindow(Child, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ERASENOW | RDW_FRAME);
    return Child;
}

static void
TestPushBoxLook(BOOL Unthemed)
{
    static const struct
    {
        DWORD Style;
        WPARAM State;
        BOOL Disabled;
    } Candidates[] =
    {
        {BS_RADIOBUTTON, 0, FALSE},
        {BS_RADIOBUTTON, BST_CHECKED, FALSE},
        {BS_CHECKBOX, 0, FALSE},
        {BS_CHECKBOX, BST_CHECKED, FALSE},
        {BS_3STATE, BST_INDETERMINATE, FALSE},
        {BS_RADIOBUTTON, 0, TRUE},
        {BS_CHECKBOX, 0, TRUE},
    };
    HWND PushBox, Other;
    ULONG i;

    PushBox = CreateLook(100, BS_PUSHBOX, Unthemed, 0, FALSE);

    Other = CreateLook(170, BS_PUSHBOX, Unthemed, BST_CHECKED, FALSE);
    ok(SameContent(PushBox, Other), "unthemed %d: BM_SETCHECK changed the look of BS_PUSHBOX\n", Unthemed);
    DestroyWindow(GetParent(Other));

    for (i = 0; i < ARRAYSIZE(Candidates); i++)
    {
        Other = CreateLook(170, Candidates[i].Style, Unthemed, Candidates[i].State, Candidates[i].Disabled);
        ok(!SameContent(PushBox, Other), "unthemed %d: BS_PUSHBOX looks like style %#lx state %Iu disabled %d\n",
           Unthemed, Candidates[i].Style, Candidates[i].State, Candidates[i].Disabled);
        DestroyWindow(GetParent(Other));
    }

    DestroyWindow(GetParent(PushBox));
}

static void
TestClassBrush(PCWSTR ClassName, HBRUSH Expected)
{
    WNDCLASSW Class;

    ok(GetClassInfoW(NULL, ClassName, &Class), "GetClassInfoW(%ls) failed\n", ClassName);
    ok(Class.hbrBackground == Expected, "%ls: hbrBackground %p\n", ClassName, Class.hbrBackground);
}

START_TEST(ControlBackground)
{
    INITCOMMONCONTROLSEX Icc = { sizeof(Icc), ICC_WIN95_CLASSES | ICC_DATE_CLASSES | ICC_HOTKEY_CLASS | ICC_ANIMATE_CLASS };
    WNDCLASSW Class = { 0 };
    HWND Parent, Child;
    ULONG i;

    if (!IsThemeActive())
    {
        skip("Theming is inactive\n");
        return;
    }

    ok(InitCommonControlsEx(&Icc), "InitCommonControlsEx failed\n");

    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (PCWSTR)IDC_ARROW);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"BackgroundParent";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed\n");

    Parent = CreateWindowW(L"BackgroundParent", L"", WS_POPUP | WS_VISIBLE, 100, 100, 100, 100, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "CreateWindowW failed, error %lu\n", GetLastError());
    if (!Parent)
        return;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        winetest_push_context("%ls %#lx unthemed %d", Cases[i].ClassName, Cases[i].Style, Cases[i].Unthemed);
        Child = CreateChild(Parent, Cases[i].ClassName, Cases[i].Style, Cases[i].Unthemed);
        if (Child)
        {
            COMPARE_CACHE(Cases[i].Expected);
            if (Cases[i].Pixel != CLR_INVALID)
                ok(ChildPixel(Child, 40, 10) == Cases[i].Pixel, "Pixel %#lx\n", ChildPixel(Child, 40, 10));
            SetWindowLongPtrW(Child, GWLP_WNDPROC, (LONG_PTR)OldChildProc);
            DestroyWindow(Child);
        }
        winetest_pop_context();
    }

    TestPushBoxLook(FALSE);
    TestPushBoxLook(TRUE);
    TestClassBrush(ANIMATE_CLASSW, (HBRUSH)(COLOR_BTNFACE + 1));
    TestClassBrush(TOOLBARCLASSNAMEW, (HBRUSH)(COLOR_BTNFACE + 1));
    TestClassBrush(HOTKEY_CLASSW, NULL);
    TestClassBrush(DATETIMEPICK_CLASSW, (HBRUSH)(COLOR_WINDOW + 1));

    DestroyWindow(Parent);
    UnregisterClassW(L"BackgroundParent", GetModuleHandleW(NULL));
}
