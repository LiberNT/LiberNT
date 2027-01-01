/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     View window: loading, painting, scrolling, links and forms
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntwebp.h"
#include "pagelayout.h"
#include "pagescripts.h"
#include "pagestyle.h"
#include "fieldbox.h"
#include "resource.h"

#include <objbase.h>
#include <commctrl.h>
#include <windowsx.h>
#include <uxtheme.h>
#include <litehtml/render_item.h>
#include <algorithm>
#include <cassert>
#include <cstring>

#define LNTWEB_CLASS L"LiberNTWebView"
#define LNTWEB_SENT_HISTORY 32
#define LNTWEB_CONTROL_ID 2000
#define LNTWEB_LINE 40
#define LNTWEB_COMBO_DROP 200
#define LNTWEB_MESSAGE_BOX_TITLE 2213

namespace lntweb
{

struct LoadJob
{
    HWND Hwnd = nullptr;
    LONG Sequence = 0;
    std::string Html;
    std::string Url;
    std::shared_ptr<Resources> Cache;
    int Width = 0;
    int Height = 0;
    int Dpi = 0;
};

/* What the window shows once it is painted; gone as soon as something else than a new page changes that */
struct DrawnPage
{
    DrawnPage(int ViewWidth, int ViewHeight, int Scrolled)
        : List(ViewWidth, ViewHeight), Width(ViewWidth), Height(ViewHeight), ScrollY(Scrolled)
    {
    }

    DrawList List;
    int Width, Height, ScrollY;
};

struct View
{
    HWND Hwnd = nullptr;
    LNTWEB_HOST Host = {};
    std::unique_ptr<Container> Owner;
    std::shared_ptr<litehtml::document> Document;
    std::vector<std::shared_ptr<Control>> Controls;
    std::vector<std::vector<std::string>> OptionValues;
    std::shared_ptr<Resources> Cache;
    std::shared_ptr<Script> Engine;
    std::shared_ptr<LayoutSnapshot> Snapshot;
    std::string Html;
    PageState State;
    unsigned Changes = 0;
    ViewSink *Sink = nullptr;
    bool WakePosted = false;
    std::map<std::string, std::deque<std::string>> Sent;
    std::string FocusText;
    std::string HoverUrl;
    std::string Url;
    std::string HoverId;
    std::string PressId;
    BoxPositions Places;
    WheelTarget Wheel;
    KeyTarget Keys;
    POINT Press = {};
    LONG Sequence = 0;
    LONG Adopted = 0;
    LONG Stamp = 0;
    int ScrollY = 0;
    int ReportedScroll = 0;
    int ContentHeight = 0;
    uint64_t LayoutGeneration = 0;
    int ViewWidth = -1;
    bool Minimized = false;
    int ViewHeight = -1;
    int Dpi = 96;
    bool Tracking = false;
    bool Scripted = false;
    bool Browser = false;
    bool Updating = false;
    bool Pressed = false;
    bool Dragged = false;
    bool DoubleClick = false;
    bool Dialog = false;
    ChildFrames *Frames = nullptr;
    std::unique_ptr<DrawnPage> Drawn;
};

HINSTANCE Module;
static volatile LONG RenderStamp;

LONG
NextRenderStamp()
{
    return InterlockedIncrement(&RenderStamp);
}

LoadResult *
BuildDocument(const std::shared_ptr<Resources> &Cache, const std::string &Html, const std::string &Url, int Width,
              int Height, int Dpi)
{
    LoadResult *Result = new (std::nothrow) LoadResult;

    if (!Result)
        return nullptr;
    try
    {
        Result->Owner.reset(new Container(Cache, Url, Width, Height, Dpi));
        Result->Owner->LoadInlineFontFaces(Html);
        Result->Document = litehtml::document::createFromString(litehtml::estring(Html, litehtml::encoding::utf_8),
                                                                 Result->Owner.get(),
                                                                 std::string(litehtml::master_css) + LNTWEB_PAGE_CSS);
        if (Result->Document)
            LayOut(*Result->Document, Width);
    }
    catch (...)
    {
        Result->Document.reset();
    }
    Result->Html = Html;
    Result->State.Width = Width;
    Result->State.Height = Height;
    return Result;
}

/* The page is of no use anymore when this fails */
bool
ChangeDocument(LoadResult &Page, const std::string &Html)
{
    try
    {
        Page.Owner->LookForImages();
        if (!Page.Document->update_from_string(Html))
            return false;
        LayOut(*Page.Document, Page.State.Width);
        Page.Html = Html;
        Page.Changes++;
        return true;
    }
    catch (...)
    {
        return false;
    }
}

/* Lets a page go that the window does not show anymore */
static void
GiveBack(View *Self, std::unique_ptr<LoadResult> Page, const std::vector<std::shared_ptr<Control>> &Controls)
{
    if (!Self->Engine || !Page->Document || !Page->Owner || !Page->Owner->HasViewport(Page->State.Width, Page->State.Height))
        return;
    for (const auto &Field : Controls)
        Field->Clipped = Field->CutOff = Field->CaretHidden = false;
    Page->Owner->SetClickHandler(nullptr, nullptr);
    try
    {
        Page->Document->on_mouse_leave([](const litehtml::position &) {});
    }
    catch (...)
    {
        return;
    }
    GivePageBack(Self->Engine, std::move(Page));
}

static bool
Inherits(const std::shared_ptr<litehtml::html_tag> &Tag, litehtml::string_id Name)
{
    static const litehtml::inherit Marker{};

    return &Tag->get_property<litehtml::inherit>(Name, false, Marker, 0) != &Marker;
}

static bool
ZIndexAuto(const litehtml::element::ptr &Element)
{
    static const std::optional<int> Auto;
    std::shared_ptr<litehtml::html_tag> Tag = std::dynamic_pointer_cast<litehtml::html_tag>(Element);

    if (!Tag)
        return true;
    if (Inherits(Tag, litehtml::_z_index_))
        return !Element->parent() || ZIndexAuto(Element->parent());
    return !Tag->get_property<std::optional<int>>(litehtml::_z_index_, false, Auto, 0).has_value();
}

static std::string
FontFamily(const litehtml::element::ptr &Element)
{
    static const std::string None;

    for (litehtml::element::ptr Node = Element; Node; Node = Node->parent())
    {
        std::shared_ptr<litehtml::html_tag> Tag = std::dynamic_pointer_cast<litehtml::html_tag>(Node);

        if (!Tag || Inherits(Tag, litehtml::_font_family_))
            continue;
        const std::string &Family = Tag->get_property<std::string>(litehtml::_font_family_, false, None, 0);
        if (&Family != &None)
            return Family;
    }
    return Element->get_document()->container()->get_default_font_name();
}

static std::string
ColorText(const litehtml::web_color &Color)
{
    static const char Digits[] = "0123456789abcdef";
    const litehtml::byte Parts[] = { Color.red, Color.green, Color.blue };
    std::string Text = "#";

    for (litehtml::byte Part : Parts)
    {
        Text += Digits[Part >> 4];
        Text += Digits[Part & 15];
    }
    return Text;
}

static void
AddBoxes(const litehtml::element::ptr &Element, bool InFixed, const ScrollAreas &Areas, std::vector<ElementBox> &Boxes)
{
    std::shared_ptr<litehtml::render_item> Item = Element->get_render_item();
    bool Fixed = InFixed;

    if (Item && Element->css().get_display() != litehtml::display_none)
    {
        bool Own = Element->css().get_position() == litehtml::element_position_fixed;
        const char *Id = Element->get_attr("data-lntid");

        Fixed = InFixed || Own;
        if (Id)
        {
            litehtml::position Place = Element->get_placement();
            const litehtml::margins &Padding = Item->get_paddings();
            const litehtml::margins &Border = Item->get_borders();
            ElementBox Box;

            Box.Id = Id;
            Box.X = Place.x - Padding.left - Border.left;
            Box.Y = Place.y - Padding.top - Border.top;
            Box.Width = Place.width + Padding.width() + Border.width();
            Box.Height = Place.height + Padding.height() + Border.height();
            Box.BorderLeft = Border.left;
            Box.BorderTop = Border.top;
            if (Element->css().get_display() == litehtml::display_inline)
                Box.Lines = LineBoxes(Element);
            Box.Texts = TextBoxes(Element);
            if (!Box.Lines.empty())
            {
                double Right = Box.Lines[0].right(), Bottom = Box.Lines[0].bottom();

                Box.X = Box.Lines[0].x;
                Box.Y = Box.Lines[0].y;
                for (const auto &Line : Box.Lines)
                {
                    Box.X = std::min(Box.X, (double)Line.x);
                    Box.Y = std::min(Box.Y, (double)Line.y);
                    Right = std::max(Right, (double)Line.right());
                    Bottom = std::max(Bottom, (double)Line.bottom());
                }
                Box.Width = Right - Box.X;
                Box.Height = Bottom - Box.Y;
            }
            auto Area = Areas.find(Element.get());
            if (Area != Areas.end())
                Box.Area = Area->second;
            Box.Positioned = Element->css().get_position() != litehtml::element_position_static;
            Box.Fixed = Own;
            Box.InFixed = Fixed;
            Box.ZAuto = ZIndexAuto(Element);
            Box.ZIndex = Element->css().get_z_index();
            Box.Layer = Element->is_float() ? 1 : Element->is_inline_box() ? 3 : Element->is_inline() ? 2 : 0;
            Box.FontFamily = FontFamily(Element);
            Box.FontSize = Element->css().get_font_size();
            Box.Color = ColorText(Element->css().get_color());
            Boxes.push_back(std::move(Box));
        }
    }
    for (const auto &Child : Element->children())
        AddBoxes(Child, Fixed, Areas, Boxes);
}

static void
RecordLayout(LayoutSnapshot &Snapshot, const std::shared_ptr<litehtml::document> &Document, const std::string &Html,
             const BoxPositions &Places)
{
    std::vector<ElementBox> Boxes;
    std::map<std::string, size_t> Index;
    double DefaultFontSize = 0;

    if (Document && Document->root())
        AddBoxes(Document->root(), false, MeasureScrollAreas(Document), Boxes);
    if (Document && Document->container())
        DefaultFontSize = Document->container()->get_default_font_size();
    for (size_t Item = 0; Item < Boxes.size(); Item++)
        Index.emplace(Boxes[Item].Id, Item);
    AcquireSRWLockExclusive(&Snapshot.Lock);
    Snapshot.Html = Html;
    Snapshot.Places = Places;
    Snapshot.Boxes.swap(Boxes);
    Snapshot.Index.swap(Index);
    Snapshot.DefaultFontSize = DefaultFontSize;
    ReleaseSRWLockExclusive(&Snapshot.Lock);
}

void
MeasureDocument(LoadResult &Result, int Width, int Height, LayoutSnapshot &Snapshot)
{
    BoxPositions Places;

    if (!Result.Document || !Result.Owner)
        return;
    try
    {
        AcquireSRWLockShared(&Snapshot.Lock);
        try
        {
            Places = Snapshot.Places;
        }
        catch (...)
        {
            ReleaseSRWLockShared(&Snapshot.Lock);
            throw;
        }
        ReleaseSRWLockShared(&Snapshot.Lock);
        Result.Owner->SetViewport(std::max(Width, 1), std::max(Height, 1));
        LayOut(*Result.Document, std::max(Width, 1));
        Places.Restore(Result.Document);
        RecordLayout(Snapshot, Result.Document, Result.Html, Places);
    }
    catch (...)
    {
    }
}

static DWORD WINAPI
LoadThread(LPVOID Parameter)
{
    {
        std::unique_ptr<LoadJob> Job((LoadJob *)Parameter);
        HRESULT Com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        LoadResult *Result = BuildDocument(Job->Cache, Job->Html, Job->Url, Job->Width, Job->Height, Job->Dpi);

        if (Result)
        {
            Result->Sequence = Job->Sequence;
            Result->Stamp = NextRenderStamp();
            if (!PostMessageW(Job->Hwnd, WM_LNTWEB_READY, 0, (LPARAM)Result))
                delete Result;
        }
        if (SUCCEEDED(Com))
            CoUninitialize();
    }
    FreeLibraryAndExitThread(Module, 0);
}

static void
CollectControls(const litehtml::element::ptr &Element, std::vector<std::shared_ptr<Control>> &Controls)
{
    for (const auto &Child : Element->children())
    {
        auto Field = std::dynamic_pointer_cast<Control>(Child);
        if (Field)
            Controls.push_back(Field);
        CollectControls(Child, Controls);
    }
}

static void
CollectOptions(const litehtml::element::ptr &Element, std::vector<std::pair<std::string, std::string>> &Options,
               int &Selected)
{
    for (const auto &Child : Element->children())
    {
        const char *Tag = Child->get_tagName();
        if (Tag && strcmp(Tag, "option") == 0)
        {
            std::string Text;
            Child->get_text(Text);
            const char *Value = Child->get_attr("value");
            if (Child->get_attr("selected"))
                Selected = (int)Options.size();
            Options.emplace_back(Text, Value ? Value : Text);
        }
        else if (Tag && strcmp(Tag, "optgroup") == 0)
        {
            CollectOptions(Child, Options, Selected);
        }
    }
}

static int
KeyState()
{
    return (GetKeyState(VK_SHIFT) < 0 ? 1 : 0) | (GetKeyState(VK_CONTROL) < 0 ? 2 : 0) |
           (GetKeyState(VK_MENU) < 0 ? 4 : 0);
}

static ScriptTask
InputTask(View *Self, ScriptEvent Event, const char *Type, const std::string &Id, int X, int Y)
{
    ScriptTask Task;
    POINT Screen = { X, Y };

    Task.Event = Event;
    Task.Type = Type;
    Task.Id = Id;
    Task.X = X;
    Task.Y = Y;
    if (Event != ScriptEvent::Window)
    {
        ClientToScreen(Self->Hwnd, &Screen);
        Task.ScreenX = Screen.x;
        Task.ScreenY = Screen.y;
    }
    Task.Top = Self->ScrollY;
    Task.Keys = KeyState();
    return Task;
}

static void
PostInput(View *Self, ScriptTask &&Task)
{
    if (Self && Self->Engine)
        PostScriptTask(Self->Engine, std::move(Task));
}

static void
PostWindowEvent(View *Self, const char *Type, int X = 0, int Y = 0)
{
    if (Self)
        PostInput(Self, InputTask(Self, ScriptEvent::Window, Type, std::string(), X, Y));
}

static void
PostMouse(View *Self, const char *Type, const std::string &Id, int X, int Y, int Button,
          const std::string &Related = std::string())
{
    if (Id.empty())
        return;
    ScriptTask Task = InputTask(Self, ScriptEvent::Mouse, Type, Id, X, Y);
    Task.Button = Button;
    Task.Related = Related;
    PostInput(Self, std::move(Task));
}

static void
PostKey(View *Self, const char *Type, const std::string &Id, int Code)
{
    ScriptTask Task = InputTask(Self, ScriptEvent::Key, Type, Id, 0, 0);
    Task.Code = Code;
    PostInput(Self, std::move(Task));
}

static litehtml::element::ptr
ElementAt(View *Self, int X, int Y)
{
    litehtml::pixel_t Left = X, Top = Y + Self->ScrollY;

    return Self->Document->root_render()->get_element_by_point(Left, Top, Left, (litehtml::pixel_t)Y, Left, Top, nullptr);
}

static std::string
IdAt(View *Self, int X, int Y)
{
    if (!Self->Document || !Self->Scripted)
        return std::string();
    litehtml::element::ptr Element = ElementAt(Self, X, Y);
    for (; Element; Element = Element->parent())
    {
        const char *Id = Element->get_attr("data-lntid");
        if (Id)
            return Id;
    }
    return std::string();
}

static bool
PostKeyMessage(View *Self, UINT Message, WPARAM WParam, const std::string &Id)
{
    switch (Message)
    {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            PostKey(Self, "keydown", Id, (int)WParam);
            return true;
        case WM_CHAR:
            PostKey(Self, "keypress", Id, (int)WParam);
            return true;
        case WM_KEYUP:
        case WM_SYSKEYUP:
            PostKey(Self, "keyup", Id, (int)WParam);
            return true;
    }
    return false;
}

static void
Render(View *Self, HDC Dc, const RECT &Area);

/* TODO: a box over a field that has text stays behind the window of the field */
static bool
ShowsCover(View *Self, const Control *Field)
{
    const char *Placeholder = Field->get_attr("placeholder");
    litehtml::position Box = Field->get_placement();
    litehtml::pixel_t X = Box.x + Box.width / 2, Y = Box.y + Box.height / 2;

    if (!Self->Document || (Placeholder && *Placeholder) || GetWindowTextLengthW(Field->Window))
        return false;
    litehtml::element::ptr Top = Self->Document->root_render()->get_element_by_point(X, Y, X, Y - Self->ScrollY, X, Y, nullptr);
    if (!Top || Top.get() == Field)
        return false;
    for (litehtml::element::ptr Parent = Field->parent(); Parent; Parent = Parent->parent())
    {
        if (Parent == Top)
            return false;
    }
    return true;
}

static void
PaintCover(View *Self, HWND Hwnd, HDC Dc)
{
    POINT Origin = { 0, 0 }, Old;
    RECT Area;

    MapWindowPoints(Hwnd, Self->Hwnd, &Origin, 1);
    GetClientRect(Hwnd, &Area);
    OffsetRect(&Area, Origin.x, Origin.y);
    OffsetViewportOrgEx(Dc, -Origin.x, -Origin.y, &Old);
    Render(Self, Dc, Area);
    SetViewportOrgEx(Dc, Old.x, Old.y, nullptr);
}

/* Edit controls have CS_PARENTDC, so Windows draws their caret outside of the window region */
static void
UpdateCaret(Control &Field)
{
    if (Field.CutOff && !Field.CaretHidden)
        Field.CaretHidden = HideCaret(Field.Window) != FALSE;
    else if (!Field.CutOff && Field.CaretHidden)
        Field.CaretHidden = !ShowCaret(Field.Window);
}

static std::string WindowText(HWND Window);

static void
UpdateBar(const Control &Field)
{
    litehtml::overflow Overflow = Field.css().get_overflow_y();
    LONG_PTR Style = GetWindowLongPtrW(Field.Window, GWL_STYLE);
    bool Bar = Overflow == litehtml::overflow_scroll;

    if (!Bar && Overflow != litehtml::overflow_hidden)
    {
        HDC Dc = GetDC(Field.Window);
        HGDIOBJ Old = SelectObject(Dc, (HGDIOBJ)Field.css().get_font());
        std::wstring Text = Utf8ToWide(WindowText(Field.Window)) + L' ';
        RECT Client, Area;

        GetClientRect(Field.Window, &Client);
        SendMessageW(Field.Window, EM_GETRECT, 0, (LPARAM)&Area);
        Area.right += (Style & WS_VSCROLL) ? GetSystemMetrics(SM_CXVSCROLL) : 0;
        DrawTextW(Dc, Text.c_str(), -1, &Area,
                  DT_CALCRECT | DT_NOPREFIX | DT_EXPANDTABS | DT_EDITCONTROL | ((Style & ES_AUTOHSCROLL) ? 0 : DT_WORDBREAK));
        Bar = Area.bottom > Client.bottom;
        SelectObject(Dc, Old);
        ReleaseDC(Field.Window, Dc);
    }
    if (Bar != ((Style & WS_VSCROLL) != 0))
        ShowScrollBar(Field.Window, SB_VERT, Bar);
}

/* EM_SETCUEBANNER only works on edit controls with one line */
static void
DrawHint(Control &Field, HDC Target)
{
    std::wstring Hint = Utf8ToWide(Field.get_attr("placeholder", ""));
    bool Caret = !Target && HideCaret(Field.Window);
    HDC Dc = Target ? Target : GetDC(Field.Window);
    HGDIOBJ Old = SelectObject(Dc, (HGDIOBJ)Field.css().get_font());
    int Mode = SetBkMode(Dc, TRANSPARENT);
    COLORREF Color = SetTextColor(Dc, GetSysColor(COLOR_GRAYTEXT));
    RECT Area;

    SendMessageW(Field.Window, EM_GETRECT, 0, (LPARAM)&Area);
    DrawTextW(Dc, Hint.c_str(), -1, &Area, DT_NOPREFIX | DT_EXPANDTABS | DT_EDITCONTROL | DT_WORDBREAK);
    SetTextColor(Dc, Color);
    SetBkMode(Dc, Mode);
    SelectObject(Dc, Old);
    if (!Target)
        ReleaseDC(Field.Window, Dc);
    if (Caret)
        ShowCaret(Field.Window);
}

static LRESULT CALLBACK
FocusProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam, UINT_PTR, DWORD_PTR Data)
{
    View *Self = (View *)GetWindowLongPtrW((HWND)Data, GWLP_USERDATA);
    size_t Index = (size_t)GetDlgCtrlID(Hwnd) - LNTWEB_CONTROL_ID;

    if ((Message == WM_SETFOCUS || Message == WM_KILLFOCUS) && Self && Index < Self->Controls.size())
    {
        const char *Id = Self->Controls[Index]->get_attr("data-lntid");
        HWND Other = (HWND)WParam;
        bool Outside = Other != (HWND)Data && !IsChild((HWND)Data, Other), Gained = Message == WM_SETFOCUS;

        if (Outside && Gained)
            PostWindowEvent(Self, "focus");
        if (Id)
            PostInput(Self, InputTask(Self, ScriptEvent::Window, Gained ? "focus" : "blur", Id, Outside, 0));
        if (Outside && !Gained)
            PostWindowEvent(Self, "blur");
    }
    return DefSubclassProc(Hwnd, Message, WParam, LParam);
}

static LRESULT CALLBACK
FieldProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam, UINT_PTR, DWORD_PTR Data)
{
    View *Self = (View *)GetWindowLongPtrW((HWND)Data, GWLP_USERDATA);
    size_t Index = (size_t)GetDlgCtrlID(Hwnd) - LNTWEB_CONTROL_ID;

    if (Self && Index < Self->Controls.size())
    {
        const char *Id = Self->Controls[Index]->get_attr("data-lntid");

        if (Id)
            PostKeyMessage(Self, Message, WParam, Id);
        if ((Message == WM_PAINT || Message == WM_PRINTCLIENT) && ShowsCover(Self, Self->Controls[Index].get()))
        {
            PAINTSTRUCT Ps;
            HDC Dc = WParam ? (HDC)WParam : BeginPaint(Hwnd, &Ps);

            PaintCover(Self, Hwnd, Dc);
            if (!WParam)
                EndPaint(Hwnd, &Ps);
            return 0;
        }
        if (Message == WM_SETFOCUS)
        {
            std::shared_ptr<Control> Field = Self->Controls[Index];
            LRESULT Result = DefSubclassProc(Hwnd, Message, WParam, LParam);

            Field->CaretHidden = false;
            if (Field->Window == Hwnd)
                UpdateCaret(*Field);
            InvalidateRect(Hwnd, nullptr, TRUE);
            return Result;
        }
        if (Message == WM_KILLFOCUS)
            Self->Controls[Index]->CaretHidden = false;
        if ((Message == WM_PAINT || Message == WM_PRINTCLIENT) && (GetWindowLongW(Hwnd, GWL_STYLE) & ES_MULTILINE) &&
            GetWindowTextLengthW(Hwnd) == 0)
        {
            std::shared_ptr<Control> Field = Self->Controls[Index];
            LRESULT Result = DefSubclassProc(Hwnd, Message, WParam, LParam);

            if (Field->Window == Hwnd)
                DrawHint(*Field, (HDC)WParam);
            return Result;
        }
    }
    if (Message == WM_SETFOCUS || Message == WM_KILLFOCUS)
    {
        LRESULT Result = DefSubclassProc(Hwnd, Message, WParam, LParam);

        /* The edit control draws its selection at once, over the box of the page */
        InvalidateRect(Hwnd, nullptr, TRUE);
        return Result;
    }
    if (Message == WM_KEYDOWN && WParam == VK_RETURN && !(GetWindowLongW(Hwnd, GWL_STYLE) & ES_MULTILINE))
    {
        PostMessageW((HWND)Data, WM_LNTWEB_SUBMIT, (WPARAM)GetDlgCtrlID(Hwnd), 0);
        return 0;
    }
    if (Message == WM_GETDLGCODE && !(GetWindowLongW(Hwnd, GWL_STYLE) & ES_MULTILINE))
        return DefSubclassProc(Hwnd, Message, WParam, LParam) | DLGC_WANTALLKEYS;
    return DefSubclassProc(Hwnd, Message, WParam, LParam);
}

static void
CreateField(View *Self, size_t Index)
{
    Control *Field = Self->Controls[Index].get();
    std::string Kind = Field->Type();
    std::wstring Text;
    DWORD Style = WS_CHILD | WS_TABSTOP;
    PCWSTR Class;

    if (Kind == "checkbox" || Kind == "radio")
    {
        Class = WC_BUTTONW;
        Style |= (Kind == "radio") ? BS_RADIOBUTTON : BS_AUTOCHECKBOX;
    }
    else if (Kind == "select")
    {
        Class = WC_COMBOBOXW;
        Style |= CBS_DROPDOWNLIST | WS_VSCROLL;
    }
    else if (Kind == "textarea")
    {
        std::string Value;
        Field->get_text(Value);
        Text = Utf8ToWide(Value);
        Class = WC_EDITW;
        Style |= ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN;
        if (Field->css().get_white_space() == litehtml::white_space_nowrap || Field->css().get_white_space() == litehtml::white_space_pre ||
            _stricmp(Field->get_attr("wrap", ""), "off") == 0)
        {
            Style |= ES_AUTOHSCROLL;
        }
    }
    else
    {
        Text = Utf8ToWide(Field->get_attr("value", ""));
        Class = WC_EDITW;
        Style |= ES_AUTOHSCROLL | (Kind == "password" ? ES_PASSWORD : 0);
    }

    Field->Window = CreateWindowExW(0, Class, Text.c_str(), Style, 0, 0, 0, 0, Self->Hwnd,
                                    (HMENU)(UINT_PTR)(LNTWEB_CONTROL_ID + Index), Module, nullptr);
    if (!Field->Window)
        return;
    SendMessageW(Field->Window, WM_SETFONT, (WPARAM)Field->css().get_font(), FALSE);
    SetWindowTheme(Field->Window, L"ContentLight", nullptr);

    if (Kind == "checkbox" || Kind == "radio")
    {
        SendMessageW(Field->Window, BM_SETCHECK, Field->get_attr("checked") ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    else if (Kind == "select")
    {
        std::vector<std::pair<std::string, std::string>> Options;
        int Selected = 0;
        CollectOptions(Self->Controls[Index], Options, Selected);
        for (const auto &Option : Options)
        {
            SendMessageW(Field->Window, CB_ADDSTRING, 0, (LPARAM)Utf8ToWide(Option.first).c_str());
            Self->OptionValues[Index].push_back(Option.second);
        }
        SendMessageW(Field->Window, CB_SETCURSEL, Selected, 0);
    }
    else
    {
        const char *Placeholder = Field->get_attr("placeholder");
        if (Placeholder)
            SendMessageW(Field->Window, EM_SETCUEBANNER, FALSE, (LPARAM)Utf8ToWide(Placeholder).c_str());
        if (Field->get_attr("readonly"))
            SendMessageW(Field->Window, EM_SETREADONLY, TRUE, 0);
        SetWindowSubclass(Field->Window, FieldProc, 1, (DWORD_PTR)Self->Hwnd);
    }
    SetWindowSubclass(Field->Window, FocusProc, 2, (DWORD_PTR)Self->Hwnd);
    if (Field->get_attr("disabled"))
        EnableWindow(Field->Window, FALSE);
}

static void
UpdateColors(View *Self)
{
    for (const auto &Field : Self->Controls)
    {
        if (!Field->Window)
            continue;
        litehtml::web_color Text = Field->css().get_color(), Back = ColorBehind(Field);
        COLORREF TextColor = RGB(Text.red, Text.green, Text.blue), BackColor = RGB(Back.red, Back.green, Back.blue);

        if (TextColor == Field->TextColor && BackColor == Field->BackColor)
            continue;
        Field->TextColor = TextColor;
        Field->BackColor = BackColor;
        InvalidateRect(Field->Window, nullptr, TRUE);
    }
}

static void
PlaceFields(View *Self)
{
    HDWP Positions = BeginDeferWindowPos((int)Self->Controls.size());

    for (size_t Index = 0; Index < Self->Controls.size(); Index++)
    {
        Control *Field = Self->Controls[Index].get();
        if (!Field->IsField())
            continue;
        litehtml::position Box = Field->get_placement();
        bool Clear = IsClear(Self->Controls[Index]);
        bool Shown = Box.width.value() > 0 && Box.height.value() > 0 && Field->css().get_visibility() != litehtml::visibility_hidden;

        if (Shown && !Field->Window)
            CreateField(Self, Index);
        if (!Field->Window)
            continue;
        if (!Shown)
        {
            ShowWindow(Field->Window, SW_HIDE);
            continue;
        }
        FieldLine Line = { (int)Box.y, (int)Box.height + (Field->Type() == "select" ? LNTWEB_COMBO_DROP : 0) };
        if (Field->IsTextLine())
            Line = CenterLine(Line.Top, Line.Height, (int)std::ceil(Field->css().get_font_metrics().height.value()));
        if (Positions)
        {
            Positions = DeferWindowPos(Positions, Field->Window, nullptr, (int)Box.x, Line.Top - Self->ScrollY,
                                       (int)Box.width, Line.Height,
                                       SWP_NOZORDER | SWP_NOACTIVATE | (Clear ? SWP_HIDEWINDOW : SWP_SHOWWINDOW));
        }
        litehtml::position Part = VisiblePart(Self->Controls[Index], Box);
        bool Clipped = Part.width < Box.width || Part.height < Box.height;
        if (Clipped)
        {
            int Left = (int)(Part.x - Box.x), Top = (int)Part.y - Line.Top;
            HRGN Region = CreateRectRgn(Left, Top, Left + (int)Part.width, Top + (int)Part.height);

            if (Region && !SetWindowRgn(Field->Window, Region, TRUE))
                DeleteObject(Region);
        }
        else if (Field->Clipped)
        {
            SetWindowRgn(Field->Window, nullptr, TRUE);
        }
        Field->Clipped = Clipped;
        Field->CutOff = Part.width.value() <= 0 || Part.height < Box.height;
        UpdateCaret(*Field);
    }
    UpdateColors(Self);
    if (Positions)
        EndDeferWindowPos(Positions);
    for (const auto &Field : Self->Controls)
    {
        std::string Kind = Field->Type();

        if (Field->Window && Kind != "checkbox" && Kind != "radio" && Kind != "select" && !GetWindowTextLengthW(Field->Window))
            InvalidateRect(Field->Window, nullptr, TRUE);
        if (Field->Window && Field->Type() == "textarea")
            UpdateBar(*Field);
    }
}

/* The window still shows the page before until the new one is ready */
static bool
ShowsLoadedPage(const View *Self)
{
    return Self->Adopted == Self->Sequence;
}

static int
LoadedPageScroll(const View *Self)
{
    return ShowsLoadedPage(Self) ? Self->ScrollY : 0;
}

static void
UpdateScroll(View *Self)
{
    RECT Client;
    SCROLLINFO Info = { sizeof(Info) };

    GetClientRect(Self->Hwnd, &Client);
    Self->ScrollY = std::max(0, std::min(Self->ScrollY, Self->ContentHeight - (int)Client.bottom));
    Info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    Info.nMax = std::max(Self->ContentHeight - 1, 0);
    Info.nPage = Client.bottom;
    Info.nPos = Self->ScrollY;
    SetScrollInfo(Self->Hwnd, SB_VERT, &Info, TRUE);
    if (Self->Snapshot && ShowsLoadedPage(Self))
    {
        AcquireSRWLockExclusive(&Self->Snapshot->Lock);
        Self->Snapshot->ScrollX = 0;
        Self->Snapshot->ScrollY = Self->ScrollY;
        ReleaseSRWLockExclusive(&Self->Snapshot->Lock);
    }
    if (Self->ScrollY != Self->ReportedScroll)
    {
        Self->ReportedScroll = Self->ScrollY;
        PostWindowEvent(Self, "scroll");
    }
}

static void
PlaceLayout(View *Self)
{
    Self->LayoutGeneration = Self->Document->layout_generation();
    Self->Places.Save(Self->Document);
    if (Self->Snapshot && ShowsLoadedPage(Self))
        RecordLayout(*Self->Snapshot, Self->Document, Self->Html, Self->Places);
    for (const std::string &Id : Self->Places.TakeMoved())
        PostInput(Self, InputTask(Self, ScriptEvent::Window, "scroll", Id, 0, 0));
    Self->ContentHeight = (int)std::ceil(Self->Document->height().value());
    UpdateScroll(Self);
    if (Self->Browser)
        PostWindowEvent(Self, "laidout");
    PlaceFields(Self);
    if (Self->Frames)
        PlaceChildFrames(Self->Frames, Self->Document, Self->ScrollY);
}

static SIZE
PageSize(View *Self)
{
    RECT Client;

    GetClientRect(Self->Hwnd, &Client);
    LONG Bar = (GetWindowLongW(Self->Hwnd, GWL_STYLE) & WS_VSCROLL) ? 0 : GetSystemMetrics(SM_CXVSCROLL);
    return { std::max<LONG>(Client.right - Bar, 1), Client.bottom };
}

static void
Layout(View *Self)
{
    if (!Self->Document)
        return;
    SIZE Size = PageSize(Self);
    Self->Owner->SetViewport(Size.cx, Size.cy);
    LayOut(*Self->Document, Size.cx);
    Self->Document->allow_selection(false);
    Self->Places.Restore(Self->Document);
    PlaceLayout(Self);
}

static void
Repaint(View *Self)
{
    Self->Drawn.reset();
    InvalidateRect(Self->Hwnd, nullptr, FALSE);
}

static void
Restyled(View *Self)
{
    if (Self->Document && Self->Document->layout_generation() != Self->LayoutGeneration)
        PlaceLayout(Self);
    Repaint(Self);
}

/* Paints what a new page draws differently than the one before */
static void
RepaintChanged(View *Self, const std::unique_ptr<DrawnPage> &Before)
{
    std::unique_ptr<DrawnPage> Now;
    RECT Client;
    DrawArea Area;

    GetClientRect(Self->Hwnd, &Client);
    try
    {
        if (Self->Document)
        {
            Now.reset(new DrawnPage(Client.right, Client.bottom, Self->ScrollY));
            Self->Owner->ListDrawing(*Self->Document, Now->ScrollY, Now->Width, Now->Height, Now->List);
        }
    }
    catch (...)
    {
        Now.reset();
    }
    if (!Before || !Now || Before->Width != Now->Width || Before->Height != Now->Height || Before->ScrollY != Now->ScrollY)
    {
        InvalidateRect(Self->Hwnd, nullptr, TRUE);
    }
    else if (DrawList::Changed(Before->List, Now->List, Area))
    {
        const RECT Again = { Area.Left, Area.Top, Area.Right, Area.Bottom };
        InvalidateRect(Self->Hwnd, &Again, FALSE);
    }
    Self->Drawn = std::move(Now);
}

static PagePoint
PointAt(View *Self, int X, int Y)
{
    return { (litehtml::pixel_t)X, (litehtml::pixel_t)(Y + Self->ScrollY), (litehtml::pixel_t)X, (litehtml::pixel_t)Y };
}

static void
HoverAgain(View *Self)
{
    POINT Point;

    if (!Self->Document || !Self->Tracking || Self->Owner->ThumbDrag() || !GetCursorPos(&Point) ||
        !ScreenToClient(Self->Hwnd, &Point))
    {
        return;
    }
    const PagePoint At = PointAt(Self, Point.x, Point.y);
    if (Self->Document->on_mouse_over(At.X, At.Y, At.ClientX, At.ClientY, [](const litehtml::position &) {}) &&
        Self->Document->layout_generation() != Self->LayoutGeneration)
    {
        PlaceLayout(Self);
    }
}

static void
BoxScrolled(View *Self)
{
    PlaceLayout(Self);
    HoverAgain(Self);
    Repaint(Self);
}

static void
ScrollTo(View *Self, int Position)
{
    RECT Client;
    int Old = Self->ScrollY;

    GetClientRect(Self->Hwnd, &Client);
    Self->ScrollY = std::max(0, std::min(Position, Self->ContentHeight - (int)Client.bottom));
    if (Self->ScrollY == Old)
        return;
    Self->Drawn.reset();
    ScrollWindowEx(Self->Hwnd, 0, Old - Self->ScrollY, nullptr, nullptr, nullptr, nullptr,
                   SW_SCROLLCHILDREN | SW_INVALIDATE | SW_ERASE);
    UpdateScroll(Self);
}

static void
ScrollBox(View *Self, const ScrollRequest &Request)
{
    litehtml::element::ptr Box = Self->Document ? FindElement(Self->Document->root(), Request.Box) : nullptr;
    std::shared_ptr<litehtml::render_item> Item = Box ? Box->get_render_item() : nullptr;

    if (!Item || !Item->uses_overflow_scroll_view())
        return;
    litehtml::pixel_t Right = Item->h_scroll((litehtml::pixel_t)Request.X - Item->get_scroll_left());
    litehtml::pixel_t Down = Item->v_scroll((litehtml::pixel_t)Request.Y - Item->get_scroll_top());
    if (Right.value() != 0 || Down.value() != 0)
        BoxScrolled(Self);
}

static void
PressKey(View *Self, int Code, int Keys)
{
    RECT Client;
    int Right, Down;

    if (!Self->Document || Self->Owner->ThumbDrag())
        return;
    GetClientRect(Self->Hwnd, &Client);
    if (Self->Keys.Press(Code, Keys))
        BoxScrolled(Self);
    else if (KeyDistance(Code, Keys, Client.bottom, Right, Down) && Down != 0)
        ScrollTo(Self, Self->ScrollY + Down);
}

static void
TurnWheel(View *Self, LPARAM Where, int Right, int Down)
{
    POINT Point = { GET_X_LPARAM(Where), GET_Y_LPARAM(Where) };
    RECT Client;

    if (!Self->Document || Self->Owner->ThumbDrag() || (!Right && !Down))
        return;
    ScreenToClient(Self->Hwnd, &Point);
    GetClientRect(Self->Hwnd, &Client);
    bool PageMoves = Down < 0 ? Self->ScrollY > 0 : Down > 0 && Self->ScrollY < Self->ContentHeight - Client.bottom;
    switch (Self->Wheel.Turn(Self->Document, PointAt(Self, Point.x, Point.y), (litehtml::pixel_t)Right,
                             (litehtml::pixel_t)Down, PageMoves, GetTickCount64()))
    {
        case WheelTarget::Result::Box:
            BoxScrolled(Self);
            break;
        case WheelTarget::Result::Page:
            ScrollTo(Self, Self->ScrollY + Down);
            break;
        case WheelTarget::Result::Nothing:
            break;
    }
}

static void
Render(View *Self, HDC Dc, const RECT &Area)
{
    RECT Client;
    BITMAPINFO Info = {};
    void *Bits = nullptr;

    GetClientRect(Self->Hwnd, &Client);
    int Width = std::max<int>(Client.right, 1), Height = std::max<int>(Client.bottom, 1);
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    HDC Memory = CreateCompatibleDC(Dc);
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Bits, nullptr, 0);

    if (Memory && Bitmap && Bits)
    {
        HGDIOBJ Old = SelectObject(Memory, Bitmap);
        memset(Bits, 0xFF, (size_t)Width * Height * 4);
        if (Self->Document)
        {
            plutovg_surface_t *Surface = plutovg_surface_create_for_data((unsigned char *)Bits, Width, Height, Width * 4);
            plutovg_canvas_t *Canvas = Surface ? plutovg_canvas_create(Surface) : nullptr;
            if (Canvas)
            {
                Painter Page(Canvas, { (float)Area.left, (float)Area.top, (float)(Area.right - Area.left),
                                       (float)(Area.bottom - Area.top) });
                DrawContext Context = { Memory, Page };
                litehtml::position Clip((int)Area.left, (int)Area.top,
                                        (int)(Area.right - Area.left),
                                        (int)(Area.bottom - Area.top));
                Self->Document->draw((litehtml::uint_ptr)&Context, 0, (litehtml::pixel_t)-Self->ScrollY, &Clip);
                GdiFlush();
                plutovg_canvas_destroy(Canvas);
            }
            if (Surface)
                plutovg_surface_destroy(Surface);
        }
        BitBlt(Dc, Area.left, Area.top, Area.right - Area.left, Area.bottom - Area.top, Memory, Area.left, Area.top,
               SRCCOPY);
        SelectObject(Memory, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Memory)
        DeleteDC(Memory);
}

static void
Paint(View *Self)
{
    PAINTSTRUCT Ps;
    HDC Dc = BeginPaint(Self->Hwnd, &Ps);

    UpdateColors(Self);
    Render(Self, Dc, Ps.rcPaint);
    EndPaint(Self->Hwnd, &Ps);
}

static std::string
Escape(const std::string &Text)
{
    static const char Hex[] = "0123456789ABCDEF";
    std::string Result;

    for (unsigned char Character : Text)
    {
        if (isalnum(Character) || Character == '*' || Character == '-' || Character == '.' || Character == '_')
            Result += (char)Character;
        else if (Character == ' ')
            Result += '+';
        else
        {
            Result += '%';
            Result += Hex[Character >> 4];
            Result += Hex[Character & 15];
        }
    }
    return Result;
}

static std::string
WindowText(HWND Window)
{
    int Length = GetWindowTextLengthW(Window);
    std::wstring Text(Length > 0 ? Length + 1 : 1, L'\0');
    GetWindowTextW(Window, &Text[0], Length + 1);
    Text.resize(Length > 0 ? Length : 0);
    return WideToUtf8(Text);
}

static std::vector<FieldValue>
Snapshot(View *Self)
{
    std::vector<FieldValue> Fields;

    for (const auto &Field : Self->Controls)
    {
        const char *Id = Field->get_attr("data-lntid");
        std::string Kind = Field->Type();
        FieldValue Value;

        if (!Field->Window || !Id || Kind == "checkbox" || Kind == "radio")
            continue;
        Value.Id = Id;
        if (Kind == "select")
        {
            Value.IsSelect = true;
            Value.Index = (int)SendMessageW(Field->Window, CB_GETCURSEL, 0, 0);
        }
        else
        {
            Value.Value = WindowText(Field->Window);
            std::deque<std::string> &History = Self->Sent[Value.Id];
            if (History.empty() || History.back() != Value.Value)
            {
                History.push_back(Value.Value);
                if (History.size() > LNTWEB_SENT_HISTORY)
                    History.pop_front();
            }
        }
        Fields.push_back(std::move(Value));
    }
    return Fields;
}

static void
PostEvent(View *Self, ScriptEvent Event, const char *Id)
{
    if (!Self->Engine || !Id)
        return;
    ScriptTask Task;
    Task.Event = Event;
    Task.Id = Id;
    Task.Fields = Snapshot(Self);
    PostScriptTask(Self->Engine, std::move(Task));
}

static std::string
FieldText(Control *Field)
{
    std::string Value;

    if (Field->Type() == "textarea")
        Field->get_text(Value);
    else
        Value = Field->get_attr("value", "");
    return Value;
}

static int
SelectedOption(const litehtml::element::ptr &Field, std::vector<std::string> &Values)
{
    std::vector<std::pair<std::string, std::string>> Options;
    int Selected = 0;

    CollectOptions(Field, Options, Selected);
    for (const auto &Option : Options)
        Values.push_back(Option.first + '\0' + Option.second);
    return Selected;
}

static void
Reuse(View *Self, std::vector<std::shared_ptr<Control>> &Old)
{
    std::map<std::string, std::shared_ptr<Control>> ById;

    for (const auto &Field : Old)
    {
        const char *Id = Field->get_attr("data-lntid");
        if (Id && Field->Window)
            ById[Id] = Field;
    }
    for (size_t Index = 0; Index < Self->Controls.size(); Index++)
    {
        Control *Field = Self->Controls[Index].get();
        const char *Id = Field->get_attr("data-lntid");
        auto Match = Id ? ById.find(Id) : ById.end();
        std::string Kind = Field->Type();

        if (Match == ById.end() || !Field->IsField() || Match->second->Type() != Kind)
            continue;
        std::shared_ptr<Control> Previous = Match->second;
        ById.erase(Match);
        Field->Window = Previous->Window;
        Field->Clipped = Previous->Clipped;
        Field->CutOff = Previous->CutOff;
        Field->CaretHidden = Previous->CaretHidden;
        Previous->Window = nullptr;
        SetWindowLongPtrW(Field->Window, GWLP_ID, (LONG_PTR)(LNTWEB_CONTROL_ID + Index));
        SendMessageW(Field->Window, WM_SETFONT, (WPARAM)Field->css().get_font(), FALSE);
        EnableWindow(Field->Window, Field->get_attr("disabled") == nullptr);

        if (Kind == "checkbox" || Kind == "radio")
        {
            SendMessageW(Field->Window, BM_SETCHECK, Field->get_attr("checked") ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        else if (Kind == "select")
        {
            std::vector<std::string> Before, After;
            int OldSelected = SelectedOption(Previous, Before), NewSelected = SelectedOption(Self->Controls[Index], After);
            std::vector<std::pair<std::string, std::string>> Options;
            int Selected = 0;

            CollectOptions(Self->Controls[Index], Options, Selected);
            for (const auto &Option : Options)
                Self->OptionValues[Index].push_back(Option.second);
            if (Before != After)
            {
                SendMessageW(Field->Window, CB_RESETCONTENT, 0, 0);
                for (const auto &Option : Options)
                    SendMessageW(Field->Window, CB_ADDSTRING, 0, (LPARAM)Utf8ToWide(Option.first).c_str());
                SendMessageW(Field->Window, CB_SETCURSEL, NewSelected, 0);
            }
            else if (NewSelected != OldSelected)
            {
                SendMessageW(Field->Window, CB_SETCURSEL, NewSelected, 0);
            }
        }
        else
        {
            std::string Value = FieldText(Field);
            const std::deque<std::string> &History = Self->Sent[Id];
            if (Value != FieldText(Previous.get()) && std::find(History.begin(), History.end(), Value) == History.end() &&
                WindowText(Field->Window) != Value)
            {
                Self->Updating = true;
                SetWindowTextW(Field->Window, Utf8ToWide(Value).c_str());
                Self->Updating = false;
            }
            SendMessageW(Field->Window, EM_SETREADONLY, Field->get_attr("readonly") != nullptr, 0);
        }
    }
}

static litehtml::element::ptr
Ancestor(litehtml::element::ptr Element, const char *Tag)
{
    for (; Element; Element = Element->parent())
    {
        if (Element->get_tagName() && strcmp(Element->get_tagName(), Tag) == 0)
            return Element;
    }
    return nullptr;
}

static void
AddPair(std::string &Body, const std::string &Name, const std::string &Value)
{
    if (!Body.empty())
        Body += '&';
    Body += Escape(Name) + '=' + Escape(Value);
}

static void
CollectForm(View *Self, const litehtml::element::ptr &Element, const litehtml::element::ptr &Submitter, std::string &Body)
{
    for (const auto &Child : Element->children())
    {
        const char *Name = Child->get_attr("name");
        const char *Tag = Child->get_tagName();
        auto Field = std::dynamic_pointer_cast<Control>(Child);

        if (Field && Name && *Name && !Field->get_attr("disabled"))
        {
            std::string Kind = Field->Type();
            size_t Index = (size_t)(std::find(Self->Controls.begin(), Self->Controls.end(), Field) - Self->Controls.begin());
            HWND Window = Field->Window;

            if (Kind == "checkbox" || Kind == "radio")
            {
                bool Checked = Window ? SendMessageW(Window, BM_GETCHECK, 0, 0) == BST_CHECKED : Field->get_attr("checked") != nullptr;
                if (Checked)
                    AddPair(Body, Name, Field->get_attr("value", "on"));
            }
            else if (Kind == "select")
            {
                LRESULT Selected = Window ? SendMessageW(Window, CB_GETCURSEL, 0, 0) : 0;
                if (Index < Self->OptionValues.size() && Selected >= 0 &&
                    (size_t)Selected < Self->OptionValues[Index].size())
                {
                    AddPair(Body, Name, Self->OptionValues[Index][Selected]);
                }
            }
            else if (Kind == "image")
            {
                if (Child == Submitter)
                {
                    AddPair(Body, std::string(Name) + ".x", "0");
                    AddPair(Body, std::string(Name) + ".y", "0");
                }
            }
            else if (Field->IsButton())
            {
                if (Child == Submitter && Kind == "submit")
                    AddPair(Body, Name, Field->get_attr("value", ""));
            }
            else if (Kind != "file")
            {
                std::string Value;
                if (Window)
                    Value = WindowText(Window);
                else if (Kind == "textarea")
                    Field->get_text(Value);
                else
                    Value = Field->get_attr("value", "");
                AddPair(Body, Name, Value);
            }
        }
        else if (Tag && strcmp(Tag, "button") == 0 && Child == Submitter && Name && *Name)
        {
            AddPair(Body, Name, Child->get_attr("value", ""));
        }
        if (!Field)
            CollectForm(Self, Child, Submitter, Body);
    }
}

static void
Submit(View *Self, const litehtml::element::ptr &Submitter)
{
    litehtml::element::ptr Form = Ancestor(Submitter, "form");
    std::string Body, Method, Action;

    if (!Form || !Self->Host.Navigate)
        return;
    CollectForm(Self, Form, Submitter, Body);
    Method = Form->get_attr("method", "get");
    for (auto &Character : Method)
        Character = (char)tolower((unsigned char)Character);
    Action = Self->Owner->Resolve(Form->get_attr("action", ""));
    if (Method == "post")
    {
        Self->Host.Navigate(Self->Host.Context, Action.c_str(), Body.c_str(), Body.size(),
                            "application/x-www-form-urlencoded");
    }
    else
    {
        Action.erase(std::min(Action.find_first_of("?#"), Action.size()));
        Action += "?" + Body;
        Self->Host.Navigate(Self->Host.Context, Action.c_str(), nullptr, 0, nullptr);
    }
}

static void
ClickAt(View *Self, int X, int Y)
{
    litehtml::element::ptr Element = ElementAt(Self, X, Y);
    auto Text = std::dynamic_pointer_cast<Control>(Element);

    if (Text && Text->Window && Text->IsTextLine() && IsWindowEnabled(Text->Window))
        SetFocus(Text->Window);

    if (Self->Scripted)
    {
        for (; Element; Element = Element->parent())
        {
            const char *Id = Element->get_attr("data-lntid");
            if (Id)
            {
                ScriptTask Task = InputTask(Self, ScriptEvent::Click, "click", Id, X, Y);
                Task.Button = 1;
                Task.Fields = Snapshot(Self);
                PostInput(Self, std::move(Task));
                return;
            }
        }
        return;
    }

    for (; Element; Element = Element->parent())
    {
        const char *Tag = Element->get_tagName();
        auto Field = std::dynamic_pointer_cast<Control>(Element);

        if (Field && Field->Window && (Field->Type() == "checkbox" || Field->Type() == "radio"))
        {
            /* TODO: :checked rules are not applied again on a page without scripts */
            SendMessageW(Field->Window, BM_CLICK, 0, 0);
            return;
        }
        if (Field && Field->IsButton())
        {
            if (Field->Type() == "submit" || Field->Type() == "image")
                Submit(Self, Element);
            return;
        }
        if (Tag && strcmp(Tag, "button") == 0)
        {
            std::string Kind = Element->get_attr("type", "submit");
            if (Kind == "submit" && !Element->get_attr("disabled"))
                Submit(Self, Element);
            return;
        }
        if (Tag && strcmp(Tag, "label") == 0)
        {
            const char *For = Element->get_attr("for");
            for (const auto &Candidate : Self->Controls)
            {
                const char *Id = Candidate->get_attr("id");
                bool Inside = !For && Ancestor(Candidate, "label") == Element;
                if (Candidate->Window && ((For && Id && strcmp(For, Id) == 0) || Inside) &&
                    (Candidate->Type() == "checkbox" || Candidate->Type() == "radio"))
                {
                    SendMessageW(Candidate->Window, BM_CLICK, 0, 0);
                    return;
                }
            }
            return;
        }
    }
}

static void
OnAnchor(void *Context, const std::string &Url)
{
    View *Self = (View *)Context;
    if (Self->Scripted)
        return;
    std::string Target = Self->Owner->Resolve(Url);

    if (Self->Host.Navigate && (Target.compare(0, 7, "http://") == 0 || Target.compare(0, 8, "https://") == 0))
        Self->Host.Navigate(Self->Host.Context, Target.c_str(), nullptr, 0, nullptr);
}

static void
ReportHover(View *Self, const std::string &Url)
{
    if (Url == Self->HoverUrl)
        return;
    Self->HoverUrl = Url;
    if (Self->Host.Hover)
        Self->Host.Hover(Self->Host.Context, Url.empty() ? nullptr : Url.c_str());
}

static bool
IsWebTarget(const std::string &Url)
{
    return Url.compare(0, 7, "http://") == 0 || Url.compare(0, 8, "https://") == 0;
}

static void
RequestSave(const LNTWEB_HOST &Host, const SaveRequest &Request)
{
    bool Link = IsWebTarget(Request.Url), Image = IsWebTarget(Request.Image);

    if (Request.Menu && Host.Menu && (Link || Image))
        Host.Menu(Host.Context, Link ? Request.Url.c_str() : nullptr, Image ? Request.Image.c_str() : nullptr);
    else if (!Request.Menu && Host.Save && Link)
        Host.Save(Host.Context, Request.Url.c_str(), Request.Name.c_str());
}

static void
MenuAt(View *Self, int X, int Y)
{
    litehtml::element::ptr Element = ElementAt(Self, X, Y);
    LNTWEB_HOST Host = Self->Host;
    SaveRequest Request;

    Request.Menu = true;
    for (; Element; Element = Element->parent())
    {
        const char *Tag = Element->get_tagName();
        const char *Href = Element->get_attr("href"), *Source = Element->get_attr("src");

        if (Tag && strcmp(Tag, "a") == 0 && Href && *Href && Request.Url.empty())
            Request.Url = Self->Owner->Resolve(Href);
        if (Tag && strcmp(Tag, "img") == 0 && Source && *Source && Request.Image.empty())
            Request.Image = Self->Owner->Resolve(Source);
    }
    RequestSave(Host, Request);
}

static void
HoverAt(View *Self, int X, int Y)
{
    litehtml::element::ptr Element = ElementAt(Self, X, Y);
    std::string Url;

    for (; Element; Element = Element->parent())
    {
        const char *Tag = Element->get_tagName();
        const char *Href = Element->get_attr("href");
        if (Tag && strcmp(Tag, "a") == 0 && Href && *Href && strncmp(Href, "javascript:", 11) != 0)
        {
            Url = Self->Owner->Resolve(Href);
            break;
        }
    }
    ReportHover(Self, Url);
}

static void
Adopt(View *Self, LoadResult *Result)
{
    std::unique_ptr<DrawnPage> Before = std::move(Self->Drawn);
    std::vector<std::shared_ptr<Control>> Old = std::move(Self->Controls);
    std::shared_ptr<litehtml::document> OldDocument = std::move(Self->Document);
    std::unique_ptr<Container> OldOwner = std::move(Self->Owner);
    std::unique_ptr<LoadResult> OldPage;
    bool Keep = Result->Rerender && Self->Scripted && Result->Document;
    bool HadFocus = IsChild(Self->Hwnd, GetFocus()) != FALSE;
    litehtml::element::ptr Wheeled = Self->Wheel.Box();
    const char *WheeledId = Wheeled ? Wheeled->get_attr("data-lntid") : nullptr;
    litehtml::element::ptr Keyed = Self->Keys.Box();
    const char *KeyedId = Keyed ? Keyed->get_attr("data-lntid") : nullptr;

    /* TODO: a scroll bar that is being dragged is let go when a script redraws the page */
    if (OldOwner && OldOwner->ThumbDrag() && GetCapture() == Self->Hwnd)
        ReleaseCapture();
    if (Keep && OldDocument && OldOwner)
    {
        OldPage.reset(new (std::nothrow) LoadResult);
        if (OldPage)
        {
            OldPage->Html = std::move(Self->Html);
            OldPage->State = Self->State;
            OldPage->Changes = Self->Changes;
        }
    }
    Self->State = Result->State;
    Self->Changes = Result->Changes;
    Self->Controls.clear();
    Self->OptionValues.clear();
    Self->Owner = std::move(Result->Owner);
    Self->Document = std::move(Result->Document);
    Self->Html = std::move(Result->Html);
    Self->Scripted = Result->Scripted;
    if (!Keep)
    {
        Before.reset();
        Self->ScrollY = 0;
        Self->ReportedScroll = 0;
        Self->Sent.clear();
        Self->HoverId.clear();
        Self->PressId.clear();
        Self->Pressed = Self->Dragged = Self->DoubleClick = false;
        Self->Places.Clear();
        Self->Wheel.End();
    }
    if (Wheeled && Keep)
    {
        litehtml::element::ptr Box = WheeledId ? FindElement(Self->Document->root(), WheeledId) : nullptr;

        if (Box)
            Self->Wheel.Replace(Box);
        else
            Self->Wheel.End();
    }
    Wheeled.reset();
    Self->Keys.Replace(Keep && KeyedId ? FindElement(Self->Document->root(), KeyedId) : nullptr);
    Keyed.reset();
    if (Self->Document)
    {
        Self->Owner->SetClickHandler(OnAnchor, Self);
        CollectControls(Self->Document->root(), Self->Controls);
        Self->OptionValues.resize(Self->Controls.size());
        if (Keep)
            Reuse(Self, Old);
    }
    for (const auto &Field : Old)
    {
        if (Field->Window)
            DestroyWindow(Field->Window);
        Field->Window = nullptr;
    }
    if (OldPage)
    {
        OldPage->Document = std::move(OldDocument);
        OldPage->Owner = std::move(OldOwner);
        GiveBack(Self, std::move(OldPage), Old);
    }
    Old.clear();
    OldDocument.reset();
    OldOwner.reset();
    if (HadFocus && !IsChild(Self->Hwnd, GetFocus()))
        SetFocus(Self->Hwnd);
    if (!Keep)
        ReportHover(Self, std::string());
    Layout(Self);
    HoverAgain(Self);
    RepaintChanged(Self, Before);
}

static bool
Sync(View *Self)
{
    std::string Html;
    LONG Stamp;

    if (!SerializeScript(Self->Engine, Html, Stamp))
        return Self->Document != nullptr;
    assert(Stamp > Self->Stamp);
    SIZE Size = PageSize(Self);
    std::unique_ptr<LoadResult> Result(BuildDocument(Self->Cache, Html, Self->Url, Size.cx, std::max<LONG>(Size.cy, 1),
                                                     Self->Dpi));
    if (!Result || !Result->Document)
        return Self->Document != nullptr;
    Result->Sequence = Self->Sequence;
    Result->Scripted = true;
    Result->Rerender = Self->Adopted == Self->Sequence;
    Result->Stamp = Stamp;
    Self->Stamp = Stamp;
    Self->Adopted = Self->Sequence;
    Adopt(Self, Result.get());
    return true;
}

struct PromptState
{
    DialogRequest *Request;
    const WCHAR *Title;
};

static INT_PTR CALLBACK
PromptProc(HWND Dialog, UINT Message, WPARAM WParam, LPARAM LParam)
{
    PromptState *State;

    switch (Message)
    {
        case WM_INITDIALOG:
            State = (PromptState *)LParam;
            SetWindowLongPtrW(Dialog, DWLP_USER, LParam);
            SetWindowTextW(Dialog, State->Title);
            SetDlgItemTextW(Dialog, IDC_PROMPT_TEXT, State->Request->Message.c_str());
            SetDlgItemTextW(Dialog, IDC_PROMPT_EDIT, State->Request->Default.c_str());
            return TRUE;

        case WM_COMMAND:
            if (WParam == MAKEWPARAM(IDOK, BN_CLICKED))
            {
                HWND Edit = GetDlgItem(Dialog, IDC_PROMPT_EDIT);
                int Length = GetWindowTextLengthW(Edit);

                State = (PromptState *)GetWindowLongPtrW(Dialog, DWLP_USER);
                if (Length || State->Request->HasDefault)
                {
                    std::wstring Text(Length + 1, L'\0');
                    GetWindowTextW(Edit, &Text[0], Length + 1);
                    Text.resize(Length);
                    State->Request->Text = std::move(Text);
                    State->Request->HasText = true;
                }
                EndDialog(Dialog, IDOK);
                return TRUE;
            }
            if (WParam == MAKEWPARAM(IDCANCEL, BN_CLICKED))
            {
                EndDialog(Dialog, IDCANCEL);
                return TRUE;
            }
            return FALSE;

        case WM_CLOSE:
            EndDialog(Dialog, IDCANCEL);
            return TRUE;
    }
    return FALSE;
}

static void
ShowDialog(View *Self, DialogRequest &Request)
{
    WCHAR Title[100] = L"";
    HMODULE Strings = LoadLibraryExW(L"shdoclc.dll", nullptr, LOAD_LIBRARY_AS_DATAFILE);
    bool Titled = Strings && LoadStringW(Strings, LNTWEB_MESSAGE_BOX_TITLE, Title, ARRAYSIZE(Title)) > 0;
    LRESULT Answer = 0;

    if (Strings)
        FreeLibrary(Strings);
    if (!Request.Prompt && Self->Sink &&
        Self->Sink->ShowMessage(Self->Hwnd, Request.Message, Title, MB_OKCANCEL | MB_ICONQUESTION, Answer))
    {
        Request.Accepted = Answer == IDOK;
        return;
    }
    if (!Titled)
    {
        Request.Accepted = !Request.Prompt;
        return;
    }
    if (!Request.Prompt)
    {
        Request.Accepted = MessageBoxW(Self->Hwnd, Request.Message.c_str(), Title, MB_OKCANCEL | MB_ICONQUESTION) == IDOK;
        return;
    }
    PromptState State = { &Request, Title };
    Request.Accepted =
        DialogBoxParamW(Module, MAKEINTRESOURCEW(IDD_PROMPT), Self->Hwnd, PromptProc, (LPARAM)&State) == IDOK;
}

static void
WakeHost(View *Self)
{
    /* Host calls arrive as sent messages, which never make a GetMessage loop of the host return */
    if (!Self->WakePosted && InSendMessage())
        Self->WakePosted = PostMessageW(Self->Hwnd, WM_LNTWEB_WAKE, 0, 0) != FALSE;
}

static LRESULT CALLBACK ViewProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam);

static SRWLOCK VisibilityLock = SRWLOCK_INIT;
static std::map<DWORD, std::pair<HHOOK, ULONG>> VisibilityHooks;

static BOOL CALLBACK
NotifyVisibility(HWND Child, LPARAM Minimized)
{
    if ((ULONG_PTR)GetClassLongPtrW(Child, GCLP_WNDPROC) == (ULONG_PTR)ViewProc)
        PostMessageW(Child, WM_LNTWEB_VISIBILITY, (WPARAM)Minimized, 0);
    return TRUE;
}

static LRESULT CALLBACK
VisibilityProc(int Code, WPARAM WParam, LPARAM LParam)
{
    const CWPRETSTRUCT *Call = (const CWPRETSTRUCT *)LParam;

    if (Code == HC_ACTION && Call->message == WM_SIZE && !(GetWindowLongW(Call->hwnd, GWL_STYLE) & WS_CHILD) &&
        (Call->wParam == SIZE_MINIMIZED || Call->wParam == SIZE_RESTORED || Call->wParam == SIZE_MAXIMIZED))
    {
        EnumChildWindows(Call->hwnd, NotifyVisibility, Call->wParam == SIZE_MINIMIZED);
    }
    return CallNextHookEx(nullptr, Code, WParam, LParam);
}

static void
WatchVisibility(bool Watch)
{
    DWORD Thread = GetCurrentThreadId();

    AcquireSRWLockExclusive(&VisibilityLock);
    auto Found = VisibilityHooks.find(Thread);
    if (Watch)
    {
        if (Found != VisibilityHooks.end())
            Found->second.second++;
        else if (HHOOK Hook = SetWindowsHookExW(WH_CALLWNDPROCRET, VisibilityProc, nullptr, Thread))
            VisibilityHooks[Thread] = std::make_pair(Hook, 1UL);
    }
    else if (Found != VisibilityHooks.end())
    {
        assert(Found->second.second > 0);
        if (!--Found->second.second)
        {
            UnhookWindowsHookEx(Found->second.first);
            VisibilityHooks.erase(Found);
        }
    }
    ReleaseSRWLockExclusive(&VisibilityLock);
}

/* What a synchronous send of this thread held back */
static void
RunDeferredCalls()
{
    if (!WakeDeferredRequests())
        return;
    for (;;)
    {
        HWND Target = nullptr;
        LONG Sequence = 0;
        void *Pending = NextParkedCall(&Target, &Sequence);
        View *Other = Pending ? (View *)GetWindowLongPtrW(Target, GWLP_USERDATA) : nullptr;

        if (!Pending)
            break;
        if (Other && Other->Sink && Other->Sequence == Sequence)
            Other->Sink->External(*(ExternalCall *)Pending);
        FinishParkedCall(Pending);
    }
}

static LRESULT CALLBACK
ViewProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam)
{
    View *Self = (View *)GetWindowLongPtrW(Hwnd, GWLP_USERDATA);
    const auto Ignore = [](const litehtml::position &) {};

    switch (Message)
    {
        case WM_NCCREATE:
        {
            CREATESTRUCTW *Create = (CREATESTRUCTW *)LParam;
            Self = new View;
            Self->Hwnd = Hwnd;
            Self->Host = *(const LNTWEB_HOST *)Create->lpCreateParams;
            HDC Screen = GetDC(nullptr);
            Self->Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
            ReleaseDC(nullptr, Screen);
            SetWindowLongPtrW(Hwnd, GWLP_USERDATA, (LONG_PTR)Self);
            WatchVisibility(true);
            break;
        }

        case WM_DESTROY:
            if (Self && Self->Frames)
            {
                DestroyChildFrames(Self->Frames);
                Self->Frames = nullptr;
            }
            break;

        case WM_NCDESTROY:
            if (Self)
            {
                assert(!Self->Frames);
                WatchVisibility(false);
                StopScript(Self->Engine);
                Self->Engine.reset();
                if (Self->Cache)
                    Self->Cache->DropAhead();
                Self->Document.reset();
                Self->Owner.reset();
                delete Self;
                SetWindowLongPtrW(Hwnd, GWLP_USERDATA, 0);
                /* The message that ends a synchronous send is lost with its window */
                RunDeferredCalls();
            }
            break;

        case WM_LNTWEB_READY:
        {
            std::unique_ptr<LoadResult> Result((LoadResult *)LParam);
            if (Self && Result->Sequence == Self->Sequence && Result->Stamp >= Self->Stamp)
            {
                Self->Stamp = Result->Stamp;
                Result->Rerender = Result->Rerender || Self->Adopted == Result->Sequence;
                Self->Adopted = Result->Sequence;
                Adopt(Self, Result.get());
            }
            return 0;
        }

        case WM_LNTWEB_NAVIGATE:
        {
            std::unique_ptr<NavigateRequest> Request((NavigateRequest *)LParam);
            if (Self && Request->Sequence == Self->Sequence && Self->Host.Navigate)
            {
                Self->Host.Navigate(Self->Host.Context, Request->Url.c_str(),
                                    Request->HasBody ? Request->Body.c_str() : nullptr, Request->Body.size(),
                                    Request->HasBody && !Request->ContentType.empty() ? Request->ContentType.c_str()
                                                                                       : nullptr);
            }
            return 0;
        }

        case WM_LNTWEB_SAVE:
        {
            std::unique_ptr<SaveRequest> Request((SaveRequest *)LParam);
            if (Self && Request->Sequence == Self->Sequence)
            {
                LNTWEB_HOST Host = Self->Host;
                RequestSave(Host, *Request);
            }
            return 0;
        }

        case WM_LNTWEB_EXTERNAL:
            if (Self && Self->Sink && (LONG)WParam == Self->Sequence)
            {
                /* an event call of another view waits for the synchronous request that keeps this thread */
                if (ParkForeignCall(Hwnd, (LONG)WParam, (void *)LParam))
                    return 0;
                WakeHost(Self);
                Self->Sink->External(*(ExternalCall *)LParam);
            }
            return 0;

        case WM_LNTWEB_STATE:
            if (Self && Self->Sink && (LONG)WParam == Self->Sequence)
            {
                WakeHost(Self);
                Self->Sink->StateChanged(*(const std::string *)LParam);
            }
            return 0;

        case WM_LNTWEB_WAKE:
            if (Self)
                Self->WakePosted = false;
            return 0;

        case WM_LNTWEB_SYNC_DONE:
            RunDeferredCalls();
            return 0;

        case WM_LNTWEB_VISIBILITY:
            if (Self && Self->Minimized != !!WParam)
            {
                Self->Minimized = !!WParam;
                PostWindowEvent(Self, "visibilitychange", Self->Minimized ? 1 : 0);
            }
            return 0;

        case WM_LNTWEB_TIMER:
            if (Self && (LONG)WParam == Self->Sequence)
            {
                ScriptValue Ignored;

                EvaluateScript(ViewScript(Hwnd), "__lntFire(" + std::to_string((int32_t)LParam) + ")", Ignored, true);
            }
            return 0;

        case WM_LNTWEB_SCROLL:
            if (Self && (LONG)WParam == Self->Sequence)
            {
                ScrollRequest *Request = (ScrollRequest *)LParam;

                if (Request->Set)
                {
                    Sync(Self);
                    if (Request->Box.empty())
                        ScrollTo(Self, Request->Y);
                    else
                        ScrollBox(Self, *Request);
                }
                Request->X = 0;
                Request->Y = LoadedPageScroll(Self);
            }
            return 0;

        case WM_LNTWEB_SCRIPT_ERROR:
            if (Self && Self->Sink && (LONG)WParam == Self->Sequence)
                Self->Sink->ScriptFailed(*(const ScriptError *)LParam);
            return 0;

        case WM_LNTWEB_DIALOG:
            if (Self && (LONG)WParam == Self->Sequence)
                ShowDialog(Self, *(DialogRequest *)LParam);
            return 0;

        case WM_LNTWEB_FRAME:
            if (Self && Self->Sink && (LONG)WParam == Self->Sequence)
            {
                if (!Self->Frames)
                    Self->Frames = CreateChildFrames();
                if (Self->Frames)
                    AttachChildFrame(Self->Frames, Hwnd, Self->Sink, *(FrameRequest *)LParam);
            }
            return 0;

        case WM_LNTWEB_MODAL:
            if (Self && (LONG)WParam == Self->Sequence)
                ShowModalDialog(Hwnd, Self->Host, *(ModalRequest *)LParam);
            return 0;

        case WM_LNTWEB_CLOSE:
            if (Self && Self->Dialog && (LONG)WParam == Self->Sequence && GetParent(Hwnd))
                PostMessageW(GetParent(Hwnd), WM_CLOSE, 0, 0);
            return 0;

        case WM_LNTWEB_SUBMIT:
        {
            size_t Index = (size_t)WParam - LNTWEB_CONTROL_ID;
            if (Self && Self->Scripted && Index < Self->Controls.size())
            {
                PostEvent(Self, ScriptEvent::Submit, Self->Controls[Index]->get_attr("data-lntid"));
            }
            else if (Self && Index < Self->Controls.size())
            {
                std::shared_ptr<Control> Submitter;
                litehtml::element::ptr Form = Ancestor(Self->Controls[Index], "form");
                for (const auto &Candidate : Self->Controls)
                {
                    if (Candidate->IsButton() && Candidate->Type() == "submit" && Ancestor(Candidate, "form") == Form)
                    {
                        Submitter = Candidate;
                        break;
                    }
                }
                Submit(Self, Submitter ? (litehtml::element::ptr)Submitter : (litehtml::element::ptr)Self->Controls[Index]);
            }
            return 0;
        }

        case WM_ERASEBKGND:
            return TRUE;

        case WM_PAINT:
            if (Self)
            {
                Paint(Self);
                return 0;
            }
            break;

        case WM_PRINTCLIENT:
            if (Self)
            {
                RECT Client;

                GetClientRect(Hwnd, &Client);
                Render(Self, (HDC)WParam, Client);
                return 0;
            }
            break;

        case WM_SIZE:
            if (Self)
            {
                int Width = LOWORD(LParam), Height = HIWORD(LParam);
                bool Changed = Self->ViewWidth >= 0 && (Width != Self->ViewWidth || Height != Self->ViewHeight);

                Self->ViewWidth = Width;
                Self->ViewHeight = Height;
                ResizeScript(Self->Engine, PageSize(Self).cx, Height);
                Layout(Self);
                Repaint(Self);
                if (Changed)
                    PostWindowEvent(Self, "resize", Width, Height);
            }
            return 0;

        case WM_VSCROLL:
            if (Self)
            {
                SCROLLINFO Info = { sizeof(Info), SIF_ALL };
                RECT Client;
                GetScrollInfo(Hwnd, SB_VERT, &Info);
                GetClientRect(Hwnd, &Client);
                switch (LOWORD(WParam))
                {
                    case SB_LINEUP: ScrollTo(Self, Self->ScrollY - LNTWEB_LINE); break;
                    case SB_LINEDOWN: ScrollTo(Self, Self->ScrollY + LNTWEB_LINE); break;
                    case SB_PAGEUP: ScrollTo(Self, Self->ScrollY - Client.bottom); break;
                    case SB_PAGEDOWN: ScrollTo(Self, Self->ScrollY + Client.bottom); break;
                    case SB_TOP: ScrollTo(Self, 0); break;
                    case SB_BOTTOM: ScrollTo(Self, Self->ContentHeight); break;
                    case SB_THUMBTRACK:
                    case SB_THUMBPOSITION: ScrollTo(Self, Info.nTrackPos); break;
                }
            }
            return 0;

        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
            if (Self)
            {
                int Delta = MulDiv(GET_WHEEL_DELTA_WPARAM(WParam), 3 * LNTWEB_LINE, WHEEL_DELTA);

                if (Message == WM_MOUSEHWHEEL)
                    TurnWheel(Self, LParam, Delta, 0);
                else if (GET_KEYSTATE_WPARAM(WParam) & MK_SHIFT)
                    TurnWheel(Self, LParam, -Delta, 0);
                else
                    TurnWheel(Self, LParam, 0, -Delta);
            }
            return 0;

        case WM_CAPTURECHANGED:
            if (Self && Self->Document && Self->Owner->ThumbDrag() && (HWND)LParam != Hwnd)
            {
                Self->Document->on_button_cancel(Ignore);
                BoxScrolled(Self);
            }
            return 0;

        case WM_SETCURSOR:
            if (Self && Self->Owner && LOWORD(LParam) == HTCLIENT)
            {
                SetCursor(Self->Owner->Cursor());
                return TRUE;
            }
            break;

        case WM_MOUSEMOVE:
            if (Self && Self->Document)
            {
                int X = GET_X_LPARAM(LParam), Y = GET_Y_LPARAM(LParam);
                Self->Wheel.Move(Self->Document, PointAt(Self, X, Y), GetTickCount64());
                if (!Self->Tracking)
                {
                    TRACKMOUSEEVENT Track = { sizeof(Track), TME_LEAVE, Hwnd, 0 };
                    Self->Tracking = TrackMouseEvent(&Track) != FALSE;
                }
                if (Self->Document->on_mouse_over((litehtml::pixel_t)X, (litehtml::pixel_t)(Y + Self->ScrollY),
                                                  (litehtml::pixel_t)X, (litehtml::pixel_t)Y, Ignore))
                {
                    if (Self->Owner->ThumbDrag())
                        BoxScrolled(Self);
                    else
                        Restyled(Self);
                }
                if (Self->Owner->ThumbDrag())
                    return 0;
                HoverAt(Self, X, Y);
                std::string Id = IdAt(Self, X, Y);
                if (Id != Self->HoverId)
                {
                    PostMouse(Self, "mouseout", Self->HoverId, X, Y, 0, Id);
                    PostMouse(Self, "mouseover", Id, X, Y, 0, Self->HoverId);
                    Self->HoverId = Id;
                }
                PostMouse(Self, "mousemove", Id, X, Y, (WParam & MK_LBUTTON) ? 1 : 0);
                if ((WParam & MK_LBUTTON) && Self->Pressed && !Self->Dragged &&
                    (labs(X - Self->Press.x) > GetSystemMetrics(SM_CXDRAG) ||
                     labs(Y - Self->Press.y) > GetSystemMetrics(SM_CYDRAG)))
                {
                    Self->Dragged = true;
                    PostMouse(Self, "dragstart", Self->PressId, X, Y, 1);
                }
            }
            return 0;

        case WM_MOUSELEAVE:
            if (Self)
            {
                Self->Tracking = false;
                if (Self->Document && Self->Document->on_mouse_leave(Ignore))
                    Restyled(Self);
                ReportHover(Self, std::string());
                PostMouse(Self, "mouseout", Self->HoverId, 0, 0, 0);
                Self->HoverId.clear();
            }
            return 0;

        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            SetFocus(Hwnd);
            if (Self && Self->Document)
            {
                int X = GET_X_LPARAM(LParam), Y = GET_Y_LPARAM(LParam);
                if (Self->Document->on_lbutton_down((litehtml::pixel_t)X, (litehtml::pixel_t)(Y + Self->ScrollY),
                                                    (litehtml::pixel_t)X, (litehtml::pixel_t)Y, Ignore))
                {
                    Restyled(Self);
                }
                Self->Wheel.End();
                if (Self->Owner->ThumbDrag())
                {
                    SetCapture(Hwnd);
                    BoxScrolled(Self);
                    return 0;
                }
                Self->Keys.Click(Self->Document, PointAt(Self, X, Y));
                Self->PressId = IdAt(Self, X, Y);
                Self->Press = { X, Y };
                Self->Pressed = true;
                Self->Dragged = false;
                Self->DoubleClick = Message == WM_LBUTTONDBLCLK;
                if (!Self->DoubleClick)
                    PostMouse(Self, "mousedown", Self->PressId, X, Y, 1);
            }
            return 0;

        case WM_LBUTTONUP:
            if (Self && Self->Document)
            {
                int X = GET_X_LPARAM(LParam), Y = GET_Y_LPARAM(LParam);
                bool Dragged = Self->Dragged, DoubleClick = Self->DoubleClick;
                if (Self->Owner->ThumbDrag())
                {
                    Self->Document->on_lbutton_up((litehtml::pixel_t)X, (litehtml::pixel_t)(Y + Self->ScrollY),
                                                  (litehtml::pixel_t)X, (litehtml::pixel_t)Y, Ignore);
                    ReleaseCapture();
                    Repaint(Self);
                    return 0;
                }
                std::string Id = IdAt(Self, X, Y);
                std::shared_ptr<litehtml::document> Keep = Self->Document;

                Self->Pressed = Self->Dragged = Self->DoubleClick = false;
                PostMouse(Self, "mouseup", Id, X, Y, 1);
                if (DoubleClick)
                    PostMouse(Self, "dblclick", Id, X, Y, 0);
                if (Keep->on_lbutton_up((litehtml::pixel_t)X, (litehtml::pixel_t)(Y + Self->ScrollY), (litehtml::pixel_t)X,
                                        (litehtml::pixel_t)Y, Ignore))
                {
                    Restyled(Self);
                }
                if (Keep == Self->Document && !Dragged && !DoubleClick)
                    ClickAt(Self, X, Y);
            }
            return 0;

        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
            if (Self && Self->Document)
            {
                int X = GET_X_LPARAM(LParam), Y = GET_Y_LPARAM(LParam);
                bool Down = Message == WM_RBUTTONDOWN || Message == WM_MBUTTONDOWN;
                int Button = (Message == WM_RBUTTONDOWN || Message == WM_RBUTTONUP) ? 2 : 4;

                PostMouse(Self, Down ? "mousedown" : "mouseup", IdAt(Self, X, Y), X, Y, Button);
            }
            break;

        case WM_CONTEXTMENU:
            if (Self && Self->Engine && (HWND)WParam == Hwnd)
            {
                POINT Point = { GET_X_LPARAM(LParam), GET_Y_LPARAM(LParam) };
                bool Keyboard = Point.x == -1 && Point.y == -1;
                std::string Id;

                if (!Keyboard)
                {
                    ScreenToClient(Hwnd, &Point);
                    Id = IdAt(Self, Point.x, Point.y);
                }
                else
                {
                    Point = {};
                }
                ScriptTask Task = InputTask(Self, ScriptEvent::Mouse, "contextmenu", Id, Point.x, Point.y);
                Task.Button = 2;
                PostInput(Self, std::move(Task));
            }
            else if (Self && Self->Document && (HWND)WParam == Hwnd && LParam != -1)
            {
                POINT Point = { GET_X_LPARAM(LParam), GET_Y_LPARAM(LParam) };

                ScreenToClient(Hwnd, &Point);
                MenuAt(Self, Point.x, Point.y);
            }
            break;

        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
        case WM_CHAR:
        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (Self)
            {
                Self->Wheel.End();
                PostKeyMessage(Self, Message, WParam, std::string());
                if (Message == WM_KEYDOWN && !Self->Engine)
                    PressKey(Self, (int)WParam, KeyState());
            }
            break;

        case WM_GETDLGCODE:
            return DLGC_WANTARROWS | DLGC_WANTCHARS;

        case WM_LNTWEB_SCROLL_KEY:
            if (Self && (LONG)WParam == Self->Sequence)
                PressKey(Self, LOWORD(LParam), HIWORD(LParam));
            return 0;

        case WM_SETFOCUS:
            if (Self && !IsChild(Hwnd, (HWND)WParam))
                PostWindowEvent(Self, "focus");
            break;

        case WM_KILLFOCUS:
            if (Self && !IsChild(Hwnd, (HWND)WParam))
                PostWindowEvent(Self, "blur");
            break;

        case WM_COMMAND:
        {
            size_t Index = (size_t)LOWORD(WParam) - LNTWEB_CONTROL_ID;
            if (!Self || Index >= Self->Controls.size())
                return 0;
            std::string Kind = Self->Controls[Index]->Type();
            const char *Id = Self->Controls[Index]->get_attr("data-lntid");
            HWND Field = Self->Controls[Index]->Window;
            if (Field && (HWND)LParam == Field && HIWORD(WParam) == EN_CHANGE && Kind != "select")
                InvalidateRect(Field, nullptr, TRUE);
            if (Kind == "textarea" && Field && (HWND)LParam == Field && HIWORD(WParam) == EN_CHANGE)
            {
                UpdateBar(*Self->Controls[Index]);
                if (Self->Controls[Index]->get_attr("placeholder"))
                    InvalidateRect(Field, nullptr, TRUE);
            }
            if (Self->Scripted && Field && (HWND)LParam == Field)
            {
                bool Toggle = Kind == "checkbox" || Kind == "radio";
                if (Toggle && HIWORD(WParam) == BN_CLICKED)
                    PostEvent(Self, ScriptEvent::Click, Id);
                else if (Kind == "select" && HIWORD(WParam) == CBN_SELCHANGE)
                    PostEvent(Self, ScriptEvent::Change, Id);
                else if (!Toggle && Kind != "select" && HIWORD(WParam) == EN_CHANGE && !Self->Updating)
                    PostEvent(Self, ScriptEvent::Input, Id);
                else if (!Toggle && Kind != "select" && HIWORD(WParam) == EN_SETFOCUS)
                    Self->FocusText = WindowText(Field);
                else if (!Toggle && Kind != "select" && HIWORD(WParam) == EN_KILLFOCUS &&
                         WindowText(Field) != Self->FocusText)
                    PostEvent(Self, ScriptEvent::Change, Id);
            }
            if (HIWORD(WParam) == BN_CLICKED && Kind == "radio")
            {
                const char *Name = Self->Controls[Index]->get_attr("name", "");
                for (const auto &Other : Self->Controls)
                {
                    if (Other->Window && Other->Type() == "radio" && strcmp(Other->get_attr("name", ""), Name) == 0 &&
                        Ancestor(Other, "form") == Ancestor(Self->Controls[Index], "form"))
                    {
                        SendMessageW(Other->Window, BM_SETCHECK, Other == Self->Controls[Index] ? BST_CHECKED : BST_UNCHECKED,
                                     0);
                    }
                }
            }
            return 0;
        }

        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        {
            size_t Index = (size_t)GetDlgCtrlID((HWND)LParam) - LNTWEB_CONTROL_ID;

            if (Self && Index < Self->Controls.size() && Self->Controls[Index]->Window == (HWND)LParam)
            {
                const Control &Field = *Self->Controls[Index];

                SetTextColor((HDC)WParam, Field.TextColor);
                SetBkColor((HDC)WParam, Field.BackColor);
                SetDCBrushColor((HDC)WParam, Field.BackColor);
                return (LRESULT)GetStockObject(DC_BRUSH);
            }
            SetTextColor((HDC)WParam, RGB(0, 0, 0));
            SetBkColor((HDC)WParam, RGB(255, 255, 255));
            return (LRESULT)GetStockObject(WHITE_BRUSH);
        }
    }
    return DefWindowProcW(Hwnd, Message, WParam, LParam);
}

}

using namespace lntweb;

extern "C" BOOL WINAPI
DllMain(HINSTANCE Instance, DWORD Reason, LPVOID)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        Module = Instance;
        DisableThreadLibraryCalls(Instance);
    }
    return TRUE;
}

HWND
lntweb::CreateViewWindow(HWND Parent, INT Id, const LNTWEB_HOST *Host, PCWSTR ClassName, DWORD Style)
{
    WNDCLASSEXW Class = { sizeof(Class) };

    if (!Host || Host->Size < sizeof(LNTWEB_HOST))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return nullptr;
    }
    if (!GetClassInfoExW(Module, ClassName, &Class))
    {
        Class.cbSize = sizeof(Class);
        Class.style = CS_DBLCLKS;
        Class.lpfnWndProc = ViewProc;
        Class.hInstance = Module;
        Class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        Class.lpszClassName = ClassName;
        if (!RegisterClassExW(&Class))
            return nullptr;
    }
    return CreateWindowExW(WS_EX_CONTROLPARENT, ClassName, nullptr, Style, 0, 0, 0, 0, Parent,
                           (HMENU)(INT_PTR)Id, Module, (LPVOID)Host);
}

extern "C" HWND WINAPI
LntWebCreate(HWND Parent, INT Id, const LNTWEB_HOST *Host)
{
    return CreateViewWindow(Parent, Id, Host, LNTWEB_CLASS, WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPCHILDREN | WS_TABSTOP);
}

namespace lntweb
{

void
SetViewSink(HWND Window, ViewSink *Sink)
{
    View *Self = (View *)GetWindowLongPtrW(Window, GWLP_USERDATA);

    if (Self)
        Self->Sink = Sink;
}

std::shared_ptr<Script>
ViewScript(HWND Window)
{
    View *Self = (View *)GetWindowLongPtrW(Window, GWLP_USERDATA);

    return Self ? Self->Engine : nullptr;
}

void
BeforeUnloadViewFrames(HWND Window)
{
    View *Self = (View *)GetWindowLongPtrW(Window, GWLP_USERDATA);

    if (Self)
        BeforeUnloadChildFrames(Self->Frames);
}

int
GetViewScroll(HWND Window)
{
    View *Self = (View *)GetWindowLongPtrW(Window, GWLP_USERDATA);

    return Self ? LoadedPageScroll(Self) : 0;
}

void
SetViewScroll(HWND Window, int Y)
{
    View *Self = (View *)GetWindowLongPtrW(Window, GWLP_USERDATA);

    if (!Self)
        return;
    Sync(Self);
    ScrollTo(Self, Y);
}

bool
GetViewContentSize(HWND Window, SIZE *Pixels, int *Dpi)
{
    View *Self = (View *)GetWindowLongPtrW(Window, GWLP_USERDATA);

    if (!Self || !Sync(Self) || !Self->Document)
        return false;
    Pixels->cx = (LONG)std::ceil(Self->Document->width().value());
    Pixels->cy = (LONG)std::ceil(Self->Document->height().value());
    *Dpi = Self->Dpi;
    return true;
}

BOOL
LoadView(HWND Window, const std::string &Html, const std::string &Url, bool Scripted, const DocumentInfo &Info)
{
    View *Self = (View *)GetWindowLongPtrW(Window, GWLP_USERDATA);

    if (!Self)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Self->Engine)
    {
        ScriptValue Ignored;
        EvaluateScript(Self->Engine, "__lntUnload()", Ignored);
    }
    /* The unload handlers of a frame still read the window of their parent */
    while (Self->Frames)
    {
        ChildFrames *Frames = Self->Frames;

        Self->Frames = nullptr;
        DestroyChildFrames(Frames);
    }
    StopScript(Self->Engine);
    Self->Engine.reset();
    Self->Dialog = Info.Dialog;
    Self->Url = Url;
    LONG Sequence = InterlockedIncrement(&Self->Sequence);
    SIZE Size = PageSize(Self);
    int Width = Size.cx, Height = std::max<LONG>(Size.cy, 1);
    std::string Page = Html;
    if (Self->Cache)
        Self->Cache->DropAhead();
    Self->Cache = std::make_shared<Resources>(Self->Host, Url);
    Self->Snapshot = std::make_shared<LayoutSnapshot>();

    if (Scripted || lntweb::HasScripts(Page))
    {
        Self->Browser = Info.Browser;
        Self->Engine = StartScript(Window, Sequence, Self->Host, Self->Cache, Page, Url, Width, Height, Self->Dpi,
                                   Self->Snapshot, Info);
        if (Self->Engine)
            return TRUE;
    }

    LoadJob *Job = new (std::nothrow) LoadJob;
    HMODULE Pinned;
    if (!Job)
        return FALSE;
    Job->Hwnd = Window;
    Job->Sequence = Sequence;
    Job->Html = std::move(Page);
    Job->Url = Url;
    Job->Cache = Self->Cache;
    Job->Width = Width;
    Job->Height = Height;
    Job->Dpi = Self->Dpi;

    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)(void *)LoadThread, &Pinned))
    {
        delete Job;
        return FALSE;
    }
    HANDLE Thread = CreateThread(nullptr, 0, LoadThread, Job, 0, nullptr);
    if (!Thread)
    {
        delete Job;
        FreeLibrary(Pinned);
        return FALSE;
    }
    CloseHandle(Thread);
    return TRUE;
}

}

extern "C" BOOL WINAPI
LntWebLoad(HWND Window, PCSTR Html, SIZE_T Length, PCSTR Url)
{
    if (!Html || !Url)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    DocumentInfo Info;
    Info.Browser = true;
    return LoadView(Window, std::string(Html, Length), Url, false, Info);
}
