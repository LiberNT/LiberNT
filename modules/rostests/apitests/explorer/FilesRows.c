/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A folder view with host colors lays its details rows and icon grid out like the spec Files list
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <exdisp.h>
#include <shdispid.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <libernt/lnttheme.h>

typedef struct _ENUM_SINK
{
    IDispatch Dispatch;
    BOOL Done;
} ENUM_SINK;

static HRESULT STDMETHODCALLTYPE
SinkQueryInterface(IDispatch *This, REFIID Riid, void **Object)
{
    if (IsEqualIID(Riid, &IID_IUnknown) || IsEqualIID(Riid, &IID_IDispatch) ||
        IsEqualIID(Riid, &DIID_DShellFolderViewEvents))
    {
        *Object = This;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE
SinkAddRef(IDispatch *This)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE
SinkRelease(IDispatch *This)
{
    return 1;
}

static HRESULT STDMETHODCALLTYPE
SinkGetTypeInfoCount(IDispatch *This, UINT *Count)
{
    *Count = 0;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
SinkGetTypeInfo(IDispatch *This, UINT Index, LCID Locale, ITypeInfo **Info)
{
    *Info = NULL;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE
SinkGetIDsOfNames(IDispatch *This, REFIID Riid, LPOLESTR *Names, UINT Count, LCID Locale, DISPID *Ids)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE
SinkInvoke(IDispatch *This, DISPID Id, REFIID Riid, LCID Locale, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
           EXCEPINFO *Exception, UINT *Error)
{
    if (Id == DISPID_FILELISTENUMDONE)
    {
        ((ENUM_SINK *)This)->Done = TRUE;
        PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
    }
    return S_OK;
}

static IDispatchVtbl SinkVtbl = { SinkQueryInterface, SinkAddRef, SinkRelease, SinkGetTypeInfoCount, SinkGetTypeInfo,
                                  SinkGetIDsOfNames, SinkInvoke };

typedef HRESULT(WINAPI *PFN_THEME_APPLY)(PCWSTR);
typedef HRESULT(WINAPI *PFN_THEME_CLEAR)(VOID);

typedef struct _ACCENT_STATE
{
    BYTE Palette[32], Owned[32], Previous[32];
    DWORD PreviousSize;
    BOOL HadPalette, HadOwned, HadPrevious;
    WCHAR Theme[MAX_PATH];
    PFN_THEME_APPLY pApply;
    PFN_THEME_CLEAR pClear;
} ACCENT_STATE;

static const WCHAR AccentKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent";

static BOOL
ReadBinary(PCWSTR Key, PCWSTR Name, BYTE *Data, DWORD *Size)
{
    return RegGetValueW(HKEY_CURRENT_USER, Key, Name, RRF_RT_REG_BINARY, NULL, Data, Size) == ERROR_SUCCESS;
}

static BOOL
EnterEarzuAccent(ACCENT_STATE *State)
{
    static const BYTE WindowsPalette[32] =
    {
        0x99, 0xEB, 0xFF, 0x00, 0x4C, 0xC2, 0xFF, 0x00, 0x00, 0x91, 0xF8, 0x00, 0x00, 0x78, 0xD4, 0x00,
        0x00, 0x67, 0xC0, 0x00, 0x00, 0x3E, 0x92, 0x00, 0x00, 0x1A, 0x68, 0x00, 0xF7, 0x63, 0x0C, 0x00,
    };
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    DWORD Size;

    ZeroMemory(State, sizeof(*State));
    State->pApply = Engine ? (PFN_THEME_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    State->pClear = Engine ? (PFN_THEME_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    if (!State->pApply || !State->pClear)
        return FALSE;
    Size = sizeof(State->Theme);
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, State->Theme,
                     &Size) != ERROR_SUCCESS)
        State->Theme[0] = 0;
    Size = sizeof(State->Palette);
    State->HadPalette = ReadBinary(AccentKey, L"AccentPalette", State->Palette, &Size) && Size == sizeof(State->Palette);
    Size = sizeof(State->Owned);
    State->HadOwned = ReadBinary(LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENT, State->Owned, &Size) &&
                      Size == sizeof(State->Owned);
    State->PreviousSize = sizeof(State->Previous);
    State->HadPrevious = ReadBinary(LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENTPREVIOUS, State->Previous,
                                    &State->PreviousSize);
    RegSetKeyValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette", REG_BINARY, WindowsPalette, sizeof(WindowsPalette));
    RegDeleteKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENT);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENTPREVIOUS);
    return State->pApply(L"org.libernt.earzu") == S_OK;
}

static VOID
LeaveEarzuAccent(ACCENT_STATE *State)
{
    if (!State->pApply || !State->pClear)
        return;
    if (State->Theme[0])
        State->pApply(State->Theme);
    else
        State->pClear();
    if (State->HadPalette)
        RegSetKeyValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette", REG_BINARY, State->Palette,
                        sizeof(State->Palette));
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette");
    if (State->HadOwned)
        RegSetKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENT, REG_BINARY, State->Owned,
                        sizeof(State->Owned));
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENT);
    if (State->HadPrevious)
        RegSetKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENTPREVIOUS, REG_BINARY,
                        State->Previous, State->PreviousSize);
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENTPREVIOUS);
}

static COLORREF
AccentSubtle(COLORREF Back, UINT Alpha)
{
    const COLORREF Accent = RGB(0, 113, 224);

    return RGB((GetRValue(Back) * (1000 - Alpha) + GetRValue(Accent) * Alpha + 500) / 1000,
               (GetGValue(Back) * (1000 - Alpha) + GetGValue(Accent) * Alpha + 500) / 1000,
               (GetBValue(Back) * (1000 - Alpha) + GetBValue(Accent) * Alpha + 500) / 1000);
}

static BOOL
NearColor(COLORREF Color, COLORREF Expected)
{
    return abs(GetRValue(Color) - GetRValue(Expected)) <= 1 && abs(GetGValue(Color) - GetGValue(Expected)) <= 1 &&
           abs(GetBValue(Color) - GetBValue(Expected)) <= 1;
}

static BOOL
IsInk(COLORREF Color, COLORREF Back)
{
    return Color != CLR_INVALID && abs(GetRValue(Color) - GetRValue(Back)) + abs(GetGValue(Color) - GetGValue(Back)) +
                                       abs(GetBValue(Color) - GetBValue(Back)) > 60;
}

static VOID
CheckRows(IShellView *View, HWND List, COLORREF Back)
{
    typedef HRESULT(WINAPI * PFN_FLUSH)(VOID);
    PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    const UINT Dpi = GetDpiForWindow(List) ? GetDpiForWindow(List) : 96;
    RECT First = { LVIR_BOUNDS }, Second = { LVIR_BOUNDS };
    LONG Left = -1;
    HDC Dc;

    ok(SendMessageW(List, LVM_GETITEMCOUNT, 0, 0) == 2, "The folder view lists %ld items instead of 2\n",
       (LONG)SendMessageW(List, LVM_GETITEMCOUNT, 0, 0));
    ok(SendMessageW(List, LVM_GETITEMRECT, 0, (LPARAM)&First) && SendMessageW(List, LVM_GETITEMRECT, 1, (LPARAM)&Second),
       "The rows have no bounds\n");
    ok(Second.top - First.top == MulDiv(36, Dpi, 96), "The details rows are %ld pixels apart instead of 36\n",
       Second.top - First.top);
    ok(First.top == MulDiv(32 + 6, Dpi, 96), "The first row starts at %ld instead of 6 pixels under the 32 pixel header\n",
       First.top);
    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    SendMessageW(List, WM_NULL, 0, 0);
    if (pFlush)
        pFlush();
    Dc = GetDC(List);
    for (LONG X = 0; X < MulDiv(60, Dpi, 96) && Left < 0; X++)
    {
        for (LONG Y = First.top; Y < First.bottom; Y++)
        {
            if (IsInk(GetPixel(Dc, X, Y), Back))
            {
                Left = X;
                break;
            }
        }
    }
    ReleaseDC(List, Dc);
    ok(Left >= MulDiv(28, Dpi, 96) && Left < MulDiv(31, Dpi, 96),
       "The first row draws from %ld instead of an icon after the 28 pixel padding\n", Left);

    {
        const LONG Padding = MulDiv(28, Dpi, 96);
        WCHAR Date[64] = L"", Title[64] = L"";
        LVITEMW Item = { 0 };
        LOGFONTW Face = { 0 };
        HFONT Font = (HFONT)SendMessageW(List, WM_GETFONT, 0, 0), Small, Large;
        HGDIOBJ Old;
        SIZE Small12 = { 0 }, Large14 = { 0 }, Name12 = { 0 }, Name14 = { 0 };
        RECT Client;
        LONG Column, NameDark = 3 * 255, DateDark = 3 * 255, DateLeft = -1, DateRight = -1, Width, NameLeft = -1;
        LONG NameRight = -1;

        Item.iSubItem = 1;
        Item.pszText = Date;
        Item.cchTextMax = _countof(Date);
        SendMessageW(List, LVM_GETITEMTEXTW, 0, (LPARAM)&Item);
        Item.iSubItem = 0;
        Item.pszText = Title;
        Item.cchTextMax = _countof(Title);
        SendMessageW(List, LVM_GETITEMTEXTW, 0, (LPARAM)&Item);
        GetClientRect(List, &Client);
        if (GetWindowLongPtrW(List, GWL_STYLE) & WS_VSCROLL)
            Client.right += GetSystemMetrics(SM_CXVSCROLL);
        Column = Padding + max(MulDiv(180, Dpi, 96), Client.right - 2 * Padding - MulDiv(160 + 150 + 96, Dpi, 96));
        Dc = GetDC(List);
        for (LONG Y = First.top; Y < First.bottom; Y++)
        {
            for (LONG X = MulDiv(28 + 20 + 2, Dpi, 96); X < Column - 4; X++)
            {
                COLORREF Color = GetPixel(Dc, X, Y);

                if (IsInk(Color, Back))
                {
                    NameLeft = NameLeft < 0 ? X : min(NameLeft, X);
                    NameRight = max(NameRight, X);
                    NameDark = min(NameDark, GetRValue(Color) + GetGValue(Color) + GetBValue(Color));
                }
            }
            for (LONG X = Column - 4; X < Column + MulDiv(160, Dpi, 96); X++)
            {
                COLORREF Color = GetPixel(Dc, X, Y);

                if (IsInk(Color, Back))
                {
                    DateLeft = DateLeft < 0 ? X : min(DateLeft, X);
                    DateRight = max(DateRight, X);
                    DateDark = min(DateDark, GetRValue(Color) + GetGValue(Color) + GetBValue(Color));
                }
            }
        }
        GetObjectW(Font, sizeof(Face), &Face);
        Face.lfHeight = -MulDiv(12, Dpi, 96);
        Small = CreateFontIndirectW(&Face);
        Face.lfHeight = -MulDiv(14, Dpi, 96);
        Large = CreateFontIndirectW(&Face);
        Old = SelectObject(Dc, Small);
        GetTextExtentPoint32W(Dc, Date, lstrlenW(Date), &Small12);
        GetTextExtentPoint32W(Dc, Title, lstrlenW(Title), &Name12);
        SelectObject(Dc, Large);
        GetTextExtentPoint32W(Dc, Date, lstrlenW(Date), &Large14);
        GetTextExtentPoint32W(Dc, Title, lstrlenW(Title), &Name14);
        SelectObject(Dc, Old);
        DeleteObject(Small);
        DeleteObject(Large);
        ReleaseDC(List, Dc);
        Width = DateRight - DateLeft + 1;
        ok(Date[0] != 0, "The first row has no modification date\n");
        ok(NameLeft >= 0 && labs(NameRight - NameLeft + 1 - Name14.cx) < labs(NameRight - NameLeft + 1 - Name12.cx),
           "The name \"%ls\" is %ld pixels wide instead of the 14 pixel body font's %ld (12 pixels: %ld)\n", Title,
           NameRight - NameLeft + 1, Name14.cx, Name12.cx);
        {
            LVITEMW State = { 0 };
            const LONG Middle = (First.top + First.bottom) / 2;
            COLORREF Selected, Outside;

            State.stateMask = LVIS_SELECTED;
            State.state = LVIS_SELECTED;
            SendMessageW(List, LVM_SETITEMSTATE, 0, (LPARAM)&State);
            RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
            SendMessageW(List, WM_NULL, 0, 0);
            if (pFlush)
                pFlush();
            Dc = GetDC(List);
            Selected = GetPixel(Dc, MulDiv(16 + 4, Dpi, 96), Middle);
            Outside = GetPixel(Dc, MulDiv(16 - 4, Dpi, 96), Middle);
            ReleaseDC(List, Dc);
            State.state = 0;
            SendMessageW(List, LVM_SETITEMSTATE, 0, (LPARAM)&State);
            ok(NearColor(Selected, AccentSubtle(Back, 120)),
               "The selected row is %06lx instead of the Earzu accent 0,113,224 at 12%% over the pane (%06lx)\n", Selected,
               AccentSubtle(Back, 120));
            ok(Outside == Back, "The selected row fills %06lx left of its 16 pixel inset\n", Outside);
        }
        ok(!(GetWindowLongPtrW(List, GWL_STYLE) & WS_HSCROLL),
           "The details view scrolls horizontally instead of clipping the last column like the spec\n");
        ok(NameLeft >= MulDiv(28 + 20 + 10, Dpi, 96) && NameLeft < MulDiv(28 + 20 + 10, Dpi, 96) + 3,
           "The first name starts at %ld instead of 10 pixels after the 20 pixel icon at 28\n", NameLeft);
        ok(DateLeft >= Column && DateLeft < Column + 3, "The Date modified text starts at %ld instead of its column at %ld\n",
           DateLeft, Column);
        ok(DateLeft >= 0 && labs(Width - Small12.cx) < labs(Width - Large14.cx),
           "The Date modified text is %ld pixels wide instead of the 12 pixel caption font's %ld (14 pixels: %ld)\n", Width,
           Small12.cx, Large14.cx);
        ok(DateDark > NameDark + 90, "The Date modified text is as dark as the name (%ld, %ld) instead of the secondary text\n",
           DateDark, NameDark);
    }
}

typedef VOID (*VIEW_CHECK)(IShellView *View, HWND List, COLORREF Back);
typedef BOOL(WINAPI * PFN_ICON_SIZE)(HIMAGELIST, int *, int *);
typedef BOOL(WINAPI * PFN_DRAW)(HIMAGELIST, int, HDC, int, int, UINT);

static VOID
CheckGridLayout(HWND List, COLORREF Back)
{
    typedef HRESULT(WINAPI * PFN_FLUSH)(VOID);
    PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    const UINT Dpi = GetDpiForWindow(List) ? GetDpiForWindow(List) : 96;
    const DWORD Spacing = (DWORD)SendMessageW(List, LVM_GETITEMSPACING, FALSE, 0);
    HIMAGELIST Icons = (HIMAGELIST)SendMessageW(List, LVM_GETIMAGELIST, LVSIL_NORMAL, 0);
    LVITEMW Item = { LVIF_IMAGE };
    INT Width = 0, Height = 0;
    LONG IconTop = -1, IconLeft = -1, ListTop = -1, ListLeft = -1, CellWidth;
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen), Dc;
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 256, 256);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    RECT Square = { 0, 0, 256, 256 };
    HMODULE Controls = GetModuleHandleW(L"comctl32.dll");
    PFN_ICON_SIZE pIconSize = Controls ? (PFN_ICON_SIZE)GetProcAddress(Controls, "ImageList_GetIconSize") : NULL;
    PFN_DRAW pDraw = Controls ? (PFN_DRAW)GetProcAddress(Controls, "ImageList_Draw") : NULL;

    ok(HIWORD(Spacing) == MulDiv(118 + 4, Dpi, 96), "The grid rows are %u pixels apart instead of 118 + 4\n",
       HIWORD(Spacing));
    ok(Icons && pIconSize && pDraw && pIconSize(Icons, &Width, &Height) && Width == MulDiv(56, Dpi, 96),
       "The grid icons are %d pixels instead of 56\n", Width);
    {
        RECT Client;
        LONG Available;
        INT Columns;

        GetClientRect(List, &Client);
        ok(GetWindowLongPtrW(List, GWL_STYLE) & WS_VSCROLL, "The grid does not scroll vertically\n");
        Available = Client.right - MulDiv(16 + 2 + 14, Dpi, 96) +
                    ((GetWindowLongPtrW(List, GWL_STYLE) & WS_VSCROLL) ? GetSystemMetrics(SM_CXVSCROLL) : 0);
        Columns = max(1, (Available + MulDiv(4, Dpi, 96)) / MulDiv(104 + 4, Dpi, 96));
        ok(LOWORD(Spacing) == (Available + MulDiv(4, Dpi, 96)) / Columns,
           "The grid columns are %u pixels apart instead of %ld shared by %d columns whether or not the scroll bar shows\n",
           LOWORD(Spacing), (Available + MulDiv(4, Dpi, 96)) / Columns, Columns);
    }
    CellWidth = LOWORD(Spacing) - MulDiv(4, Dpi, 96);
    SendMessageW(List, LVM_GETITEMW, 0, (LPARAM)&Item);
    {
        HBRUSH Fill = CreateSolidBrush(Back);

        FillRect(Memory, &Square, Fill);
        DeleteObject(Fill);
    }
    if (Icons && pDraw)
        pDraw(Icons, Item.iImage, Memory, 0, 0, ILD_TRANSPARENT);
    for (LONG Y = 0; Y < Height && IconTop < 0; Y++)
        if (GetPixel(Memory, Width / 2, Y) != Back)
            IconTop = Y;
    for (LONG X = 0; X < Width && IconLeft < 0; X++)
        if (GetPixel(Memory, X, Height / 2) != Back)
            IconLeft = X;
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);

    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    SendMessageW(List, WM_NULL, 0, 0);
    if (pFlush)
        pFlush();
    Dc = GetDC(List);
    for (LONG Y = 0; Y < MulDiv(80, Dpi, 96) && ListTop < 0; Y++)
        if (GetPixel(Dc, MulDiv(16, Dpi, 96) + (CellWidth - Width) / 2 + Width / 2, Y) != Back)
            ListTop = Y;
    for (LONG X = 0; X < MulDiv(16, Dpi, 96) + CellWidth && ListLeft < 0; X++)
        if (GetPixel(Dc, X, MulDiv(16, Dpi, 96) + Height / 2) != Back)
            ListLeft = X;
    ReleaseDC(List, Dc);
    ok(IconTop >= 0 && ListTop == MulDiv(6 + 10, Dpi, 96) + IconTop,
       "The first grid icon starts at y %ld instead of 6 + 10 + %ld\n", ListTop, IconTop);
    ok(IconLeft >= 0 && ListLeft == MulDiv(16, Dpi, 96) + (CellWidth - Width) / 2 + IconLeft,
       "The first grid icon starts at x %ld instead of centred in a cell from 16 (%ld wide)\n", ListLeft, CellWidth);

    {
        LVITEMW State = { 0 };
        const LONG Left = MulDiv(16, Dpi, 96), Top = MulDiv(6, Dpi, 96), Middle = Top + MulDiv(59, Dpi, 96);
        const LONG Bottom = Top + MulDiv(118, Dpi, 96);
        COLORREF Inside, Edge, Gap, Base, Below, Corner;

        State.stateMask = LVIS_SELECTED;
        State.state = LVIS_SELECTED;
        SendMessageW(List, LVM_SETITEMSTATE, 0, (LPARAM)&State);
        RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
        SendMessageW(List, WM_NULL, 0, 0);
        if (pFlush)
            pFlush();
        Dc = GetDC(List);
        Inside = GetPixel(Dc, Left + 2, Middle);
        Edge = GetPixel(Dc, Left + CellWidth - 1, Middle);
        Gap = GetPixel(Dc, Left + CellWidth, Middle);
        Base = GetPixel(Dc, Left + CellWidth / 2, Bottom - 1);
        Below = GetPixel(Dc, Left + CellWidth / 2, Bottom);
        Corner = GetPixel(Dc, Left, Top);
        ReleaseDC(List, Dc);
        State.state = 0;
        SendMessageW(List, LVM_SETITEMSTATE, 0, (LPARAM)&State);
        ok(NearColor(Inside, AccentSubtle(Back, 120)),
           "The selected grid cell is %06lx instead of the Earzu accent 0,113,224 at 12%% over the pane (%06lx)\n", Inside,
           AccentSubtle(Back, 120));
        ok(Inside != Back && Inside == Edge && Inside == Base,
           "The selected grid cell is not one fill from x 16 to %ld and down to 118 (%06lx, %06lx, %06lx)\n",
           Left + CellWidth, Inside, Edge, Base);
        ok(Gap == Back && Below == Back, "The selected grid cell spills into the 4 pixel gap (%06lx, %06lx)\n", Gap,
           Below);
        ok(Corner != Inside, "The selected grid cell has square corners\n");
    }

    {
        const LONG Left = MulDiv(16, Dpi, 96) + LOWORD(Spacing), Middle = MulDiv(6 + 59, Dpi, 96);
        COLORREF Inside, Edge, Neighbour, Gone;

        SendMessageW(List, WM_MOUSEMOVE, 0, MAKELPARAM(Left + 3, Middle));
        RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
        SendMessageW(List, WM_NULL, 0, 0);
        if (pFlush)
            pFlush();
        Dc = GetDC(List);
        Inside = GetPixel(Dc, Left + 3, Middle);
        Edge = GetPixel(Dc, Left + CellWidth - 2, Middle);
        Neighbour = GetPixel(Dc, MulDiv(16, Dpi, 96) + 2, Middle);
        ReleaseDC(List, Dc);
        SendMessageW(List, WM_MOUSELEAVE, 0, 0);
        RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
        SendMessageW(List, WM_NULL, 0, 0);
        if (pFlush)
            pFlush();
        Dc = GetDC(List);
        Gone = GetPixel(Dc, Left + 3, Middle);
        ReleaseDC(List, Dc);
        ok(Inside != Back && Inside == Edge,
           "The pointer over the second grid cell, beside its icon, does not fill the cell (%06lx, %06lx)\n", Inside,
           Edge);
        ok(Neighbour == Back, "The pointer over the second grid cell fills the first one (%06lx)\n", Neighbour);
        ok(Gone == Back, "The grid cell stays filled after the pointer leaves (%06lx)\n", Gone);
    }
}

static VOID
CheckGrid(IShellView *View, HWND List, COLORREF Back)
{
    IFolderView *Folder = NULL;
    HRESULT Hr = IShellView_QueryInterface(View, &IID_IFolderView, (void **)&Folder);

    if (Hr == S_OK)
    {
        Hr = IFolderView_SetCurrentViewMode(Folder, FVM_ICON);
        IFolderView_Release(Folder);
    }
    ok(Hr == S_OK, "The folder view could not switch to large icons: 0x%lx\n", Hr);
    CheckGridLayout(List, Back);
    SetWindowPos(GetParent(List), NULL, 0, 0, 572, 400, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    CheckGridLayout(List, Back);
}

static VOID
RunHostViewAt(PCIDLIST_ABSOLUTE Location, UINT Mode, UINT Count, VIEW_CHECK Check, BOOL EarlyColor)
{
    const COLORREF Back = RGB(0xF4, 0xF8, 0xFE);
    WCHAR Temp[MAX_PATH], Folder[MAX_PATH], Files[26][MAX_PATH];
    ENUM_SINK Sink = { { &SinkVtbl }, FALSE };
    FOLDERSETTINGS Settings = { Mode, 0 };
    RECT Bounds = { 0, 0, 600, 400 };
    IExplorerBrowser *Browser = NULL;
    IShellView *View = NULL;
    IVisualProperties *Visual = NULL;
    IDispatch *Background = NULL;
    IConnectionPointContainer *Container = NULL;
    IConnectionPoint *Point = NULL;
    PIDLIST_ABSOLUTE Pidl = NULL;
    DWORD Cookie = 0;
    HWND Parent;
    HRESULT Hr;
    MSG Message;

    Hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(Hr), "COM could not be initialized: 0x%lx\n", Hr);
    GetTempPathW(_countof(Temp), Temp);
    wsprintfW(Folder, L"%slnt%s", Temp, Mode == FVM_ICON ? L"grid" : L"rows");
    if (!Location)
        CreateDirectoryW(Folder, NULL);
    Count = Location ? 0 : min(Count, _countof(Files));
    for (UINT i = 0; i < Count; i++)
    {
        HANDLE File;

        wsprintfW(Files[i], L"%s\\Report %c.txt", Folder, L'a' + i);
        File = CreateFileW(Files[i], GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
    }
    Parent = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"", WS_POPUP | WS_VISIBLE, 0, 0, 600, 400, NULL, NULL, NULL,
                             NULL);
    Hr = CoCreateInstance(&CLSID_ExplorerBrowser, NULL, CLSCTX_INPROC_SERVER, &IID_IExplorerBrowser, (void **)&Browser);
    ok(Hr == S_OK, "The explorer browser could not be created: 0x%lx\n", Hr);
    if (Hr == S_OK)
        Hr = IExplorerBrowser_Initialize(Browser, Parent, &Bounds, &Settings);
    if (Hr == S_OK && !Location)
        Hr = SHParseDisplayName(Folder, NULL, &Pidl, 0, NULL);
    if (Hr == S_OK)
        Hr = IExplorerBrowser_BrowseToIDList(Browser, Location ? Location : Pidl, SBSP_ABSOLUTE);
    if (Hr == S_OK)
        Hr = IExplorerBrowser_GetCurrentView(Browser, &IID_IShellView, (void **)&View);
    if (Hr == S_OK && EarlyColor)
    {
        Hr = IShellView_QueryInterface(View, &IID_IVisualProperties, (void **)&Visual);
        if (Hr == S_OK)
            Hr = IVisualProperties_SetColor(Visual, VPCF_BACKGROUND, Back);
    }
    if (Hr == S_OK)
        Hr = IShellView_GetItemObject(View, SVGIO_BACKGROUND, &IID_IDispatch, (void **)&Background);
    if (Hr == S_OK)
        Hr = IDispatch_QueryInterface(Background, &IID_IConnectionPointContainer, (void **)&Container);
    if (Hr == S_OK)
        Hr = IConnectionPointContainer_FindConnectionPoint(Container, &DIID_DShellFolderViewEvents, &Point);
    if (Hr == S_OK)
        Hr = IConnectionPoint_Advise(Point, (IUnknown *)&Sink.Dispatch, &Cookie);
    ok(Hr == S_OK, "The host-styled folder view could not be set up: 0x%lx\n", Hr);
    if (Hr == S_OK)
    {
        HWND Window = NULL, List = NULL;

        while (!Sink.Done && GetMessageW(&Message, NULL, 0, 0))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
        IConnectionPoint_Unadvise(Point, Cookie);
        if (!Visual)
            Hr = IShellView_QueryInterface(View, &IID_IVisualProperties, (void **)&Visual);
        if (Hr == S_OK)
            Hr = IVisualProperties_SetColor(Visual, VPCF_BACKGROUND, Back);
        ok(Hr == S_OK, "The folder view did not take the host background: 0x%lx\n", Hr);
        if (SUCCEEDED(IShellView_GetWindow(View, &Window)))
            List = FindWindowExW(Window, NULL, WC_LISTVIEWW, NULL);
        ok(List != NULL, "The folder view has no list\n");
        if (List)
            Check(View, List, Back);
    }
    if (Point)
        IConnectionPoint_Release(Point);
    if (Container)
        IConnectionPointContainer_Release(Container);
    if (Background)
        IDispatch_Release(Background);
    if (Visual)
        IVisualProperties_Release(Visual);
    if (View)
        IShellView_Release(View);
    if (Browser)
    {
        IExplorerBrowser_Destroy(Browser);
        IExplorerBrowser_Release(Browser);
    }
    if (Pidl)
        CoTaskMemFree(Pidl);
    DestroyWindow(Parent);
    for (UINT i = 0; i < Count; i++)
        DeleteFileW(Files[i]);
    if (!Location)
        RemoveDirectoryW(Folder);
    CoUninitialize();
}

static VOID
RunHostView(UINT Mode, UINT Count, VIEW_CHECK Check)
{
    RunHostViewAt(NULL, Mode, Count, Check, FALSE);
}

static LONG
FirstChange(HDC Dc, LONG X, LONG Y, LONG StepX, LONG StepY, LONG Count, COLORREF Pane)
{
    for (LONG Index = 0; Index < Count; Index++)
    {
        if (GetPixel(Dc, X + Index * StepX, Y + Index * StepY) != Pane)
            return StepX ? X + Index * StepX : Y + Index * StepY;
    }
    return -1;
}

static VOID
CheckComputerLayout(IShellView *View, HWND List, COLORREF Pane)
{
    typedef HRESULT(WINAPI * PFN_FLUSH)(VOID);
    PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    LONG Title = -1, Top, Left, Bottom = -1;
    HDC Dc;

    UNREFERENCED_PARAMETER(View);
    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    SendMessageW(List, WM_NULL, 0, 0);
    if (pFlush)
        pFlush();
    Dc = GetDC(List);
    for (LONG X = 0; X < 100 && Title < 0; X++)
    {
        for (LONG Y = 6 + 6; Y < 6 + 6 + 20; Y++)
        {
            if (IsInk(GetPixel(Dc, X, Y), Pane))
            {
                Title = X;
                break;
            }
        }
    }
    Top = FirstChange(Dc, 16 + 30, 6 + 6 + 20, 0, 1, 40, Pane);
    Left = FirstChange(Dc, 0, 6 + 6 + 20 + 10 + 35, 1, 0, 40, Pane);
    if (Top > 0)
    {
        for (LONG Y = Top + 1; Y < Top + 120; Y++)
        {
            if (GetPixel(Dc, 16 + 30, Y) == Pane)
            {
                Bottom = Y - 1;
                break;
            }
        }
    }
    ok(Title >= 24 && Title < 27, "The Devices and drives title starts at %ld instead of 16 + 8\n", Title);
    ok(Top == 6 + 6 + 20 + 10,
       "The first drive card starts at %ld instead of 6 + 6 down, under the 20 pixel title and a 10 pixel gap\n", Top);
    ok(Left == 16, "The first drive card starts %ld pixels from the left instead of 16\n", Left);
    ok(Bottom == Top + 70, "The first drive card ends at %ld instead of 71 pixels below %ld\n", Bottom, Top);
    ok(GetPixel(Dc, 16 + 5, 42 + 35) != Pane && GetPixel(Dc, 16 + 5, 42 + 35) != GetPixel(Dc, 16, 42 + 35),
       "The drive card has no fill inside its border\n");
    ReleaseDC(List, Dc);
}

static WNDPROC ListProc;
static LONG ListDeletes;

static LRESULT CALLBACK
CountDeletes(HWND Window, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == LVM_DELETEALLITEMS || Msg == LVM_DELETEITEM)
        ListDeletes++;
    return CallWindowProcW(ListProc, Window, Msg, wParam, lParam);
}

static VOID
CheckColorChange(IShellView *View, HWND List, COLORREF Back)
{
    const LONG Count = (LONG)SendMessageW(List, LVM_GETITEMCOUNT, 0, 0);
    HWND Window = NULL;
    MSG Message;

    UNREFERENCED_PARAMETER(Back);
    ok(Count > 0 && SUCCEEDED(IShellView_GetWindow(View, &Window)), "This PC lists no items (%ld)\n", Count);
    if (Count <= 0 || !Window)
        return;
    ListDeletes = 0;
    ListProc = (WNDPROC)SetWindowLongPtrW(List, GWLP_WNDPROC, (LONG_PTR)CountDeletes);
    SendMessageW(Window, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet");
    SendMessageW(List, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet");
    PostThreadMessageW(GetCurrentThreadId(), WM_APP + 7, 0, 0);
    while (GetMessageW(&Message, NULL, 0, 0))
    {
        if (!Message.hwnd && Message.message == WM_APP + 7)
            break;
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
    SetWindowLongPtrW(List, GWLP_WNDPROC, (LONG_PTR)ListProc);
    ok(ListDeletes == 0, "A colour change emptied This PC %ld times instead of only repainting it\n", ListDeletes);
    ok(SendMessageW(List, LVM_GETITEMCOUNT, 0, 0) == Count, "This PC lists %ld items after a colour change instead of %ld\n",
       (LONG)SendMessageW(List, LVM_GETITEMCOUNT, 0, 0), Count);
}

static VOID
CheckEmptyLayout(IShellView *View, HWND List, COLORREF Back)
{
    typedef HRESULT(WINAPI * PFN_FLUSH)(VOID);
    PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    const LONG Header = 32 + 6, Size = 72;
    WCHAR Module[MAX_PATH];
    HICON Icon = NULL;
    RECT Box;
    LONG Ink = -1, Drawn = -1, Expected;
    HDC Dc;

    UNREFERENCED_PARAMETER(View);
    ok(SendMessageW(List, LVM_GETITEMCOUNT, 0, 0) == 0, "The empty folder lists %ld items\n",
       (LONG)SendMessageW(List, LVM_GETITEMCOUNT, 0, 0));
    GetClientRect(List, &Box);
    GetSystemDirectoryW(Module, _countof(Module));
    lstrcatW(Module, L"\\shell32.dll");
    if (SHDefExtractIconW(Module, -5, 0, &Icon, NULL, MAKELONG(Size, Size)) == S_OK && Icon)
    {
        HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
        HBITMAP Bitmap = CreateCompatibleBitmap(Screen, Size, Size);
        HGDIOBJ Old = SelectObject(Memory, Bitmap);
        HBRUSH Fill = CreateSolidBrush(Back);
        RECT Square = { 0, 0, Size, Size };

        FillRect(Memory, &Square, Fill);
        DeleteObject(Fill);
        DrawIconEx(Memory, 0, 0, Icon, Size, Size, 0, NULL, DI_NORMAL);
        for (LONG Y = 0; Y < Size && Ink < 0; Y++)
            if (GetPixel(Memory, Size / 2, Y) != Back)
                Ink = Y;
        SelectObject(Memory, Old);
        DeleteObject(Bitmap);
        DeleteDC(Memory);
        ReleaseDC(NULL, Screen);
        DestroyIcon(Icon);
    }
    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    SendMessageW(List, WM_NULL, 0, 0);
    if (pFlush)
        pFlush();
    Dc = GetDC(List);
    for (LONG Y = Header; Y < Box.bottom && Drawn < 0; Y++)
        if (GetPixel(Dc, Box.right / 2, Y) != Back)
            Drawn = Y;
    ReleaseDC(List, Dc);
    Expected = Header + ((Box.bottom - Header - 16) - (Size + 12 + 20)) / 2;
    ok(Ink >= 0 && Drawn >= Expected + Ink - 1 && Drawn <= Expected + Ink + 1,
       "The empty-state icon starts at %ld instead of %ld, centred above its caption between the header and the 16 pixel bottom padding\n",
       Drawn - (Ink >= 0 ? Ink : 0), Expected);
}

START_TEST(FilesEmptyLayout)
{
    ACCENT_STATE State;

    ok(EnterEarzuAccent(&State), "Earzu could not be applied\n");
    RunHostView(FVM_DETAILS, 0, CheckEmptyLayout);
    LeaveEarzuAccent(&State);
}

START_TEST(FilesComputerLayout)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PIDLIST_ABSOLUTE Computer = NULL;
    WCHAR Global[MAX_PATH];
    DWORD Size = sizeof(Global);
    BOOL Had = RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Global,
                            &Size) == ERROR_SUCCESS;

    if (Had)
        ok(pClear && pClear() == S_OK, "The global theme '%ls' could not be cleared for the built-in theme\n", Global);
    ok(SHGetSpecialFolderLocation(NULL, CSIDL_DRIVES, &Computer) == S_OK && Computer, "This PC has no location\n");
    if (Computer)
    {
        RunHostViewAt(Computer, FVM_ICON, 0, CheckComputerLayout, TRUE);
        RunHostViewAt(Computer, FVM_ICON, 0, CheckColorChange, TRUE);
        CoTaskMemFree(Computer);
    }
    if (Had)
        ok(pApply && pApply(Global) == S_OK, "The global theme '%ls' could not be applied again\n", Global);
}

static VOID
CheckSavedColumns(IShellView *View, HWND List, COLORREF Back)
{
    HWND Header = (HWND)SendMessageW(List, LVM_GETHEADER, 0, 0);
    WCHAR Title[64] = L"", Expected[64] = L"";
    HDITEMW Item = { HDI_TEXT };

    UNREFERENCED_PARAMETER(View);
    UNREFERENCED_PARAMETER(Back);
    Item.pszText = Title;
    Item.cchTextMax = _countof(Title);
    LoadStringW(GetModuleHandleW(L"shell32.dll"), 9, Expected, _countof(Expected));
    ok(Header && SendMessageW(Header, HDM_GETITEMCOUNT, 0, 0) == 2, "The saved two columns were not loaded (%ld)\n",
       Header ? (LONG)SendMessageW(Header, HDM_GETITEMCOUNT, 0, 0) : -1L);
    ok(Header && SendMessageW(Header, HDM_GETITEMW, 1, (LPARAM)&Item) && Expected[0] && !lstrcmpW(Title, Expected),
       "The saved type column is titled \"%ls\" instead of \"%ls\" in the explorer browser\n", Title, Expected);
}

START_TEST(FilesSavedColumns)
{
    static const WCHAR Key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Streams\\Default";
    BYTE Saved[512], State[16 + 8 + 2 * 4] = { 0 };
    DWORD SavedSize = sizeof(Saved), Value;
    WCHAR Name[39];
    BOOL HadSaved;

    StringFromGUID2(&CLSID_ShellFSFolder, Name, _countof(Name));
    HadSaved = RegGetValueW(HKEY_CURRENT_USER, Key, Name, RRF_RT_REG_BINARY, NULL, Saved, &SavedSize) == ERROR_SUCCESS;
    Value = 'R' | ('O' << 8) | ('S' << 16) | ((DWORD)('c' ^ 'v' ^ 's') << 24);
    memcpy(State, &Value, 4);
    Value = FVM_DETAILS;
    memcpy(State + 8, &Value, 4);
    Value = 'R' | ('O' << 8) | ('S' << 16) | ((DWORD)'c' << 24);
    memcpy(State + 16, &Value, 4);
    Value = 2;
    memcpy(State + 20, &Value, 4);
    Value = MAKELONG(0, 200);
    memcpy(State + 24, &Value, 4);
    Value = MAKELONG(2, 120);
    memcpy(State + 28, &Value, 4);
    ok(RegSetKeyValueW(HKEY_CURRENT_USER, Key, Name, REG_BINARY, State, sizeof(State)) == ERROR_SUCCESS,
       "The saved file system view could not be written\n");
    RunHostView(FVM_DETAILS, 2, CheckSavedColumns);
    if (HadSaved)
        RegSetKeyValueW(HKEY_CURRENT_USER, Key, Name, REG_BINARY, Saved, SavedSize);
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, Key, Name);
}

static PCWSTR ThemeUnderTest = L"";

static BOOL
ThemeDrawsItems(HWND List)
{
    HTHEME Theme = OpenThemeData(List, L"ListView");
    BOOL Defined = Theme && IsThemePartDefined(Theme, LVP_LISTITEM, 0);

    if (Theme)
        CloseThemeData(Theme);
    return Defined;
}

static LONG
ThemedMismatches(HWND List, const RECT *Cell, const RECT *Probe, COLORREF Back, POINT *First)
{
    typedef HRESULT(WINAPI * PFN_FLUSH)(VOID);
    PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    HTHEME Theme = OpenThemeData(List, L"ListView");
    RECT Client;
    HDC Screen, Memory, Dc;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    HBRUSH Fill;
    LONG Count = 0;
    BOOL Drawn;

    First->x = First->y = -1;
    if (!Theme)
        return -1;
    Drawn = ThemeDrawsItems(List);
    GetClientRect(List, &Client);
    Screen = GetDC(NULL);
    Memory = CreateCompatibleDC(Screen);
    Bitmap = CreateCompatibleBitmap(Screen, Client.right, Client.bottom);
    Old = SelectObject(Memory, Bitmap);
    Fill = CreateSolidBrush(Back);
    FillRect(Memory, &Client, Fill);
    DeleteObject(Fill);
    if (Drawn)
        DrawThemeBackground(Theme, Memory, LVP_LISTITEM, LISS_SELECTED, Cell, NULL);
    else
        FillRect(Memory, Cell, GetSysColorBrush(COLOR_HIGHLIGHT));
    CloseThemeData(Theme);
    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    SendMessageW(List, WM_NULL, 0, 0);
    if (pFlush)
        pFlush();
    Dc = GetDC(List);
    for (LONG Y = Probe->top; Y < Probe->bottom; Y++)
    {
        for (LONG X = Probe->left; X < Probe->right; X++)
        {
            if (GetPixel(Dc, X, Y) != GetPixel(Memory, X, Y))
            {
                if (!Count++)
                {
                    First->x = X;
                    First->y = Y;
                }
            }
        }
    }
    ReleaseDC(List, Dc);
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    return Count;
}

static VOID
SelectFirst(HWND List, BOOL Selected)
{
    LVITEMW State = { 0 };

    State.stateMask = LVIS_SELECTED;
    State.state = Selected ? LVIS_SELECTED : 0;
    SendMessageW(List, LVM_SETITEMSTATE, 0, (LPARAM)&State);
}

static VOID
CheckThemedRow(IShellView *View, HWND List, COLORREF Back)
{
    const UINT Dpi = GetDpiForWindow(List) ? GetDpiForWindow(List) : 96;
    RECT First = { LVIR_BOUNDS }, Client, Cell, Probe;
    POINT Wrong;
    LONG Count;

    UNREFERENCED_PARAMETER(View);
    for (HWND Window = GetParent(List); Window; Window = GetParent(Window))
    {
        RECT Box;

        GetWindowRect(Window, &Box);
        SetWindowPos(Window, NULL, 0, 0, Box.right - Box.left + MulDiv(160, Dpi, 96), Box.bottom - Box.top,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    ok(SendMessageW(List, LVM_GETITEMRECT, 0, (LPARAM)&First), "The first row has no bounds\n");
    GetClientRect(List, &Client);
    SetRect(&Cell, MulDiv(16, Dpi, 96), First.top, Client.right - MulDiv(2 + 14, Dpi, 96), First.bottom);
    SendMessageW(GetAncestor(List, GA_ROOT), WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS | UISF_HIDEACCEL), 0);
    SetFocus(List);
    SelectFirst(List, TRUE);
    SetRect(&Probe, 0, First.top, MulDiv(16 + 10, Dpi, 96), First.bottom);
    Count = ThemedMismatches(List, &Cell, &Probe, Back, &Wrong);
    if (!Count)
    {
        SetRect(&Probe, Cell.right - MulDiv(8, Dpi, 96), First.top, Client.right, First.bottom);
        Count = ThemedMismatches(List, &Cell, &Probe, Back, &Wrong);
    }
    {
        HTHEME Theme = OpenThemeData(List, L"ListView");
        COLORREF Ink = GetSysColor(COLOR_HIGHLIGHTTEXT), Themed, Fill, Most = CLR_INVALID;
        LONG Farthest = -1;
        HDC Dc;

        if (Theme && ThemeDrawsItems(List) &&
            SUCCEEDED(GetThemeColor(Theme, LVP_LISTITEM, LISS_SELECTED, TMT_TEXTCOLOR, &Themed)))
            Ink = Themed;
        if (Theme)
            CloseThemeData(Theme);
        Dc = GetDC(List);
        Fill = GetPixel(Dc, Cell.left + MulDiv(4, Dpi, 96), (First.top + First.bottom) / 2);
        for (LONG Y = First.top; Y < First.bottom; Y++)
        {
            for (LONG X = MulDiv(28 + 20 + 10, Dpi, 96); X < MulDiv(28 + 20 + 10 + 60, Dpi, 96); X++)
            {
                COLORREF Pixel = GetPixel(Dc, X, Y);
                LONG Distance = abs(GetRValue(Pixel) - GetRValue(Fill)) + abs(GetGValue(Pixel) - GetGValue(Fill)) +
                                abs(GetBValue(Pixel) - GetBValue(Fill));

                if (Distance > Farthest)
                {
                    Farthest = Distance;
                    Most = Pixel;
                }
            }
        }
        ReleaseDC(List, Dc);
        ok(Most != CLR_INVALID && abs(GetRValue(Most) - GetRValue(Ink)) <= 24 && abs(GetGValue(Most) - GetGValue(Ink)) <= 24 &&
               abs(GetBValue(Most) - GetBValue(Ink)) <= 24,
           "Under %ls the selected name is drawn in %06lx on %06lx, not in the theme's selected text colour %06lx\n",
           ThemeUnderTest, Most, Fill, Ink);
    }
    SelectFirst(List, FALSE);
    ok(Count == 0, "Under %ls the selected row differs from the theme's own selected list item in %ld pixels, first at %ld,%ld\n",
       ThemeUnderTest, Count, Wrong.x, Wrong.y);
}

static VOID
CheckThemedGrid(IShellView *View, HWND List, COLORREF Back)
{
    const UINT Dpi = GetDpiForWindow(List) ? GetDpiForWindow(List) : 96;
    const DWORD Spacing = (DWORD)SendMessageW(List, LVM_GETITEMSPACING, FALSE, 0);
    const LONG Left = MulDiv(16, Dpi, 96), Top = MulDiv(6, Dpi, 96);
    RECT Cell, Probe;
    POINT Wrong;
    LONG Count;

    UNREFERENCED_PARAMETER(View);
    SetRect(&Cell, Left, Top, Left + LOWORD(Spacing) - MulDiv(4, Dpi, 96), Top + HIWORD(Spacing) - MulDiv(4, Dpi, 96));
    SetFocus(List);
    SelectFirst(List, TRUE);
    SetRect(&Probe, 0, 0, Cell.right + MulDiv(2, Dpi, 96), Top + MulDiv(8, Dpi, 96));
    Count = ThemedMismatches(List, &Cell, &Probe, Back, &Wrong);
    SelectFirst(List, FALSE);
    ok(Count == 0,
       "Under %ls the selected grid cell differs from the theme's own selected list item in %ld pixels, first at %ld,%ld\n",
       ThemeUnderTest, Count, Wrong.x, Wrong.y);
}

static VOID
RunThemeSelection(PCWSTR Theme)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WCHAR Global[MAX_PATH];
    DWORD Size = sizeof(Global);
    BOOL Had = RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Global,
                            &Size) == ERROR_SUCCESS;

    if (!pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    ThemeUnderTest = Theme;
    ok(pApply(Theme) == S_OK, "The global theme '%ls' could not be applied\n", Theme);
    RunHostView(FVM_DETAILS, 2, CheckThemedRow);
    RunHostView(FVM_ICON, 2, CheckThemedGrid);
    if (Had)
        ok(pApply(Global) == S_OK, "The global theme '%ls' could not be applied again\n", Global);
    else
        pClear();
}

START_TEST(FilesSelectionBreeze)
{
    RunThemeSelection(L"org.kde.breeze.desktop");
}

START_TEST(FilesSelectionOxygen)
{
    RunThemeSelection(L"org.kde.oxygenlight");
}

START_TEST(FilesSelectionLiberNT)
{
    RunThemeSelection(L"org.libernt.default");
}

START_TEST(FilesRows)
{
    ACCENT_STATE State;

    ok(EnterEarzuAccent(&State), "Earzu could not be applied with its default accent\n");
    RunHostView(FVM_DETAILS, 2, CheckRows);
    LeaveEarzuAccent(&State);
}

START_TEST(FilesGrid)
{
    ACCENT_STATE State;

    ok(EnterEarzuAccent(&State), "Earzu could not be applied with its default accent\n");
    RunHostView(FVM_ICON, 25, CheckGrid);
    RunHostView(FVM_DETAILS, 25, CheckGrid);
    LeaveEarzuAccent(&State);
}
