/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a button draws with the theme handle it opened
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <delayimp.h>

typedef HTHEME (WINAPI *OPEN_THEME_DATA)(HWND, LPCWSTR);

static OPEN_THEME_DATA pOpenThemeData;
static ULONG_PTR *ImportSlot;
static unsigned int Replaced, OpenedForDead, Notified, ReplacedBeforeNotify;
static BOOL DestroyOnNotify;

static HTHEME WINAPI
OpenDarkWithoutWindow(HWND Window, LPCWSTR ClassList)
{
    if (Window && !IsWindow(Window))
        OpenedForDead++;
    if (!lstrcmpiW(ClassList, L"Button"))
    {
        Replaced++;
        return pOpenThemeData(NULL, L"DarkMode_Explorer::Button");
    }
    return pOpenThemeData(Window, ClassList);
}

static ULONG_PTR *
FindDelayImport(HMODULE Module, const char *Dll, const char *Function)
{
    BYTE *Base = (BYTE *)Module;
    IMAGE_NT_HEADERS *Nt = (IMAGE_NT_HEADERS *)(Base + ((IMAGE_DOS_HEADER *)Base)->e_lfanew);
    IMAGE_DATA_DIRECTORY *Dir = &Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT];
    ImgDelayDescr *Desc;

    if (!Dir->VirtualAddress)
        return NULL;
    for (Desc = (ImgDelayDescr *)(Base + Dir->VirtualAddress); Desc->rvaDLLName; Desc++)
    {
        IMAGE_THUNK_DATA *Name, *Slot;

        if (lstrcmpiA((char *)Base + Desc->rvaDLLName, Dll))
            continue;
        Name = (IMAGE_THUNK_DATA *)(Base + Desc->rvaINT);
        Slot = (IMAGE_THUNK_DATA *)(Base + Desc->rvaIAT);
        for (; Name->u1.AddressOfData; Name++, Slot++)
        {
            if (!IMAGE_SNAP_BY_ORDINAL(Name->u1.Ordinal) &&
                !lstrcmpA((char *)((IMAGE_IMPORT_BY_NAME *)(Base + Name->u1.AddressOfData))->Name, Function))
            {
                return (ULONG_PTR *)&Slot->u1.Function;
            }
        }
    }
    return NULL;
}

static void
WriteSlot(ULONG_PTR Value)
{
    DWORD Protect;

    VirtualProtect(ImportSlot, sizeof(*ImportSlot), PAGE_READWRITE, &Protect);
    *ImportSlot = Value;
    VirtualProtect(ImportSlot, sizeof(*ImportSlot), Protect, &Protect);
}

static int
Luma(HWND Button, int X)
{
    HDC Screen = GetDC(NULL);
    HDC Dc = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 120, 40);
    HGDIOBJ Old = SelectObject(Dc, Bitmap);
    RECT Rect = { 0, 0, 120, 40 };
    COLORREF Color;

    FillRect(Dc, &Rect, GetStockObject(WHITE_BRUSH));
    SendMessageW(Button, WM_PRINTCLIENT, (WPARAM)Dc, PRF_CLIENT);
    Color = GetPixel(Dc, X, 20);
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    ReleaseDC(NULL, Screen);
    return (GetRValue(Color) * 299 + GetGValue(Color) * 587 + GetBValue(Color) * 114) / 1000;
}

static void
TestStyle(HWND Parent, DWORD Style, int X)
{
    HWND Button;
    int Value;

    Replaced = 0;
    Button = CreateWindowExW(0, WC_BUTTONW, L"", WS_CHILD | WS_VISIBLE | Style, 0, 0, 120, 40, Parent, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(Button != NULL, "style %#lx: no button, error %lu\n", Style, GetLastError());
    ok(Replaced != 0, "style %#lx: the button did not call the replaced OpenThemeData\n", Style);

    Value = Luma(Button, X);
    ok(Value < 96, "style %#lx: luma %d\n", Style, Value);

    Replaced = 0;
    SendMessageW(Button, WM_THEMECHANGED, 0, 0);
    ok(Replaced != 0, "style %#lx: the theme was not reopened\n", Style);
    Value = Luma(Button, X);
    ok(Value < 96, "style %#lx: luma %d after WM_THEMECHANGED\n", Style, Value);

    WriteSlot((ULONG_PTR)pOpenThemeData);
    SendMessageW(Button, WM_THEMECHANGED, 0, 0);
    Value = Luma(Button, X);
    ok(Value > 160, "style %#lx: luma %d with the light theme back\n", Style, Value);
    WriteSlot((ULONG_PTR)OpenDarkWithoutWindow);

    DestroyWindow(Button);
}

static LRESULT CALLBACK
ParentProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_NOTIFY && ((NMHDR *)lParam)->code == NM_THEMECHANGED)
    {
        Notified++;
        ReplacedBeforeNotify = Replaced;
        if (DestroyOnNotify)
            DestroyWindow(((NMHDR *)lParam)->hwndFrom);
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
TestNotify(HWND Parent)
{
    HWND Button;

    Button = CreateWindowExW(0, WC_BUTTONW, L"", WS_CHILD | WS_VISIBLE, 0, 0, 120, 40, Parent, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(Button != NULL, "no button, error %lu\n", GetLastError());

    Replaced = Notified = ReplacedBeforeNotify = 0;
    SendMessageW(Button, WM_THEMECHANGED, 0, 0);
    ok(Notified == 1, "%u notifications\n", Notified);
    ok(ReplacedBeforeNotify == 1, "the theme was opened %u times before the notification\n", ReplacedBeforeNotify);
    ok(Replaced == 1, "the theme was opened %u times\n", Replaced);

    Replaced = Notified = OpenedForDead = 0;
    DestroyOnNotify = TRUE;
    SendMessageW(Button, WM_THEMECHANGED, 0, 0);
    DestroyOnNotify = FALSE;
    ok(Notified == 1, "%u notifications\n", Notified);
    ok(!IsWindow(Button), "the button is still there\n");
    ok(OpenedForDead == 0, "the theme was opened %u times for a destroyed button\n", OpenedForDead);
}

START_TEST(ButtonThemeHandle)
{
    WNDCLASSW Class = { 0 };
    ULONG_PTR Original;
    HMODULE Module;
    HWND Parent;

    if (!IsThemeActive())
    {
        skip("No active theme\n");
        return;
    }
    Module = GetModuleHandleW(L"comctl32.dll");
    ImportSlot = FindDelayImport(Module, "uxtheme.dll", "OpenThemeData");
    ok(ImportSlot != NULL, "comctl32 does not delay import OpenThemeData\n");
    if (!ImportSlot)
        return;
    pOpenThemeData = (OPEN_THEME_DATA)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), "OpenThemeData");

    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ButtonThemeHandleParent";
    RegisterClassW(&Class);
    Parent = CreateWindowExW(0, Class.lpszClassName, NULL, WS_POPUP | WS_VISIBLE, 0, 0, 200, 100, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "no parent window\n");

    Original = *ImportSlot;
    WriteSlot((ULONG_PTR)OpenDarkWithoutWindow);
    TestStyle(Parent, BS_PUSHBUTTON, 10);
    TestStyle(Parent, BS_DEFPUSHBUTTON, 10);
    TestStyle(Parent, BS_AUTOCHECKBOX, 6);
    TestNotify(Parent);
    WriteSlot(Original);

    DestroyWindow(Parent);
}
