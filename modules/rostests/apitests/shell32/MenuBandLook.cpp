/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the sizes, the colors and the pictures of a menu and of a menu bar
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menuworld.h"
#include <commoncontrols.h>

namespace
{

/* What the screen shows of one entry. Places below 0 count from the right and from the bottom */
class CEntryPicture
{
public:
    SIZE m_Size;

    CEntryPicture(HWND Buttons, int Index)
    {
        HDC Screen = GetDC(NULL);
        RECT Place = {};

        SendMessageW(Buttons, TB_GETITEMRECT, Index, reinterpret_cast<LPARAM>(&Place));
        if (Place.bottom - Place.top == 8)
            Place.right = WidthOf(Buttons);
        m_Size.cx = Place.right - Place.left;
        m_Size.cy = Place.bottom - Place.top;
        MapWindowPoints(Buttons, NULL, reinterpret_cast<POINT *>(&Place), 2);
        m_Target = CreateCompatibleDC(Screen);
        m_Bitmap = CreateCompatibleBitmap(Screen, m_Size.cx, m_Size.cy);
        m_Before = SelectObject(m_Target, m_Bitmap);
        BitBlt(m_Target, 0, 0, m_Size.cx, m_Size.cy, Screen, Place.left, Place.top, SRCCOPY);
        ReleaseDC(NULL, Screen);
    }

    ~CEntryPicture()
    {
        SelectObject(m_Target, m_Before);
        DeleteObject(m_Bitmap);
        DeleteDC(m_Target);
    }

    static LONG WidthOf(HWND Window)
    {
        RECT Client = {};

        GetClientRect(Window, &Client);
        return Client.right;
    }

    COLORREF At(int x, int y) const { return GetPixel(m_Target, x, y); }

    /* How many points of a part have a color */
    int Count(int Left, int Top, int Right, int Bottom, int Color) const
    {
        const COLORREF Wanted = GetSysColor(Color);
        int Found = 0;

        for (int y = FromTop(Top); y < FromTop(Bottom, TRUE); y++)
        {
            for (int x = FromLeft(Left); x < FromLeft(Right, TRUE); x++)
                Found += At(x, y) == Wanted;
        }
        return Found;
    }

    BOOL IsFilled(int Left, int Top, int Right, int Bottom, int Color) const
    {
        const int Width = FromLeft(Right, TRUE) - FromLeft(Left), Height = FromTop(Bottom, TRUE) - FromTop(Top);

        return Count(Left, Top, Right, Bottom, Color) == Width * Height;
    }

private:
    HDC m_Target;
    HBITMAP m_Bitmap;
    HGDIOBJ m_Before;

    int FromLeft(int x, BOOL End = FALSE) const { return x < 0 || (End && !x) ? m_Size.cx + x : x; }
    int FromTop(int y, BOOL End = FALSE) const { return y < 0 || (End && !y) ? m_Size.cy + y : y; }
};

/* Smoothed letters have few points with the full color */
#define ok_text(Points) do { const int Found = (Points); ok(Found > 15, "only %d points of a text\n", Found); } while (0)

/* Changes a setting of the desktop until the end of the test */
class CSetting
{
public:
    CSetting(UINT Get, UINT Set, BOOL InPointer) : m_Set(Set), m_InPointer(InPointer) { SystemParametersInfoW(Get, 0, &m_Before, 0); }
    ~CSetting() { Use(m_Before); }
    void Use(BOOL Value)
    {
        SystemParametersInfoW(m_Set, m_InPointer ? 0 : Value, m_InPointer ? reinterpret_cast<PVOID>(static_cast<ULONG_PTR>(Value)) : NULL, 0);
    }

private:
    const UINT m_Set;
    const BOOL m_InPointer;
    BOOL m_Before = FALSE;
};

SIZE TextSize(HWND Buttons, PCWSTR Text)
{
    HDC Target = GetDC(Buttons);
    HGDIOBJ Before = SelectObject(Target, reinterpret_cast<HFONT>(SendMessageW(Buttons, WM_GETFONT, 0, 0)));
    RECT Room = {};
    SIZE Size;

    DrawTextW(Target, Text, -1, &Room, DT_CALCRECT | DT_SINGLELINE);
    SelectObject(Target, Before);
    ReleaseDC(Buttons, Target);
    Size.cx = Room.right;
    Size.cy = Room.bottom;
    return Size;
}

LONG FontHeight()
{
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };

    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    return abs(Metrics.lfMenuFont.lfHeight);
}

/* The arrow: each column is two points shorter than the one before it */
void CheckArrow(const CEntryPicture &Entry, PCSTR Name, int Color, int Behind)
{
    const int Height = (GetSystemMetrics(SM_CXMENUCHECK) / 2) | 1, Width = (Height + 1) / 2;
    const int Left = Entry.m_Size.cx - FontHeight() / 2 - Width, Top = (Entry.m_Size.cy - Height) / 2;

    for (int i = 0; i < Width; i++)
    {
        ok(Entry.IsFilled(Left + i, Top + i, Left + i + 1, Top + Height - i, Color), "%s: column %d of the arrow\n", Name, i);
        ok(Entry.IsFilled(Left + i, 2, Left + i + 1, Top + i, Behind), "%s: above column %d\n", Name, i);
        ok(Entry.IsFilled(Left + i, Top + Height - i, Left + i + 1, -2, Behind), "%s: below column %d\n", Name, i);
    }
    ok(Entry.IsFilled(Left + Width, 2, -2, -2, Behind), "%s: right of the arrow\n", Name);
    ok(Entry.IsFilled(Left - 4, 2, Left, -2, Behind), "%s: left of the arrow\n", Name);
}

/* Each point of the dark text has a light one to the right below it, or another dark one */
void CheckGreyText(const CEntryPicture &Entry, int Left)
{
    const COLORREF Dark = GetSysColor(COLOR_3DSHADOW), Light = GetSysColor(COLOR_3DHILIGHT);
    int Without = 0;

    ok(Entry.Count(Left, 1, -1, -1, COLOR_3DSHADOW) > 20, "only %d dark points\n", Entry.Count(Left, 1, -1, -1, COLOR_3DSHADOW));
    ok(Entry.Count(Left, 1, -1, -1, COLOR_3DHILIGHT) > 20, "only %d light points\n", Entry.Count(Left, 1, -1, -1, COLOR_3DHILIGHT));
    for (int y = 1; y < Entry.m_Size.cy - 2; y++)
    {
        for (int x = Left; x < Entry.m_Size.cx - 2; x++)
            Without += Entry.At(x, y) == Dark && Entry.At(x + 1, y + 1) != Dark && Entry.At(x + 1, y + 1) != Light;
    }
    ok_int(Without, 0);
}

/* A menu is as wide as its widest entry, and all rows but the lines have one height */
void TestRowSizes()
{
    static const PCWSTR Texts[] = { L"&Alpha", L"&Beta", NULL, L"&Gamma", L"&Golf", L"&Delta", L"Epsilon" };

    for (int Big = 0; Big < 2; Big++)
    {
        COpenMenu Menu;
        CComPtr<IDeskBand> Desk;
        DESKBANDINFO Info = {};
        LOGFONTW Font = {};
        SIZE Most = {};
        LONG Width, Height, Top = 0;
        HWND Buttons;

        winetest_push_context("big pictures %d", Big);
        Menu.Open(Big);
        Buttons = CMenuWorld::ButtonsOf(Menu.Window);
        ok_hex(GetWindowLongW(Buttons, GWL_STYLE) & ~CCS_VERT, 0x5600784D);
        ok_hex(SendMessageW(Buttons, TB_GETEXTENDEDSTYLE, 0, 0) & ~TBSTYLE_EX_VERTICAL, TBSTYLE_EX_DOUBLEBUFFER);
        ok_int(static_cast<int>(SendMessageW(Buttons, TB_BUTTONCOUNT, 0, 0)), 7);
        GetObjectW(reinterpret_cast<HFONT>(SendMessageW(Buttons, WM_GETFONT, 0, 0)), sizeof(Font), &Font);
        ok_int(abs(Font.lfHeight), FontHeight());

        for (UINT i = 0; i < _countof(Texts); i++)
        {
            const SIZE Size = Texts[i] ? TextSize(Buttons, Texts[i]) : SIZE();

            Most.cx = max(Most.cx, Size.cx);
            Most.cy = max(Most.cy, Size.cy);
        }
        Width = Most.cx + GetSystemMetrics(Big ? SM_CXICON : SM_CXSMICON) + (Big ? 19 : 15) + GetSystemMetrics(SM_CXMENUCHECK) + FontHeight() / 2;
        Height = Big ? max(GetSystemMetrics(SM_CYICON), Most.cy) : max(GetSystemMetrics(SM_CYSMICON), Most.cy) + 4;
        for (UINT i = 0; i < _countof(Texts); i++)
        {
            TBBUTTON Button = {};
            RECT Place = {};

            SendMessageW(Buttons, TB_GETITEMRECT, i, reinterpret_cast<LPARAM>(&Place));
            SendMessageW(Buttons, TB_GETBUTTON, i, reinterpret_cast<LPARAM>(&Button));
            ok(Place.top == Top && Place.bottom == Top + (Texts[i] ? Height : 8), "entry %u: from %ld to %ld\n", i, Place.top, Place.bottom);
            ok(Place.left == 0 && (!Texts[i] || Place.right == Width), "entry %u: from %ld to %ld, expected %ld\n", i, Place.left, Place.right, Width);
            ok((Button.fsStyle & BTNS_SEP) == (Texts[i] ? 0 : BTNS_SEP), "entry %u: style %x\n", i, Button.fsStyle);
            ok((Button.fsState & TBSTATE_ENABLED) == (Texts[i] && i != 5 ? TBSTATE_ENABLED : 0), "entry %u: state %x\n", i, Button.fsState);
            Top = Place.bottom;
        }

        ok_hex(Menu.Band->QueryInterface(IID_PPV_ARG(IDeskBand, &Desk)), S_OK);
        Info.dwMask = DBIM_MINSIZE | DBIM_MAXSIZE | DBIM_TITLE | DBIM_MODEFLAGS;
        ok_hex(Desk->GetBandInfo(0, 0, &Info), S_OK);
        ok_hex(Info.dwMask, DBIM_MINSIZE | DBIM_MAXSIZE | DBIM_MODEFLAGS);
        ok_int(Info.ptMinSize.x, Width);
        ok_int(Info.ptMinSize.y, Top);
        ok_int(Info.ptMaxSize.x, Width);
        ok_int(Info.ptMaxSize.y, Top);
        Desk.Release();
        Menu.Close();
        winetest_pop_context();
    }
}

void TestRowColors()
{
    CSetting Flat(SPI_GETFLATMENU, SPI_SETFLATMENU, TRUE);
    const int TextLeft = GetSystemMetrics(SM_CXSMICON) + 9;

    for (int i = 0; i < 2; i++)
    {
        COpenMenu Menu;
        HWND Buttons;

        winetest_push_context("flat %d", i);
        Flat.Use(i);
        Menu.Open();
        Buttons = CMenuWorld::ButtonsOf(Menu.Window);
        {
            const CEntryPicture Plain(Buttons, 1), Line(Buttons, 2), Grey(Buttons, 5);

            ok(Plain.IsFilled(0, 0, TextLeft, 0, COLOR_MENU), "left of the text\n");
            ok_text(Plain.Count(TextLeft, 0, 0, 0, COLOR_MENUTEXT));
            CheckArrow(Plain, "plain", COLOR_MENUTEXT, COLOR_MENU);
            ok(Line.IsFilled(0, 0, 0, 3, COLOR_MENU), "above the line\n");
            ok(Line.IsFilled(0, 3, 2, 5, COLOR_MENU), "left of the line\n");
            ok(Line.IsFilled(-2, 3, 0, 5, COLOR_MENU), "right of the line\n");
            ok(Line.IsFilled(2, 3, -2, 4, COLOR_3DSHADOW), "the line\n");
            ok(Line.IsFilled(2, 4, -2, 5, i ? COLOR_MENU : COLOR_3DHILIGHT), "the light below the line\n");
            ok(Line.IsFilled(0, 5, 0, 0, COLOR_MENU), "below the line\n");
            ok(Grey.IsFilled(0, 0, TextLeft, 0, COLOR_MENU), "left of the grey text\n");
            CheckGreyText(Grey, TextLeft);
        }
        Menu.Mouse(0, Menu.PlaceOf(1), 60);
        {
            const CEntryPicture Marked(Buttons, 1);
            const int Behind = i ? COLOR_MENUHILIGHT : COLOR_HIGHLIGHT;

            ok(Marked.IsFilled(0, 0, 0, 1, COLOR_HIGHLIGHT) && Marked.IsFilled(0, -1, 0, 0, COLOR_HIGHLIGHT), "edge above or below\n");
            ok(Marked.IsFilled(0, 0, 1, 0, COLOR_HIGHLIGHT) && Marked.IsFilled(-1, 0, 0, 0, COLOR_HIGHLIGHT), "edge on a side\n");
            ok(Marked.IsFilled(1, 1, TextLeft, -1, Behind), "left of the marked text\n");
            ok_text(Marked.Count(TextLeft, 1, 0, -1, COLOR_HIGHLIGHTTEXT));
            CheckArrow(Marked, "marked", i ? COLOR_MENUTEXT : COLOR_HIGHLIGHTTEXT, Behind);
        }
        Menu.Mouse(0, Menu.PlaceOf(5), 60);
        {
            const CEntryPicture Grey(Buttons, 5);

            ok(Grey.IsFilled(0, 0, TextLeft, 0, COLOR_MENU), "left of the grey text below the mouse\n");
            CheckGreyText(Grey, TextLeft);
        }
        Menu.Close();
        winetest_pop_context();
    }
}

/* Says the same about every entry, or nothing */
class CLookOwner : public CMenuOwner
{
public:
    HRESULT m_Answer = S_FALSE;
    DWORD m_Added = 0, m_Removed = 0;
    CHAR m_Asked[256] = "";

    STDMETHODIMP CallbackSM(LPSMDATA Menu, UINT Message, WPARAM, LPARAM lParam) override
    {
        SMINFO *Info = reinterpret_cast<SMINFO *>(lParam);
        const SIZE_T Used = strlen(m_Asked);

        if (Message != SMC_GETINFO)
            return S_FALSE;
        /* The picture alone can be asked for again at any time */
        if (Info->dwMask != SMIM_ICON)
        {
            StringCchPrintfA(m_Asked + Used, _countof(m_Asked) - Used, "%u(%lx,%lx,%lx,%d) ", Menu->uId, Info->dwMask, Info->dwType, Info->dwFlags, Info->iIcon);
        }
        Info->dwFlags = (Info->dwFlags | m_Added) & ~m_Removed;
        return m_Answer;
    }
};

/* Columns of three points that go down to the third one and up again behind it */
void CheckCheck(const CEntryPicture &Entry, int Color, int Behind)
{
    const int Size = (GetSystemMetrics(SM_CXMENUCHECK) / 2) | 1, Start = (Entry.m_Size.cy - Size) / 2;
    int Wrong = 0;

    for (int y = 0; y < Size; y++)
    {
        for (int x = 0; x < Size; x++)
        {
            const int Top = Size - Size / 2 - abs(x - (Size / 2 - 1));
            const BOOL In = y >= Top && y < Top + Size / 2;

            Wrong += Entry.At(Start + x, Start + y) != GetSysColor(In ? Color : Behind);
        }
    }
    ok(!Wrong, "%d points of the check are wrong\n", Wrong);
}

/* What the menu of the system says about an entry is where the owner starts. Its changes count whatever it answers */
void TestOwnerFlags()
{
    static const struct { PCSTR Name; HRESULT Answer; DWORD Added, Removed; BYTE Plain, Grey; int Image; } Rows[] =
    {
        { "nothing", S_FALSE, 0, 0, TBSTATE_ENABLED, 0, -1 },
        { "a picture", S_OK, 0, 0, TBSTATE_ENABLED, 0, 0 },
        { "all grey", S_OK, SMIF_DISABLED, 0, 0, 0, 0 },
        { "all grey, without an answer", S_FALSE, SMIF_DISABLED, 0, 0, 0, -1 },
        { "all grey, with an error", E_NOTIMPL, SMIF_DISABLED, 0, 0, 0, -1 },
        { "none grey", S_FALSE, 0, SMIF_DISABLED, TBSTATE_ENABLED, TBSTATE_ENABLED, -1 },
        { "hidden", S_FALSE, SMIF_HIDDEN, 0, TBSTATE_ENABLED | TBSTATE_HIDDEN, TBSTATE_HIDDEN, -1 },
    };
    CSetting Flat(SPI_GETFLATMENU, SPI_SETFLATMENU, TRUE);

    for (const auto &Row : Rows)
    {
        TBBUTTON Plain = {}, Grey = {};
        CLookOwner Owner;
        COpenMenu Menu;
        HWND Buttons;

        winetest_push_context("%s", Row.Name);
        Owner.m_Answer = Row.Answer;
        Owner.m_Added = Row.Added;
        Owner.m_Removed = Row.Removed;
        Menu.Open(FALSE, NULL, NULL, &Owner);
        ok(!strcmp(Owner.m_Asked, "1(7,2,0,0) 2(7,2,8,0) 0(7,1,100,0) 3(7,2,0,0) 4(7,2,0,0) 5(7,2,100,0) 6(7,2,0,0) "), "asked '%s'\n", Owner.m_Asked);
        Buttons = CMenuWorld::ButtonsOf(Menu.Window);
        SendMessageW(Buttons, TB_GETBUTTON, 0, reinterpret_cast<LPARAM>(&Plain));
        SendMessageW(Buttons, TB_GETBUTTON, 5, reinterpret_cast<LPARAM>(&Grey));
        ok_hex(Plain.fsState & (TBSTATE_ENABLED | TBSTATE_HIDDEN), Row.Plain);
        ok_hex(Grey.fsState & (TBSTATE_ENABLED | TBSTATE_HIDDEN), Row.Grey);
        ok_int(static_cast<int>(Plain.iBitmap), Row.Image);
        Menu.Close();
        winetest_pop_context();
    }

    for (int i = 0; i < 4; i++)
    {
        const int Marked = !(i & 1) ? COLOR_HIGHLIGHT : COLOR_MENUHILIGHT, New = i == 3 ? COLOR_INFOBK : COLOR_MENU;
        CLookOwner Owner;
        COpenMenu Menu;
        HWND Buttons;

        winetest_push_context("checks %d", i);
        Flat.Use(i & 1);
        Owner.m_Added = SMIF_CHECKED | (i == 3 ? SMIF_NEW : 0);
        Menu.Open(i == 2, NULL, NULL, &Owner);
        Menu.Mouse(0, Menu.PlaceOf(1), 60);
        Buttons = CMenuWorld::ButtonsOf(Menu.Window);
        {
            const CEntryPicture Plain(Buttons, 0), Lit(Buttons, 1), Grey(Buttons, 5);

            CheckCheck(Plain, COLOR_MENUTEXT, New);
            CheckCheck(Lit, i & 1 ? COLOR_MENUTEXT : COLOR_HIGHLIGHTTEXT, Marked);
            CheckCheck(Grey, COLOR_MENUTEXT, New);
            ok(Plain.IsFilled(0, 0, 0, 2, New) && Plain.IsFilled(0, -2, 0, 0, New), "above or below the text\n");
        }
        Menu.Close();
        winetest_pop_context();
    }
}

/* The arrow and the keys go by what the owner says. Without a menu nothing opens then */
void TestMenuFlag()
{
    CSetting Flat(SPI_GETFLATMENU, SPI_SETFLATMENU, TRUE);

    Flat.Use(TRUE);
    for (int i = 0; i < 2; i++)
    {
        CLookOwner Owner;
        COpenMenu Menu;

        winetest_push_context("menus %d", i);
        Owner.m_Added = i ? SMIF_SUBMENU : 0;
        Owner.m_Removed = i ? 0 : SMIF_SUBMENU;
        Menu.Open(FALSE, NULL, NULL, &Owner);
        Menu.Key(VK_DOWN);
        if (!i)
            Menu.Key(VK_DOWN);
        {
            const CEntryPicture Entry(CMenuWorld::ButtonsOf(Menu.Window), i ? 0 : 1);

            if (i)
                CheckArrow(Entry, "with the flag", COLOR_MENUTEXT, COLOR_MENUHILIGHT);
            else
                ok(Entry.IsFilled(-16, 1, -1, -1, COLOR_MENUHILIGHT), "an arrow\n");
        }
        Menu.Key(VK_RIGHT);
        ok(!strcmp(Menu.Menus(), i ? "0 " : "1 "), "right: menus '%s'\n", Menu.State);
        Menu.Key(VK_RETURN);
        ok(!strcmp(Menu.Menus(), i ? "0 " : ""), "return: menus '%s'\n", Menu.State);
        Menu.Close();
        winetest_pop_context();
    }
}

/* The picture stands in the middle of the row, two points from the left. A grey entry has it without colors */
void TestPictures()
{
    for (int Big = 0; Big < 2; Big++)
    {
        const int Width = GetSystemMetrics(Big ? SM_CXICON : SM_CXSMICON), Height = GetSystemMetrics(Big ? SM_CYICON : SM_CYSMICON);
        static const int Entries[] = { 0, 1, 5 };
        SHFILEINFOW Info = {};
        CComPtr<IImageList> Pictures;
        COpenMenu Menu;
        HWND Buttons;

        SHGetFileInfoW(L"x", FILE_ATTRIBUTE_DIRECTORY, &Info, sizeof(Info), SHGFI_SYSICONINDEX | SHGFI_USEFILEATTRIBUTES);
        Menu.Owner.m_Image = Info.iIcon;
        ok_hex(SHGetImageList(Big ? SHIL_LARGE : SHIL_SMALL, IID_PPV_ARG(IImageList, &Pictures)), S_OK);
        Menu.Open(Big);
        Buttons = CMenuWorld::ButtonsOf(Menu.Window);
        for (int i : Entries)
        {
            const CEntryPicture Entry(Buttons, i);
            const int Top = (Entry.m_Size.cy - Height) / 2;
            HDC Screen = GetDC(NULL), Target = CreateCompatibleDC(Screen);
            HBITMAP Bitmap = CreateCompatibleBitmap(Screen, Width, Height);
            HGDIOBJ Before = SelectObject(Target, Bitmap);
            IMAGELISTDRAWPARAMS Draw = { sizeof(Draw) };
            RECT Room = { 0, 0, Width, Height };
            int Wrong = 0;

            FillRect(Target, &Room, GetSysColorBrush(COLOR_MENU));
            Draw.himl = IImageListToHIMAGELIST(Pictures.p);
            Draw.i = Info.iIcon;
            Draw.hdcDst = Target;
            Draw.rgbBk = CLR_NONE;
            Draw.rgbFg = CLR_NONE;
            Draw.fStyle = ILD_TRANSPARENT;
            Draw.fState = i == 5 ? ILS_SATURATE : ILS_NORMAL;
            ok_hex(Pictures->Draw(&Draw), S_OK);
            for (int y = 0; y < Height; y++)
            {
                for (int x = 0; x < Width; x++)
                    Wrong += GetPixel(Target, x, y) != Entry.At(2 + x, Top + y);
            }
            ok(!Wrong, "big pictures %d, entry %d: %d points differ\n", Big, i, Wrong);
            SelectObject(Target, Before);
            DeleteObject(Bitmap);
            DeleteDC(Target);
            ReleaseDC(NULL, Screen);
        }
        Menu.Close();
    }
}

/* The entries of a menu bar stand side by side. It starts in the corner of its window, wherever the room for it is */
void TestBarSizes()
{
    static const PCWSTR Texts[] = { L"&Alpha", L"&Beta", NULL, L"&Gamma", L"&Golf", L"&Delta", L"Epsilon" };
    static const RECT Rooms[] = { { 0, 0, 500, 60 }, { 20, 20, 450, 60 }, { 30, 5, 400, 12 } };
    LONG Height = 0;

    for (const RECT &Wanted : Rooms)
    {
        CComPtr<IMenuPopup> Popup;
        RECT Room = Wanted, Place = {};
        CMenuBar Bar;
        HWND Buttons;

        winetest_push_context("room at %ld,%ld", Wanted.left, Wanted.top);
        Bar.Open(CMenuWorld::MakeEntries());
        Buttons = CMenuWorld::ButtonsOf(Bar.OwnerWindow);
        ok_hex(GetWindowLongW(Buttons, GWL_STYLE), 0x5600D84D);
        ok_hex(SendMessageW(Buttons, TB_GETEXTENDEDSTYLE, 0, 0), TBSTYLE_EX_DOUBLEBUFFER);
        Height = TextSize(Buttons, L"&Gamma").cy + 6;
        ok_hex(Bar.Band->QueryInterface(IID_PPV_ARG(IMenuPopup, &Popup)), S_OK);
        {
            CComPtr<IDeskBand> Desk;
            DESKBANDINFO Info = {};
            LONG First = 0, All = 0;

            for (UINT i = 0; i < _countof(Texts); i++)
            {
                All += Texts[i] ? TextSize(Buttons, Texts[i]).cx + 16 : 12;
                First = i ? First : All;
            }
            ok_hex(Bar.Band->QueryInterface(IID_PPV_ARG(IDeskBand, &Desk)), S_OK);
            Info.dwMask = DBIM_MINSIZE | DBIM_ACTUAL;
            ok_hex(Desk->GetBandInfo(0, 0, &Info), S_OK);
            ok_int(Info.ptMinSize.x, First);
            ok_int(Info.ptMinSize.y, Height + 2);
            ok_int(Info.ptActual.x, All);
            ok_int(Info.ptActual.y, Height + 2);
        }
        ok_hex(Popup->OnPosRectChangeDB(&Room), S_OK);
        GetWindowRect(Buttons, &Place);
        MapWindowPoints(NULL, Bar.OwnerWindow, reinterpret_cast<POINT *>(&Place), 2);
        ok_int(Place.left, 0);
        ok_int(Place.top, 0);
        ok_int(Place.right, Wanted.right);
        ok_int(Place.bottom, min(Height + 2, Wanted.bottom - Wanted.top));
        Bar.Settle(50);

        ok_int(static_cast<int>(SendMessageW(Buttons, TB_BUTTONCOUNT, 0, 0)), 7);
        for (LONG i = 0, Left = 0; i < static_cast<LONG>(_countof(Texts)); i++)
        {
            const LONG Width = Texts[i] ? TextSize(Buttons, Texts[i]).cx + 16 : 12;
            RECT Entry = {};

            SendMessageW(Buttons, TB_GETITEMRECT, i, reinterpret_cast<LPARAM>(&Entry));
            ok(Entry.left == Left && Entry.right == Left + Width, "entry %ld: from %ld to %ld, expected %ld to %ld\n", i, Entry.left, Entry.right, Left, Left + Width);
            ok(Entry.top == 0 && Entry.bottom == Height, "entry %ld: from %ld to %ld, expected %ld\n", i, Entry.top, Entry.bottom, Height);
            Left += Width;
        }
        Popup.Release();
        Bar.Close();
        winetest_pop_context();
    }
}

/* A flat bar shows where the user is with a color, another one with an edge that is down as long as the menu is open */
void TestBarColors()
{
    CSetting Flat(SPI_GETFLATMENU, SPI_SETFLATMENU, TRUE);
    RECT Wanted = { 0, 0, 500, 60 };

    for (int i = 0; i < 2; i++)
    {
        CComPtr<IMenuPopup> Popup;
        TBBUTTON Button = {};
        CMenuBar Bar;
        HWND Buttons;
        int TextTop = 0;

        winetest_push_context("flat bar %d", i);
        Flat.Use(i);
        Bar.Open(CMenuWorld::MakeEntries());
        ok_hex(Bar.Band->QueryInterface(IID_PPV_ARG(IMenuPopup, &Popup)), S_OK);
        ok_hex(Popup->OnPosRectChangeDB(&Wanted), S_OK);
        Bar.Settle(50);
        Buttons = CMenuWorld::ButtonsOf(Bar.OwnerWindow);
        {
            const CEntryPicture Plain(Buttons, 1), Line(Buttons, 2), Grey(Buttons, 5);

            ok(Plain.IsFilled(0, 0, 8, 0, COLOR_BTNFACE) && Plain.IsFilled(-8, 0, 0, 0, COLOR_BTNFACE), "beside the text\n");
            ok_text(Plain.Count(8, 0, -8, 0, COLOR_MENUTEXT));
            while (TextTop < Plain.m_Size.cy && !Plain.Count(8, TextTop, -8, TextTop + 1, COLOR_MENUTEXT))
                TextTop++;
            ok(Line.IsFilled(5, 2, 6, -2, COLOR_3DSHADOW), "the line\n");
            ok(Line.IsFilled(6, 2, 7, -2, COLOR_3DHILIGHT), "the light beside the line\n");
            ok(Line.IsFilled(0, 0, 5, 0, COLOR_BTNFACE) && Line.IsFilled(7, 0, 0, 0, COLOR_BTNFACE), "beside the line\n");
            ok(Line.IsFilled(5, 0, 7, 2, COLOR_BTNFACE) && Line.IsFilled(5, -2, 7, 0, COLOR_BTNFACE), "above or below the line\n");
            CheckGreyText(Grey, 8);
        }
        for (int Open = 0; Open < 2; Open++)
        {
            winetest_push_context("open %d", Open);
            Bar.Hover(1);
            if (Open)
            {
                Bar.Press(1);
                Bar.Release(1);
            }
            SendMessageW(Buttons, TB_GETBUTTON, 1, reinterpret_cast<LPARAM>(&Button));
            ok_hex(Button.fsState & TBSTATE_PRESSED, Open ? TBSTATE_PRESSED : 0);
            {
                const CEntryPicture Lit(Buttons, 1);
                const int Above = Open ? COLOR_3DSHADOW : COLOR_3DHILIGHT, Below = Open ? COLOR_3DHILIGHT : COLOR_3DSHADOW;
                const int TextColor = i ? COLOR_HIGHLIGHTTEXT : COLOR_MENUTEXT;

                if (i)
                {
                    ok(Lit.IsFilled(0, 0, 8, 0, COLOR_HIGHLIGHT) && Lit.IsFilled(-8, 0, 0, 0, COLOR_HIGHLIGHT), "beside the text\n");
                    ok(Lit.IsFilled(8, 0, -8, 3, COLOR_HIGHLIGHT) && Lit.IsFilled(8, -3, -8, 0, COLOR_HIGHLIGHT), "above or below the text\n");
                }
                else
                {
                    ok(Lit.IsFilled(0, 0, -1, 1, Above) && Lit.IsFilled(0, 0, 1, -1, Above), "the edges above and on the left\n");
                    ok(Lit.IsFilled(0, -1, 0, 0, Below) && Lit.IsFilled(-1, 0, 0, 0, Below), "the edges below and on the right\n");
                    ok(Lit.IsFilled(1, 1, 8, -1, COLOR_BTNFACE), "inside\n");
                }
                ok_text(Lit.Count(8, 1, -7, -1, TextColor));
                TextTop += Open && !i;
                ok(!Lit.Count(8, 1, -8, TextTop, TextColor), "the text starts too high\n");
                ok(Lit.Count(8, TextTop, -8, TextTop + 1, TextColor) > 0, "the text does not start at %d\n", TextTop);
            }
            winetest_pop_context();
        }
        Bar.Key(VK_ESCAPE);
        SendMessageW(Buttons, TB_GETBUTTON, 1, reinterpret_cast<LPARAM>(&Button));
        ok_hex(Button.fsState & TBSTATE_PRESSED, 0);
        Popup.Release();
        Bar.Close();
        winetest_pop_context();
    }
}

/* The entries of both menus stand side by side, with the edges of the second one on the first one */
void TestPlaceBelow()
{
    CSetting Flat(SPI_GETFLATMENU, SPI_SETFLATMENU, TRUE);

    for (int i = 0; i < 2; i++)
    {
        RECT Entry = {}, Below = {};
        COpenMenu Menu;
        HWND Buttons;

        Flat.Use(i);
        Menu.Open();
        Menu.Key('B');
        Buttons = CMenuWorld::ButtonsOf(Menu.Window);
        SendMessageW(Buttons, TB_GETITEMRECT, 1, reinterpret_cast<LPARAM>(&Entry));
        MapWindowPoints(Buttons, NULL, reinterpret_cast<POINT *>(&Entry), 2);
        ok(CMenuWorld::FindMenu(0) != Menu.Window, "no menu below\n");
        GetWindowRect(CMenuWorld::ButtonsOf(CMenuWorld::FindMenu(0)), &Below);
        ok(Below.left == Entry.right && Below.top == Entry.top, "flat %d: the menu is at %ld,%ld, expected %ld,%ld\n", i, Below.left, Below.top, Entry.right, Entry.top);
        Menu.Close();
    }
}

}

/* The line around a menu: two colours with a border of its own, one colour with flat menus. Commands 3 and 4 of CGID_MenuDeskBar choose it */
static void TestFrame()
{
    enum { Same = COLOR_MENU };
    static const struct { PCSTR Name; DWORD Command, Option; int Above, Below, AboveInside, BelowInside; } Rows[] =
    {
        { "flat", 4, 1, COLOR_3DSHADOW, COLOR_3DSHADOW, Same, Same },
        { "thin", 3, 1, COLOR_3DLIGHT, COLOR_3DDKSHADOW, Same, Same },
        { "raised", 3, 0, COLOR_3DLIGHT, COLOR_3DDKSHADOW, COLOR_3DHILIGHT, COLOR_3DSHADOW }
    };
    CComPtr<IOleCommandTarget> Target;
    COpenMenu Menu;
    RECT Place;

    Menu.Open();
    ok_hex(Menu.Popup->QueryInterface(IID_PPV_ARG(IOleCommandTarget, &Target)), S_OK);
    for (const auto &Row : Rows)
    {
        if (Row.Command == 3)
            Target->Exec(&CGID_MenuDeskBar, 4, 0, NULL, NULL);
        Target->Exec(&CGID_MenuDeskBar, Row.Command, Row.Option, NULL, NULL);
        RedrawWindow(Menu.Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        Menu.Settle(30);
        GetWindowRect(Menu.Window, &Place);

        const int Right = Place.right - Place.left - 1, Bottom = Place.bottom - Place.top - 1;
        const struct { int x, y, Colour; } Points[] =
        {
            { 0, Bottom / 2, Row.Above }, { 1, Bottom / 2, Row.AboveInside }, { Right / 2, 0, Row.Above }, { Right / 2, 1, Row.AboveInside },
            { Right, Bottom / 2, Row.Below }, { Right - 1, Bottom / 2, Row.BelowInside }, { Right / 2, Bottom, Row.Below },
            { Right / 2, Bottom - 1, Row.BelowInside }, { 0, 0, Row.Above }, { Right, 0, Row.Below }, { 0, Bottom, Row.Below }, { Right, Bottom, Row.Below }
        };
        const HDC Screen = GetWindowDC(Menu.Window);

        for (const auto &Point : Points)
            ok(GetPixel(Screen, Point.x, Point.y) == GetSysColor(Point.Colour), "%s: %d,%d is %lx, not %lx\n", Row.Name, Point.x, Point.y,
               GetPixel(Screen, Point.x, Point.y), GetSysColor(Point.Colour));
        ReleaseDC(Menu.Window, Screen);
    }
    Target.Release();
    Menu.Close();
}

START_TEST(MenuBandLook)
{
    CSetting Smooth(SPI_GETFONTSMOOTHING, SPI_SETFONTSMOOTHING, FALSE);

    CoInitialize(NULL);
    Smooth.Use(FALSE);
    TestRowSizes();
    TestRowColors();
    TestPictures();
    TestOwnerFlags();
    TestMenuFlag();
    TestBarSizes();
    TestBarColors();
    TestPlaceBelow();
    TestFrame();
    CoUninitialize();
}
