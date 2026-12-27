/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Application window, dialogs, files and printing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "codec.h"
#include "effectdialog.h"
#include "psd.h"
#include "recovery.h"
#include "resource.h"
#include "studio.h"

#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <gdiplus.h>

namespace Paint
{

static const wchar_t ClassName[] = L"LiberNTPaint";
static const wchar_t SettingsKey[] = L"Software\\LiberNT\\Paint";
static const int MinWidth = 960, MinHeight = 640;
static const UINT_PTR BlinkTimer = 1, RecoveryTimer = 2;

struct FontEntry
{
    LOGFONTW Key;
    HFONT Handle;
};

class Shell : public Device
{
public:
    explicit Shell(HINSTANCE instance);
    virtual ~Shell();

    int Run(int argc, wchar_t **argv, int show);

    int TextWidth(const wchar_t *text, int count, const Face &face);
    int LineHeight(const Face &face);
    void PaintText(const Surface &target, const Box &box, const Box &clip, const wchar_t *text, int count,
                   const Face &face, Align align, Pixel color);
    Mask *TextMask(const wchar_t *text, int count, const Face &face, int margin);
    void PaintLogo(const Surface &target, const Box &box, const Box &clip);
    const char *IconData(Icon icon, int *size);
    void Text(int id, wchar_t *out, int size);
    void Invalidate(const Box &area);
    void Menu(int id, const Box &anchor);
    void EditLayerName(int index, const Box &box);
    void EditColorCode(const Box &box);
    void Run(int command);
    void TitleChanged();

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK EditProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                     DWORD_PTR context);
    static INT_PTR CALLBACK SizeProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam);

    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HitFrame(POINT screen);
    bool HandleCaption(UINT message, WPARAM wParam, LPARAM lParam);
    bool HandlePointer(UINT message, WPARAM wParam);
    void OnPaint();
    void OnSize();
    void PrepareMenu(HMENU menu);
    void TrackMenu(int id, const Box &anchor);
    void UpdateTip(float x, float y);
    void StartEdit(int index, const Box &box, const wchar_t *text);
    void FinishEdit(bool keep);
    HFONT FontFor(const Face &face);
    void Scale(UINT dpi);
    int Ask(int id, const wchar_t *name, UINT flags);

    void Open(const wchar_t *path);
    void OpenDialog();
    bool Save(int tab);
    bool SaveAs(int tab, bool copy);
    bool Close(int tab);
    bool CloseAll();
    void Print(const wchar_t *printer, const wchar_t *device, bool ask);
    void PrintTo(HDC dc, const wchar_t *title);
    void SetWallpaper();
    void NewPicture();
    void SizeDialog(bool canvas);
    void RunEffect(Effect kind, bool onLayer);
    void NewAdjustment(Effect kind);
    bool AcceptsLoss(Tab *item, const wchar_t *path);
    void Recover();
    void ChooseTextFont();
    void Copy(bool merged, bool cut);
    void Paste();
    void LoadSettings();
    void SaveSettings();
    void RefreshCursor();
    static int Modifiers();
    static LRESULT CALLBACK MenuFilter(int code, WPARAM wParam, LPARAM lParam);

    HINSTANCE m_Instance;
    HWND m_Window, m_Tips, m_Edit;
    HACCEL m_Keys;
    HDC m_Dc;
    HBITMAP m_Bitmap, m_OldBitmap;
    Surface m_Surface;
    UINT m_Dpi;
    Studio *m_Studio;
    FontEntry m_Fonts[32];
    int m_FontCount;
    int m_EditIndex;
    bool m_EditClosing;
    bool m_TrackingMouse;
    bool m_Releasing;
    int m_CaptionDown;
    HMENU m_MenuOpen;
    int m_MenuIndex, m_MenuNext;
    bool m_MenuNested, m_MenuOnPopup;
    Control m_TipControl;
    bool m_SizeCanvas, m_SizeBusy;
    int m_SizeWidth, m_SizeHeight;
    Sampling m_SizeMethod;
    Recovery m_Recovery;
};

static wchar_t *FileName(const wchar_t *path)
{
    return PathFindFileNameW(path);
}

Shell::Shell(HINSTANCE instance) :
    m_Instance(instance), m_Window(NULL), m_Tips(NULL), m_Edit(NULL), m_Keys(NULL), m_Dc(CreateCompatibleDC(NULL)),
    m_Bitmap(NULL), m_OldBitmap(NULL), m_Dpi(96), m_Studio(NULL), m_FontCount(0), m_EditIndex(-1),
    m_EditClosing(false), m_TrackingMouse(false), m_Releasing(false), m_CaptionDown(-1), m_MenuOpen(NULL), m_MenuIndex(-1),
    m_MenuNext(-1), m_MenuNested(false), m_MenuOnPopup(false), m_SizeCanvas(false), m_SizeBusy(false),
    m_SizeWidth(0), m_SizeHeight(0), m_SizeMethod(Sampling::Sharp)
{
    ZeroMemory(&m_Surface, sizeof(m_Surface));
    ZeroMemory(m_Fonts, sizeof(m_Fonts));
    ZeroMemory(&m_TipControl, sizeof(m_TipControl));
    m_Studio = new Studio(this);
}

Shell::~Shell()
{
    delete m_Studio;
    if (m_Bitmap)
    {
        SelectObject(m_Dc, m_OldBitmap);
        DeleteObject(m_Bitmap);
    }
    DeleteDC(m_Dc);
    for (int i = 0; i < m_FontCount; i++)
        DeleteObject(m_Fonts[i].Handle);
}

int Shell::Modifiers()
{
    return (GetKeyState(VK_SHIFT) < 0 ? ModShift : 0) | (GetKeyState(VK_CONTROL) < 0 ? ModControl : 0) |
           (GetKeyState(VK_MENU) < 0 ? ModAlt : 0);
}

HFONT Shell::FontFor(const Face &face)
{
    LOGFONTW key;
    static const wchar_t *Interface;

    if (!Interface)
    {
        static const wchar_t *const Names[] = { L"Segoe UI Variable Text", L"Segoe UI" };
        Interface = Names[1];
        for (int i = 0; i < 2; i++)
        {
            wchar_t real[LF_FACESIZE];
            HFONT font = CreateFontW(-20, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, Names[i]);
            HGDIOBJ old = SelectObject(m_Dc, font);
            GetTextFaceW(m_Dc, LF_FACESIZE, real);
            SelectObject(m_Dc, old);
            DeleteObject(font);
            if (!lstrcmpiW(real, Names[i]))
            {
                Interface = Names[i];
                break;
            }
        }
    }
    ZeroMemory(&key, sizeof(key));
    key.lfHeight = -Max(1, Paint::Round(face.Size));
    key.lfWeight = face.Weight;
    key.lfItalic = face.Italic;
    key.lfUnderline = face.Underline;
    key.lfCharSet = DEFAULT_CHARSET;
    key.lfQuality = face.Family ? ANTIALIASED_QUALITY : CLEARTYPE_QUALITY;
    StringCchCopyW(key.lfFaceName, LF_FACESIZE, face.Family ? face.Family : Interface);
    for (int i = 0; i < m_FontCount; i++)
    {
        if (!memcmp(&m_Fonts[i].Key, &key, sizeof(key)))
            return m_Fonts[i].Handle;
    }
    if (m_FontCount == (int)ARRAYSIZE(m_Fonts))
    {
        DeleteObject(m_Fonts[0].Handle);
        memmove(&m_Fonts[0], &m_Fonts[1], sizeof(m_Fonts) - sizeof(m_Fonts[0]));
        m_FontCount--;
    }
    m_Fonts[m_FontCount].Key = key;
    m_Fonts[m_FontCount].Handle = CreateFontIndirectW(&key);
    return m_Fonts[m_FontCount++].Handle;
}

int Shell::TextWidth(const wchar_t *text, int count, const Face &face)
{
    SIZE size = { 0, 0 };
    HGDIOBJ old = SelectObject(m_Dc, FontFor(face));

    if (count > 0)
        GetTextExtentPoint32W(m_Dc, text, count, &size);
    SelectObject(m_Dc, old);
    return size.cx;
}

int Shell::LineHeight(const Face &face)
{
    TEXTMETRICW metrics;
    HGDIOBJ old = SelectObject(m_Dc, FontFor(face));

    ZeroMemory(&metrics, sizeof(metrics));
    GetTextMetricsW(m_Dc, &metrics);
    SelectObject(m_Dc, old);
    return Max(1, (int)(metrics.tmHeight + metrics.tmExternalLeading));
}

void Shell::PaintText(const Surface &target, const Box &box, const Box &clip, const wchar_t *text, int count,
                      const Face &face, Align align, Pixel color)
{
    RECT rect = { box.Left, box.Top, box.Right, box.Bottom };
    HGDIOBJ old;

    if (clip.Empty() || target.Data != m_Surface.Data)
        return;
    SaveDC(m_Dc);
    old = SelectObject(m_Dc, FontFor(face));
    IntersectClipRect(m_Dc, clip.Left, clip.Top, clip.Right, clip.Bottom);
    SetBkMode(m_Dc, TRANSPARENT);
    SetTextColor(m_Dc, RGB(RedOf(color), GreenOf(color), BlueOf(color)));
    DrawTextW(m_Dc, text, count, &rect, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP |
              (align == Align::Left ? DT_LEFT : align == Align::Right ? DT_RIGHT : DT_CENTER));
    GdiFlush();
    SelectObject(m_Dc, old);
    RestoreDC(m_Dc, -1);
}

Mask *Shell::TextMask(const wchar_t *text, int count, const Face &face, int margin)
{
    int width = TextWidth(text, count, face) + 2 * margin, height = LineHeight(face);
    Mask *mask = Mask::Create(width, height);
    HDC dc = CreateCompatibleDC(NULL);
    void *bits;
    HBITMAP bitmap = mask ? MakeSection(dc, width, height, &bits) : NULL;

    if (!bitmap)
    {
        DeleteDC(dc);
        Drop(mask);
        return NULL;
    }
    HGDIOBJ oldBitmap = SelectObject(dc, bitmap), oldFont = SelectObject(dc, FontFor(face));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    ExtTextOutW(dc, margin, 0, 0, NULL, text, (UINT)count, NULL);
    GdiFlush();
    for (size_t i = 0; i < mask->Bytes(); i++)
        mask->Data[i] = (uint8_t)GreenOf(((const Pixel *)bits)[i]);
    SelectObject(dc, oldFont);
    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return mask;
}

void Shell::PaintLogo(const Surface &target, const Box &box, const Box &clip)
{
    HICON icon;

    if (Intersect(box, clip).Empty() || target.Data != m_Surface.Data)
        return;
    icon = (HICON)LoadImageW(m_Instance, MAKEINTRESOURCEW(IDI_PAINT), IMAGE_ICON, box.Width(), box.Height(), 0);
    if (!icon)
        return;
    SaveDC(m_Dc);
    IntersectClipRect(m_Dc, clip.Left, clip.Top, clip.Right, clip.Bottom);
    DrawIconEx(m_Dc, box.Left, box.Top, icon, box.Width(), box.Height(), 0, NULL, DI_NORMAL);
    GdiFlush();
    RestoreDC(m_Dc, -1);
    DestroyIcon(icon);
}

const char *Shell::IconData(Icon icon, int *size)
{
    HRSRC resource = FindResourceW(m_Instance, MAKEINTRESOURCEW(IDR_ICON_FIRST + (int)icon), (LPCWSTR)RT_RCDATA);
    HGLOBAL data = resource ? LoadResource(m_Instance, resource) : NULL;

    *size = resource ? (int)SizeofResource(m_Instance, resource) : 0;
    return data ? (const char *)LockResource(data) : NULL;
}

void Shell::Text(int id, wchar_t *out, int size)
{
    out[0] = 0;
    LoadStringW(m_Instance, (UINT)id, out, size);
}

void Shell::Invalidate(const Box &area)
{
    RECT rect = { area.Left, area.Top, area.Right, area.Bottom };

    if (m_Window && !area.Empty())
        InvalidateRect(m_Window, &rect, FALSE);
}

int Shell::Ask(int id, const wchar_t *name, UINT flags)
{
    wchar_t format[512], text[1024], title[64];

    Text(id, format, ARRAYSIZE(format));
    Format(text, ARRAYSIZE(text), format, name, 0, 0);
    Text(IDS_APP, title, ARRAYSIZE(title));
    return MessageBoxW(m_Window, text, title, flags);
}

void Shell::PrepareMenu(HMENU menu)
{
    int count = GetMenuItemCount(menu);

    for (int i = 0; i < count; i++)
    {
        HMENU sub = GetSubMenu(menu, i);
        UINT id = GetMenuItemID(menu, i);
        bool enabled, checked;
        if (sub)
        {
            PrepareMenu(sub);
            continue;
        }
        if (!id || !m_Studio->Query((int)id, &enabled, &checked))
            continue;
        EnableMenuItem(menu, (UINT)i, MF_BYPOSITION | (enabled ? MF_ENABLED : MF_GRAYED));
        CheckMenuItem(menu, (UINT)i, MF_BYPOSITION | (checked ? MF_CHECKED : MF_UNCHECKED));
    }
}

static Shell *MenuShell;

LRESULT CALLBACK Shell::MenuFilter(int code, WPARAM wParam, LPARAM lParam)
{
    const MSG *message = (const MSG *)lParam;
    Shell *self = MenuShell;

    if (code == MSGF_MENU && self && self->m_MenuIndex >= 0)
    {
        int next = -1;
        if (message->message == WM_MOUSEMOVE)
        {
            POINT at;
            GetCursorPos(&at);
            ScreenToClient(self->m_Window, &at);
            Control control = self->m_Studio->HitTest((float)at.x, (float)at.y);
            if (control.Id == Part::Menu && control.Index != self->m_MenuIndex)
                next = control.Index;
        }
        else if (message->message == WM_KEYDOWN && message->wParam == VK_LEFT && !self->m_MenuNested)
            next = (self->m_MenuIndex + 5) % 6;
        else if (message->message == WM_KEYDOWN && message->wParam == VK_RIGHT && !self->m_MenuOnPopup)
            next = (self->m_MenuIndex + 1) % 6;
        if (next >= 0)
        {
            self->m_MenuNext = next;
            EndMenu();
            return 1;
        }
    }
    return CallNextHookEx(NULL, code, wParam, lParam);
}

void Shell::Menu(int id, const Box &anchor)
{
    Box place = anchor;

    m_MenuNext = id >= IDM_FILE && id < IDM_FILE + 6 && !anchor.Empty() ? id - IDM_FILE : -1;
    if (m_MenuNext < 0)
    {
        m_MenuIndex = -1;
        TrackMenu(id, place);
        return;
    }
    while (m_MenuNext >= 0)
    {
        const Control *control = m_Studio->Find(Part::Menu, m_MenuNext);
        m_MenuIndex = m_MenuNext;
        m_MenuNext = -1;
        if (!control)
            break;
        m_Studio->PointerMove((control->Area.Left + control->Area.Right) / 2.0f, control->Area.Top + 1.0f, 0, 1);
        place = control->Area;
        TrackMenu(IDM_FILE + m_MenuIndex, place);
    }
    m_MenuIndex = -1;
}

void Shell::TrackMenu(int id, const Box &anchor)
{
    HMENU bar = LoadMenuW(m_Instance, MAKEINTRESOURCEW(id)), menu = GetSubMenu(bar, 0);
    POINT at = { anchor.Left, anchor.Bottom };
    TPMPARAMS avoid = { sizeof(avoid), { anchor.Left, anchor.Top, anchor.Right, anchor.Bottom } };
    UINT command;
    HHOOK hook;
    MSG click;

    if (!menu)
        return;
    PrepareMenu(menu);
    ClientToScreen(m_Window, &at);
    MapWindowPoints(m_Window, NULL, (POINT *)&avoid.rcExclude, 2);
    UpdateWindow(m_Window);
    m_MenuOpen = menu;
    m_MenuNested = m_MenuOnPopup = false;
    MenuShell = this;
    hook = SetWindowsHookExW(WH_MSGFILTER, MenuFilter, NULL, GetCurrentThreadId());
    command = (UINT)TrackPopupMenuEx(menu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD | TPM_LEFTBUTTON |
                                     TPM_VERTICAL, at.x, at.y, m_Window, &avoid);
    if (hook)
        UnhookWindowsHookEx(hook);
    MenuShell = NULL;
    m_MenuOpen = NULL;
    DestroyMenu(bar);
    if (!command && PeekMessageW(&click, m_Window, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_NOREMOVE) &&
        anchor.Contains(GET_X_LPARAM(click.lParam), GET_Y_LPARAM(click.lParam)))
        PeekMessageW(&click, m_Window, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE);
    m_Studio->PointerCancel();
    if (command)
        PostMessageW(m_Window, WM_COMMAND, command, 0);
}

void Shell::StartEdit(int index, const Box &box, const wchar_t *text)
{
    Face face = { NULL, 14.0f * m_Dpi / 96, index < 0 ? 400 : 600, false, false };

    FinishEdit(true);
    m_EditIndex = index;
    m_Edit = CreateWindowExW(0, L"EDIT", text, WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, box.Left, box.Top,
                             box.Width(), box.Height(), m_Window, NULL, m_Instance, NULL);
    if (!m_Edit)
        return;
    SetWindowTheme(m_Edit, L"DarkMode_CFD", NULL);
    SendMessageW(m_Edit, WM_SETFONT, (WPARAM)FontFor(face), FALSE);
    SendMessageW(m_Edit, EM_SETLIMITTEXT, index < 0 ? 9 : MaxName - 1, 0);
    SetWindowSubclass(m_Edit, EditProc, 0, (DWORD_PTR)this);
    SendMessageW(m_Edit, EM_SETSEL, 0, -1);
    SetFocus(m_Edit);
}

static bool ParseColor(const wchar_t *text, Pixel *color)
{
    unsigned value = 0;
    int digits = 0;

    for (; *text; text++)
    {
        int digit = *text >= '0' && *text <= '9' ? *text - '0' : *text >= 'a' && *text <= 'f' ? *text - 'a' + 10 :
                    *text >= 'A' && *text <= 'F' ? *text - 'A' + 10 : -1;
        if (*text == '#' || *text == ' ')
            continue;
        if (digit < 0 || ++digits > 6)
            return false;
        value = value << 4 | (unsigned)digit;
    }
    if (digits == 3)
        value = ((value >> 8 & 15) * 0x110000) | ((value >> 4 & 15) * 0x1100) | ((value & 15) * 0x11);
    else if (digits != 6)
        return false;
    *color = 0xFF000000 | value;
    return true;
}

void Shell::FinishEdit(bool keep)
{
    wchar_t text[MaxName];
    HWND edit = m_Edit;
    Pixel color;

    if (!edit || m_EditClosing)
        return;
    m_EditClosing = true;
    GetWindowTextW(edit, text, ARRAYSIZE(text));
    m_Edit = NULL;
    DestroyWindow(edit);
    m_EditClosing = false;
    if (GetForegroundWindow() == m_Window)
        SetFocus(m_Window);
    if (!keep)
        return;
    if (m_EditIndex >= 0)
        m_Studio->RenameLayer(m_EditIndex, text);
    else if (ParseColor(text, &color))
        m_Studio->SetColor(0, color);
}

void Shell::EditLayerName(int index, const Box &box)
{
    StartEdit(index, box, m_Studio->Doc()->LayerAt(index).Name);
}

void Shell::EditColorCode(const Box &box)
{
    wchar_t text[16];

    StringCchPrintfW(text, ARRAYSIZE(text), L"%06X", m_Studio->Options().Colors[0] & 0xFFFFFF);
    StartEdit(-1, box, text);
}

LRESULT CALLBACK Shell::EditProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                 DWORD_PTR context)
{
    Shell *self = (Shell *)context;

    switch (message)
    {
        case WM_KEYDOWN:
            if (wParam == VK_RETURN || wParam == VK_ESCAPE || wParam == VK_TAB)
            {
                self->FinishEdit(wParam != VK_ESCAPE);
                return 0;
            }
            break;
        case WM_CHAR:
            if (wParam == VK_RETURN || wParam == VK_ESCAPE || wParam == VK_TAB)
                return 0;
            break;
        case WM_KILLFOCUS:
        {
            LRESULT result = DefSubclassProc(window, message, wParam, lParam);
            self->FinishEdit(true);
            return result;
        }
        case WM_NCDESTROY:
            RemoveWindowSubclass(window, EditProc, id);
            break;
    }
    return DefSubclassProc(window, message, wParam, lParam);
}

void Shell::TitleChanged()
{
    wchar_t title[256], app[64];

    if (!m_Window)
        return;
    Text(IDS_APP, app, ARRAYSIZE(app));
    if (m_Studio->Doc())
        StringCchPrintfW(title, ARRAYSIZE(title), L"%s - %s", m_Studio->At(m_Studio->CurrentTab())->Title, app);
    else
        StringCchCopyW(title, ARRAYSIZE(title), app);
    SetWindowTextW(m_Window, title);
}

void Shell::Open(const wchar_t *path)
{
    wchar_t full[MaxPathText], name[MaxName];
    Document *document;
    LoadResult result;

    if (!GetFullPathNameW(path, ARRAYSIZE(full), full, NULL))
        StringCchCopyW(full, ARRAYSIZE(full), path);
    for (int i = 0; i < m_Studio->TabCount(); i++)
    {
        if (!lstrcmpiW(m_Studio->At(i)->Path, full))
        {
            m_Studio->SelectTab(i);
            return;
        }
    }
    SetCursor(LoadCursorW(NULL, IDC_WAIT));
    Text(IDS_BACKGROUND_LAYER, name, ARRAYSIZE(name));
    result = LoadPicture(full, name, &document);
    SetCursor(LoadCursorW(NULL, IDC_ARROW));
    if (result == LoadResult::Empty)
        document = Document::Create(1152, 648, name, true);
    if (!document)
    {
        Ask(result == LoadResult::TooLarge ? IDS_TOO_LARGE : IDS_OPEN_FAILED, FileName(full), MB_OK | MB_ICONWARNING);
        return;
    }
    if (m_Studio->TabCount() == 1 && !m_Studio->At(0)->Path[0] && !m_Studio->Doc()->Modified())
        m_Studio->CloseTab(0);
    if (m_Studio->AddTab(document, full, FileName(full)) < 0)
        Ask(IDS_NO_MEMORY, NULL, MB_OK | MB_ICONWARNING);
    else
        SHAddToRecentDocs(SHARD_PATHW, full);
}

static bool HasLayers(const Document *document)
{
    return document->LayerCount() > 1 || document->LayerAt(0).Cover || document->LayerAt(0).Adjust.Kind != Effect::None;
}

bool Shell::AcceptsLoss(Tab *item, const wchar_t *path)
{
    bool photoshop = IsPsdName(path);

    if (item->FlatSaveAccepted || (photoshop ? FitsPsd(item->Doc) : KeepsLayers(path) || !HasLayers(item->Doc)))
        return true;
    if (Ask(photoshop ? IDS_PSD_LOST : IDS_LAYERS_LOST, NULL, MB_OKCANCEL | MB_ICONINFORMATION) != IDOK)
        return false;
    item->FlatSaveAccepted = true;
    return true;
}

static void SplitFilter(wchar_t *filter)
{
    for (; *filter; filter++)
    {
        if (*filter == '|')
            *filter = 0;
    }
}

void Shell::OpenDialog()
{
    static const DWORD Room = 32768;
    wchar_t filter[512], *files = (wchar_t *)Allocate(Room, sizeof(wchar_t));
    OPENFILENAMEW open;

    if (!files)
        return;
    Text(IDS_FILTER_OPEN, filter, ARRAYSIZE(filter) - 1);
    filter[lstrlenW(filter) + 1] = 0;
    SplitFilter(filter);
    ZeroMemory(&open, sizeof(open));
    open.lStructSize = sizeof(open);
    open.hwndOwner = m_Window;
    open.lpstrFilter = filter;
    open.lpstrFile = files;
    open.nMaxFile = Room;
    open.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_ALLOWMULTISELECT;
    if (GetOpenFileNameW(&open))
    {
        const wchar_t *name = files + open.nFileOffset;
        if (open.nFileOffset && files[open.nFileOffset - 1])
            Open(files);
        else
        {
            for (; *name; name += lstrlenW(name) + 1)
            {
                wchar_t path[MaxPathText];
                StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\%s", files, name);
                Open(path);
            }
        }
    }
    Free(files);
}

bool Shell::Save(int tab)
{
    Tab *item = m_Studio->At(tab);
    static const wchar_t *const Saved[] = { L".lpaint", L".png", L".jpg", L".jpeg", L".jpe", L".jfif", L".bmp",
                                            L".dib", L".gif", L".tif", L".tiff", L".psd" };
    const wchar_t *extension = PathFindExtensionW(item->Path);
    bool known = false;

    m_Studio->FinishPending();
    for (int i = 0; i < (int)ARRAYSIZE(Saved); i++)
        known |= !lstrcmpiW(extension, Saved[i]);
    if (!item->Path[0] || !known)
        return SaveAs(tab, false);
    if (!AcceptsLoss(item, item->Path))
        return SaveAs(tab, false);
    if (!SavePicture(item->Doc, item->Path))
    {
        Ask(IDS_SAVE_FAILED, item->Title, MB_OK | MB_ICONWARNING);
        return false;
    }
    item->Doc->MarkSaved();
    m_Recovery.Forget(item);
    m_Studio->Refresh();
    return true;
}

bool Shell::SaveAs(int tab, bool copy)
{
    static const wchar_t *const Extensions[] = { L".lpaint", L".png", L".jpg", L".bmp", L".gif", L".tif",
                                                 L".psd" };
    int first = copy ? 1 : 0;
    Tab *item = m_Studio->At(tab);
    wchar_t filter[512], path[MaxPathText];
    OPENFILENAMEW save;

    m_Studio->FinishPending();
    Text(copy ? IDS_FILTER_EXPORT : IDS_FILTER_SAVE, filter, ARRAYSIZE(filter) - 1);
    filter[lstrlenW(filter) + 1] = 0;
    SplitFilter(filter);
    StringCchCopyW(path, ARRAYSIZE(path), item->Path[0] ? item->Path : item->Title);
    if (item->Path[0])
        PathRemoveExtensionW(path);
    ZeroMemory(&save, sizeof(save));
    save.lStructSize = sizeof(save);
    save.hwndOwner = m_Window;
    save.lpstrFilter = filter;
    save.nFilterIndex = 1;
    save.lpstrFile = path;
    save.nMaxFile = ARRAYSIZE(path);
    save.Flags = OFN_EXPLORER | OFN_HIDEREADONLY | OFN_PATHMUSTEXIST;
    if (!copy && !HasLayers(item->Doc))
    {
        save.nFilterIndex = 2;
        for (int i = 0; i < (int)ARRAYSIZE(Extensions); i++)
        {
            if (!lstrcmpiW(PathFindExtensionW(item->Path), Extensions[i]))
                save.nFilterIndex = (DWORD)i + 1;
        }
    }
    if (!GetSaveFileNameW(&save))
        return false;
    if (save.nFilterIndex >= 1 && (int)save.nFilterIndex + first <= (int)ARRAYSIZE(Extensions))
    {
        const wchar_t *wanted = Extensions[save.nFilterIndex - 1 + first], *given = PathFindExtensionW(path);
        bool known = false;
        for (int i = first; i < (int)ARRAYSIZE(Extensions); i++)
            known |= !lstrcmpiW(given, Extensions[i]);
        known |= !lstrcmpiW(given, L".jpeg") || !lstrcmpiW(given, L".tiff") || !lstrcmpiW(given, L".dib");
        if (!known)
            StringCchCatW(path, ARRAYSIZE(path), wanted);
    }
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES &&
        Ask(IDS_REPLACE, FileName(path), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return false;
    if ((!copy || IsPsdName(path)) && !AcceptsLoss(item, path))
        return false;
    SetCursor(LoadCursorW(NULL, IDC_WAIT));
    if (!SavePicture(item->Doc, path))
    {
        Ask(IDS_SAVE_FAILED, FileName(path), MB_OK | MB_ICONWARNING);
        return false;
    }
    SHAddToRecentDocs(SHARD_PATHW, path);
    if (copy)
        return true;
    item->Doc->MarkSaved();
    m_Recovery.Forget(item);
    m_Studio->SetTabPath(tab, path, FileName(path));
    return true;
}

bool Shell::Close(int tab)
{
    m_Studio->FinishPending();
    if (m_Studio->At(tab)->Doc->Modified())
    {
        int answer;
        m_Studio->SelectTab(tab);
        answer = Ask(IDS_SAVE_CHANGES, m_Studio->At(tab)->Title, MB_YESNOCANCEL | MB_ICONQUESTION);
        if (answer != IDYES && answer != IDNO)
            return false;
        if (answer == IDYES && !Save(tab))
            return false;
    }
    m_Recovery.Forget(m_Studio->At(tab));
    m_Studio->CloseTab(tab);
    return true;
}

bool Shell::CloseAll()
{
    FinishEdit(true);
    while (m_Studio->TabCount())
    {
        if (!Close(m_Studio->CurrentTab()))
            return false;
    }
    return true;
}

void Shell::NewPicture()
{
    wchar_t name[MaxName];

    Text(IDS_BACKGROUND_LAYER, name, ARRAYSIZE(name));
    if (m_Studio->AddTab(Document::Create(1152, 648, name, true), L"", NULL) < 0)
        Ask(IDS_NO_MEMORY, NULL, MB_OK | MB_ICONWARNING);
}

void Shell::PrintTo(HDC dc, const wchar_t *title)
{
    const Image *flat = m_Studio->Doc()->Flat();
    int pageWidth = GetDeviceCaps(dc, HORZRES), pageHeight = GetDeviceCaps(dc, VERTRES);
    int width = pageWidth, height = MulDiv(pageWidth, flat->Height, flat->Width);
    Image *paper = flat->Clone();
    DOCINFOW job;
    BITMAPINFO info;
    bool good;

    if (height > pageHeight)
    {
        height = pageHeight;
        width = MulDiv(pageHeight, flat->Width, flat->Height);
    }
    ZeroMemory(&job, sizeof(job));
    job.cbSize = sizeof(job);
    job.lpszDocName = title;
    ZeroMemory(&info, sizeof(info));
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = flat->Width;
    info.bmiHeader.biHeight = -flat->Height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    for (size_t i = 0; paper && i < (size_t)flat->Width * flat->Height; i++)
        paper->Data[i] = Over(paper->Data[i], 0xFFFFFFFF);
    good = paper && StartDocW(dc, &job) > 0;
    if (good)
    {
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, NULL);
        good = StartPage(dc) > 0 &&
               StretchDIBits(dc, (pageWidth - width) / 2, (pageHeight - height) / 2, width, height, 0, 0, flat->Width,
                             flat->Height, paper->Data, &info, DIB_RGB_COLORS, SRCCOPY) != (int)GDI_ERROR &&
               EndPage(dc) > 0;
        if (good)
            good = EndDoc(dc) > 0;
        else
            AbortDoc(dc);
    }
    Drop(paper);
    if (!good)
        Ask(IDS_PRINT_FAILED, NULL, MB_OK | MB_ICONWARNING);
}

void Shell::Print(const wchar_t *printer, const wchar_t *device, bool ask)
{
    PRINTDLGW print;
    HDC dc;

    if (!m_Studio->Doc())
        return;
    m_Studio->FinishPending();
    if (printer)
        dc = CreateDCW(device ? device : L"WINSPOOL", printer, NULL, NULL);
    else
    {
        ZeroMemory(&print, sizeof(print));
        print.lStructSize = sizeof(print);
        print.hwndOwner = m_Window;
        print.Flags = PD_RETURNDC | PD_NOPAGENUMS | PD_NOSELECTION | (ask ? 0 : PD_RETURNDEFAULT);
        if (!PrintDlgW(&print))
            return;
        dc = print.hDC;
        GlobalFree(print.hDevMode);
        GlobalFree(print.hDevNames);
    }
    if (!dc)
    {
        Ask(IDS_PRINT_FAILED, NULL, MB_OK | MB_ICONWARNING);
        return;
    }
    PrintTo(dc, m_Studio->At(m_Studio->CurrentTab())->Title);
    DeleteDC(dc);
}

void Shell::SetWallpaper()
{
    wchar_t path[MAX_PATH];

    m_Studio->FinishPending();
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_APPDATA | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, path)) ||
        !PathAppendW(path, L"LiberNT Paint") ||
        (!CreateDirectoryW(path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) ||
        !PathAppendW(path, L"Wallpaper.bmp") || !SaveImage(m_Studio->Doc()->Flat(), path) ||
        !SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, path, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE))
        Ask(IDS_SAVE_FAILED, L"Wallpaper.bmp", MB_OK | MB_ICONWARNING);
}

INT_PTR CALLBACK Shell::SizeProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
{
    Shell *self = (Shell *)GetWindowLongPtrW(dialog, DWLP_USER);

    switch (message)
    {
        case WM_INITDIALOG:
        {
            wchar_t text[64], label[96];
            int length;
            self = (Shell *)lParam;
            SetWindowLongPtrW(dialog, DWLP_USER, lParam);
            HMENU menu = LoadMenuW(self->m_Instance, MAKEINTRESOURCEW(IDM_IMAGE));
            label[0] = 0;
            GetMenuStringW(menu, self->m_SizeCanvas ? CMD_CANVAS_SIZE : CMD_RESIZE, label, ARRAYSIZE(label),
                           MF_BYCOMMAND);
            DestroyMenu(menu);
            for (length = 0; label[length] && label[length] != '\t' && label[length] != '.'; length++)
                ;
            label[length] = 0;
            for (int from = 0, to = 0; from <= length; from++)
            {
                if (label[from] != '&')
                    text[Min(to++, 63)] = label[from];
            }
            SetWindowTextW(dialog, text);
            self->m_SizeBusy = true;
            SetDlgItemInt(dialog, IDC_WIDTH, (UINT)self->m_SizeWidth, FALSE);
            SetDlgItemInt(dialog, IDC_HEIGHT, (UINT)self->m_SizeHeight, FALSE);
            self->m_SizeBusy = false;
            CheckDlgButton(dialog, IDC_KEEP_RATIO, self->m_SizeCanvas ? BST_UNCHECKED : BST_CHECKED);
            CheckDlgButton(dialog, IDC_CENTER, BST_CHECKED);
            ShowWindow(GetDlgItem(dialog, self->m_SizeCanvas ? IDC_KEEP_RATIO : IDC_CENTER), SW_HIDE);
            for (int i = 0; i < 3; i++)
            {
                self->Text(IDS_SHARP + i, label, ARRAYSIZE(label));
                SendDlgItemMessageW(dialog, IDC_METHOD, CB_ADDSTRING, 0, (LPARAM)label);
            }
            SendDlgItemMessageW(dialog, IDC_METHOD, CB_SETCURSEL, (WPARAM)self->m_SizeMethod, 0);
            ShowWindow(GetDlgItem(dialog, IDC_METHOD), self->m_SizeCanvas ? SW_HIDE : SW_SHOW);
            ShowWindow(GetDlgItem(dialog, IDC_METHOD_LABEL), self->m_SizeCanvas ? SW_HIDE : SW_SHOW);
            SendDlgItemMessageW(dialog, IDC_WIDTH, EM_SETLIMITTEXT, 5, 0);
            SendDlgItemMessageW(dialog, IDC_HEIGHT, EM_SETLIMITTEXT, 5, 0);
            return TRUE;
        }

        case WM_COMMAND:
            if (HIWORD(wParam) == EN_CHANGE && self && !self->m_SizeBusy &&
                IsDlgButtonChecked(dialog, IDC_KEEP_RATIO))
            {
                bool wide = LOWORD(wParam) == IDC_WIDTH;
                int value = (int)GetDlgItemInt(dialog, LOWORD(wParam), NULL, FALSE);
                int other = wide ? MulDiv(value, self->m_SizeHeight, self->m_SizeWidth) :
                                   MulDiv(value, self->m_SizeWidth, self->m_SizeHeight);
                self->m_SizeBusy = true;
                SetDlgItemInt(dialog, wide ? IDC_HEIGHT : IDC_WIDTH, (UINT)Max(1, other), FALSE);
                self->m_SizeBusy = false;
                return TRUE;
            }
            if (LOWORD(wParam) == IDCANCEL)
                EndDialog(dialog, IDCANCEL);
            else if (LOWORD(wParam) == IDOK)
            {
                int width = (int)GetDlgItemInt(dialog, IDC_WIDTH, NULL, FALSE);
                int height = (int)GetDlgItemInt(dialog, IDC_HEIGHT, NULL, FALSE);
                if (width < 1 || height < 1 || width > MaxSide || height > MaxSide ||
                    (int64_t)width * height > MaxPixels)
                {
                    self->Ask(IDS_TOO_LARGE, NULL, MB_OK | MB_ICONWARNING);
                    return TRUE;
                }
                self->m_SizeWidth = width;
                self->m_SizeHeight = height;
                self->m_SizeMethod = (Sampling)Clamp((int)SendDlgItemMessageW(dialog, IDC_METHOD, CB_GETCURSEL, 0, 0),
                                                     0, 2);
                EndDialog(dialog, IsDlgButtonChecked(dialog, IDC_CENTER) ? IDYES : IDOK);
            }
            return TRUE;
    }
    return FALSE;
}

void Shell::SizeDialog(bool canvas)
{
    INT_PTR answer;
    int width, height;
    bool good;

    m_Studio->FinishPending();
    m_SizeCanvas = canvas;
    m_SizeWidth = width = m_Studio->Doc()->Width();
    m_SizeHeight = height = m_Studio->Doc()->Height();
    answer = DialogBoxParamW(m_Instance, MAKEINTRESOURCEW(IDD_SIZE), m_Window, SizeProc, (LPARAM)this);
    if ((answer != IDOK && answer != IDYES) || (width == m_SizeWidth && height == m_SizeHeight))
        return;
    SetCursor(LoadCursorW(NULL, IDC_WAIT));
    good = canvas ? m_Studio->ResizeCanvas(m_SizeWidth, m_SizeHeight, answer == IDYES) :
                    m_Studio->ResizeImage(m_SizeWidth, m_SizeHeight, m_SizeMethod);
    if (!good)
        Ask(IDS_NO_MEMORY, NULL, MB_OK | MB_ICONWARNING);
}

void Shell::RunEffect(Effect kind, bool onLayer)
{
    const Slider *sliders;
    Tuning tuning;
    bool keep;

    if (!m_Studio->StartEffect(kind, onLayer, &tuning))
        return;
    keep = !SlidersOf(tuning.Kind, &sliders) || AskEffect(m_Instance, m_Window, m_Studio, &tuning);
    SetCursor(LoadCursorW(NULL, IDC_WAIT));
    m_Studio->EndEffect(tuning, keep);
}

void Shell::NewAdjustment(Effect kind)
{
    const Settings &settings = m_Studio->Options();
    const Slider *sliders;
    Tuning tuning;
    bool keep;

    DefaultTuning(kind, settings.Colors[0], settings.Colors[1], &tuning);
    if (!m_Studio->AddAdjustment(tuning) || !SlidersOf(kind, &sliders) ||
        !m_Studio->StartEffect(Effect::None, true, &tuning))
        return;
    keep = AskEffect(m_Instance, m_Window, m_Studio, &tuning);
    if (!m_Studio->EndEffect(tuning, false))
        return;
    m_Studio->DropAdjustment();
    if (keep)
        m_Studio->AddAdjustment(tuning);
}

void Shell::Recover()
{
    wchar_t path[MAX_PATH], format[64];

    if (FAILED(SHGetFolderPathW(NULL, CSIDL_APPDATA | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, path)) ||
        !PathAppendW(path, L"LiberNT Paint") ||
        (!CreateDirectoryW(path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) ||
        !PathAppendW(path, L"Recovery") || !m_Recovery.Open(path))
        return;
    Text(IDS_RECOVERED, format, ARRAYSIZE(format));
    m_Recovery.Restore(m_Studio, format);
    SetTimer(m_Window, RecoveryTimer, 5000, NULL);
}

void Shell::ChooseTextFont()
{
    const Settings &settings = m_Studio->Options();
    LOGFONTW font;
    CHOOSEFONTW choose;

    ZeroMemory(&font, sizeof(font));
    font.lfHeight = -Paint::Round(settings.FontSize);
    font.lfWeight = settings.FontWeight;
    font.lfItalic = settings.FontItalic;
    font.lfUnderline = settings.FontUnderline;
    font.lfCharSet = DEFAULT_CHARSET;
    StringCchCopyW(font.lfFaceName, LF_FACESIZE, settings.FontName);
    ZeroMemory(&choose, sizeof(choose));
    choose.lStructSize = sizeof(choose);
    choose.hwndOwner = m_Window;
    choose.lpLogFont = &font;
    choose.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_EFFECTS | CF_NOVERTFONTS;
    choose.rgbColors = RGB(RedOf(settings.Colors[0]), GreenOf(settings.Colors[0]), BlueOf(settings.Colors[0]));
    if (!ChooseFontW(&choose))
        return;
    if (choose.rgbColors != RGB(RedOf(settings.Colors[0]), GreenOf(settings.Colors[0]), BlueOf(settings.Colors[0])))
        m_Studio->SetColor(0, MakePixel(255, GetRValue(choose.rgbColors), GetGValue(choose.rgbColors),
                                        GetBValue(choose.rgbColors)));
    m_Studio->SetFont(font.lfFaceName, (float)abs((int)font.lfHeight), font.lfWeight, font.lfItalic != 0,
                      font.lfUnderline != 0);
}

void Shell::Copy(bool merged, bool cut)
{
    Image *image;

    m_Studio->FinishPending();
    image = m_Studio->Doc()->CopySelection(merged);
    if (!image || !CopyImage(m_Window, image))
        Ask(IDS_NO_MEMORY, NULL, MB_OK | MB_ICONWARNING);
    else if (cut)
        m_Studio->Command(CMD_CLEAR);
    Drop(image);
}

void Shell::Paste()
{
    Image *image;

    if (m_Studio->Typing())
    {
        if (OpenClipboard(m_Window))
        {
            HANDLE data = GetClipboardData(CF_UNICODETEXT);
            const wchar_t *text = data ? (const wchar_t *)GlobalLock(data) : NULL;
            for (; text && *text; text++)
            {
                if (*text != '\n')
                    m_Studio->Char(*text);
            }
            if (data)
                GlobalUnlock(data);
            CloseClipboard();
        }
        return;
    }
    if (IsClipboardFormatAvailable(CF_HDROP) && OpenClipboard(m_Window))
    {
        HDROP drop = (HDROP)GetClipboardData(CF_HDROP);
        wchar_t path[MaxPathText];
        bool found = drop && DragQueryFileW(drop, 0, path, ARRAYSIZE(path));
        CloseClipboard();
        if (found)
            Open(path);
        return;
    }
    image = PasteClipboard(m_Window);
    if (!image || !m_Studio->PasteImage(image))
        Ask(IDS_PASTE_FAILED, NULL, MB_OK | MB_ICONINFORMATION);
}

void Shell::Run(int command)
{
    int tab = m_Studio->CurrentTab();
    bool enabled, checked;

    if (m_Studio->Tracking())
        return;
    m_Studio->Query(command, &enabled, &checked);
    if (!enabled)
        return;
    if (command > CMD_EFFECT_FIRST && command < CMD_EFFECT_FIRST + (int)Effect::Count)
    {
        RunEffect((Effect)(command - CMD_EFFECT_FIRST), false);
        return;
    }
    if (command > CMD_ADJUST_FIRST && command < CMD_ADJUST_FIRST + (int)Effect::Count)
    {
        NewAdjustment((Effect)(command - CMD_ADJUST_FIRST));
        return;
    }
    switch (command)
    {
        case CMD_ADJUST_EDIT: RunEffect(Effect::None, true); break;
        case CMD_NEW: NewPicture(); break;
        case CMD_OPEN: OpenDialog(); break;
        case CMD_SAVE: Save(tab); break;
        case CMD_SAVE_AS: SaveAs(tab, false); break;
        case CMD_EXPORT: SaveAs(tab, true); break;
        case CMD_PRINT: Print(NULL, NULL, true); break;
        case CMD_WALLPAPER: SetWallpaper(); break;
        case CMD_CLOSE: Close(tab); break;
        case CMD_EXIT: PostMessageW(m_Window, WM_CLOSE, 0, 0); break;
        case CMD_CUT: Copy(false, true); break;
        case CMD_COPY: Copy(false, false); break;
        case CMD_COPY_MERGED: Copy(true, false); break;
        case CMD_PASTE: Paste(); break;
        case CMD_RESIZE: SizeDialog(false); break;
        case CMD_CANVAS_SIZE: SizeDialog(true); break;
        case CMD_FONT: ChooseTextFont(); break;
        case CMD_ABOUT:
        {
            wchar_t app[64], about[96];
            Text(IDS_APP, app, ARRAYSIZE(app));
            Text(IDS_ABOUT, about, ARRAYSIZE(about));
            ShellAboutW(m_Window, app, about, LoadIconW(m_Instance, MAKEINTRESOURCEW(IDI_PAINT)));
            break;
        }
        default: m_Studio->Command(command); break;
    }
}

void Shell::LoadSettings()
{
    Settings saved;
    DWORD size = sizeof(saved), type = 0;
    HKEY key;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, SettingsKey, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;
    if (RegQueryValueExW(key, L"Tools", NULL, &type, (BYTE *)&saved, &size) == ERROR_SUCCESS && type == REG_BINARY &&
        size == sizeof(saved))
    {
        if (ValidSettings(&saved))
        {
            saved.FontName[31] = 0;
            saved.Shown[(int)GroupOf((Tool)saved.CurrentTool)] = saved.CurrentTool;
            if (saved.CurrentTool == (int)Tool::Crop || saved.CurrentTool == (int)Tool::Ruler)
                saved.CurrentTool = (int)Tool::Brush;
            m_Studio->Options() = saved;
            m_Studio->SetColor(1, saved.Colors[1]);
            m_Studio->SetColor(0, saved.Colors[0]);
        }
    }
    RegCloseKey(key);
}

void Shell::SaveSettings()
{
    HKEY key;
    WINDOWPLACEMENT placement = { sizeof(placement) };

    if (RegCreateKeyExW(HKEY_CURRENT_USER, SettingsKey, 0, NULL, 0, KEY_WRITE, NULL, &key, NULL) != ERROR_SUCCESS)
        return;
    RegSetValueExW(key, L"Tools", 0, REG_BINARY, (const BYTE *)&m_Studio->Options(), sizeof(Settings));
    if (GetWindowPlacement(m_Window, &placement))
        RegSetValueExW(key, L"Window", 0, REG_BINARY, (const BYTE *)&placement, sizeof(placement));
    RegCloseKey(key);
}

void Shell::OnSize()
{
    RECT client;
    void *bits = NULL;
    HBITMAP bitmap;

    GetClientRect(m_Window, &client);
    if (client.right < 1 || client.bottom < 1)
        return;
    if (client.right != m_Surface.Width || client.bottom != m_Surface.Height)
    {
        bitmap = MakeSection(m_Dc, client.right, client.bottom, &bits);
        if (!bitmap)
            return;
        if (m_Bitmap)
        {
            SelectObject(m_Dc, bitmap);
            DeleteObject(m_Bitmap);
        }
        else
            m_OldBitmap = (HBITMAP)SelectObject(m_Dc, bitmap);
        m_Bitmap = bitmap;
        m_Surface.Data = (Pixel *)bits;
        m_Surface.Width = client.right;
        m_Surface.Height = client.bottom;
    }
    FinishEdit(true);
    m_Studio->SetWindowState(GetForegroundWindow() == m_Window, IsZoomed(m_Window) != FALSE);
    m_Studio->Resize(client.right, client.bottom, m_Dpi / 96.0f);
    InvalidateRect(m_Window, NULL, FALSE);
}

void Shell::OnPaint()
{
    PAINTSTRUCT paint;
    HDC dc = BeginPaint(m_Window, &paint);
    Box area = MakeBox(paint.rcPaint.left, paint.rcPaint.top, paint.rcPaint.right, paint.rcPaint.bottom);

    if (m_Surface.Data && !area.Empty())
    {
        m_Studio->Paint(m_Surface, area);
        GdiFlush();
        BitBlt(dc, area.Left, area.Top, area.Width(), area.Height(), m_Dc, area.Left, area.Top, SRCCOPY);
    }
    EndPaint(m_Window, &paint);
}

LRESULT Shell::HitFrame(POINT screen)
{
    static const LRESULT Buttons[] = { HTMINBUTTON, HTMAXBUTTON, HTCLOSE };
    POINT at = screen;
    RECT client;
    int border = GetSystemMetricsForDpi(SM_CYSIZEFRAME, m_Dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, m_Dpi);
    Control control;

    ScreenToClient(m_Window, &at);
    GetClientRect(m_Window, &client);
    if (!IsZoomed(m_Window) && at.y >= 0 && at.y < Max(3, border / 2))
        return at.x < border * 2 ? HTTOPLEFT : at.x >= client.right - border * 2 ? HTTOPRIGHT : HTTOP;
    control = m_Studio->HitTest((float)at.x, (float)at.y);
    if (control.Id == Part::Caption)
        return Buttons[control.Index];
    if (control.Id == Part::None && at.y >= 0 && at.y < MulDiv(40, m_Dpi, 96))
        return at.x < MulDiv(36, m_Dpi, 96) ? HTSYSMENU : HTCAPTION;
    return HTCLIENT;
}

bool Shell::HandleCaption(UINT message, WPARAM wParam, LPARAM lParam)
{
    int button = wParam == HTMINBUTTON ? 0 : wParam == HTMAXBUTTON ? 1 : wParam == HTCLOSE ? 2 : -1;
    POINT at = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };

    ScreenToClient(m_Window, &at);
    switch (message)
    {
        case WM_NCMOUSEMOVE:
        {
            TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE | TME_NONCLIENT, m_Window, 0 };
            TrackMouseEvent(&track);
            m_Studio->PointerMove((float)at.x, (float)at.y, Modifiers(), 1);
            UpdateTip((float)at.x, (float)at.y);
            return button >= 0;
        }
        case WM_NCMOUSELEAVE:
            m_CaptionDown = -1;
            m_Studio->PointerLeave();
            return false;
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            m_CaptionDown = button;
            return button >= 0;
        case WM_NCLBUTTONUP:
            if (button >= 0 && button == m_CaptionDown)
            {
                m_CaptionDown = -1;
                SendMessageW(m_Window, WM_SYSCOMMAND, button == 0 ? SC_MINIMIZE : button == 2 ? SC_CLOSE :
                             IsZoomed(m_Window) ? SC_RESTORE : SC_MAXIMIZE, lParam);
                return true;
            }
            m_CaptionDown = -1;
            return button >= 0;
    }
    return false;
}

typedef BOOL (WINAPI *GetPointerTypeProc)(UINT32, POINTER_INPUT_TYPE *);
typedef BOOL (WINAPI *GetPointerPenInfoProc)(UINT32, POINTER_PEN_INFO *);

bool Shell::HandlePointer(UINT message, WPARAM wParam)
{
    static HMODULE user = GetModuleHandleW(L"user32.dll");
    static GetPointerTypeProc getType = (GetPointerTypeProc)GetProcAddress(user, "GetPointerType");
    static GetPointerPenInfoProc getPen = (GetPointerPenInfoProc)GetProcAddress(user, "GetPointerPenInfo");
    POINTER_INPUT_TYPE type;
    POINTER_PEN_INFO pen;
    POINT at;
    float pressure;

    if (!getType || !getPen || !getType(GET_POINTERID_WPARAM(wParam), &type) || type != PT_PEN ||
        !getPen(GET_POINTERID_WPARAM(wParam), &pen))
        return false;
    at = pen.pointerInfo.ptPixelLocation;
    ScreenToClient(m_Window, &at);
    if (message == WM_POINTERDOWN && m_Studio->HitTest((float)at.x, (float)at.y).Id != Part::Canvas)
        return false;
    if (message != WM_POINTERDOWN && !m_Studio->Tracking())
        return false;
    pressure = pen.penMask & PEN_MASK_PRESSURE ? pen.pressure / 1024.0f : 1;
    if (message == WM_POINTERDOWN)
        m_Studio->PointerDown((float)at.x, (float)at.y, pen.penFlags & PEN_FLAG_BARREL ? 1 : 0, Modifiers(), pressure);
    else if (message == WM_POINTERUPDATE)
        m_Studio->PointerMove((float)at.x, (float)at.y, Modifiers(), pressure);
    else
        m_Studio->PointerUp((float)at.x, (float)at.y, Modifiers());
    return true;
}

void Shell::UpdateTip(float x, float y)
{
    Control control = m_Studio->HitTest(x, y);
    TOOLINFOW tool;
    wchar_t text[MaxPathText];

    if (control.Id == m_TipControl.Id && control.Index == m_TipControl.Index)
        return;
    m_TipControl = control;
    ZeroMemory(&tool, sizeof(tool));
    tool.cbSize = sizeof(tool);
    tool.hwnd = m_Window;
    tool.uId = 1;
    tool.hinst = m_Instance;
    SendMessageW(m_Tips, TTM_POP, 0, 0);
    if (m_Studio->Tracking() || !m_Studio->Hint(control, text, ARRAYSIZE(text)))
        text[0] = 0;
    SetRect(&tool.rect, control.Area.Left, control.Area.Top, control.Area.Right, control.Area.Bottom);
    tool.lpszText = text;
    SendMessageW(m_Tips, TTM_NEWTOOLRECTW, 0, (LPARAM)&tool);
    SendMessageW(m_Tips, TTM_UPDATETIPTEXTW, 0, (LPARAM)&tool);
}

void Shell::RefreshCursor()
{
    POINT at;

    if (GetCursorPos(&at) && WindowFromPoint(at) == m_Window && HitFrame(at) == HTCLIENT)
        SendMessageW(m_Window, WM_SETCURSOR, (WPARAM)m_Window, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
}

void Shell::Scale(UINT dpi)
{
    m_Dpi = dpi;
    OnSize();
}

LRESULT Shell::Handle(UINT message, WPARAM wParam, LPARAM lParam)
{
    float x = (float)GET_X_LPARAM(lParam), y = (float)GET_Y_LPARAM(lParam);

    switch (message)
    {
        case WM_CREATE:
        {
            BOOL dark = TRUE;
            DWORD corner = 2;
            TOOLINFOW tool;
            m_Dpi = GetDpiForWindow(m_Window);
            DwmSetWindowAttribute(m_Window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
            DwmSetWindowAttribute(m_Window, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
            m_Tips = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0,
                                     0, 0, 0, m_Window, NULL, m_Instance, NULL);
            SetWindowTheme(m_Tips, L"DarkMode_Explorer", NULL);
            ZeroMemory(&tool, sizeof(tool));
            tool.cbSize = sizeof(tool);
            tool.uFlags = TTF_SUBCLASS;
            tool.hwnd = m_Window;
            tool.uId = 1;
            tool.hinst = m_Instance;
            tool.lpszText = (LPWSTR)L"";
            SendMessageW(m_Tips, TTM_ADDTOOLW, 0, (LPARAM)&tool);
            SendMessageW(m_Tips, TTM_SETMAXTIPWIDTH, 0, 600);
            DragAcceptFiles(m_Window, TRUE);
            SetTimer(m_Window, BlinkTimer, Clamp(GetCaretBlinkTime(), 200u, 2000u), NULL);
            SetWindowPos(m_Window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                         SWP_FRAMECHANGED);
            return 0;
        }

        case WM_NCCALCSIZE:
            if (wParam)
            {
                NCCALCSIZE_PARAMS *params = (NCCALCSIZE_PARAMS *)lParam;
                LONG top = params->rgrc[0].top;
                DefWindowProcW(m_Window, message, wParam, lParam);
                params->rgrc[0].top = top;
                if (IsZoomed(m_Window))
                    params->rgrc[0].top += GetSystemMetricsForDpi(SM_CYSIZEFRAME, m_Dpi) +
                                           GetSystemMetricsForDpi(SM_CXPADDEDBORDER, m_Dpi);
                return 0;
            }
            break;

        case WM_NCHITTEST:
        {
            LRESULT hit = DefWindowProcW(m_Window, message, wParam, lParam);
            POINT at = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            return hit == HTCLIENT || hit == HTCAPTION || hit == HTSYSMENU || hit == HTMINBUTTON ||
                   hit == HTMAXBUTTON || hit == HTCLOSE || hit == HTTOP ? HitFrame(at) : hit;
        }

        case WM_NCMOUSEMOVE:
        case WM_NCMOUSELEAVE:
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
        case WM_NCLBUTTONUP:
            if (HandleCaption(message, wParam, lParam))
                return 0;
            break;

        case WM_GETMINMAXINFO:
        {
            MINMAXINFO *info = (MINMAXINFO *)lParam;
            info->ptMinTrackSize.x = MulDiv(MinWidth, m_Dpi, 96);
            info->ptMinTrackSize.y = MulDiv(MinHeight, m_Dpi, 96);
            return 0;
        }

        case WM_DPICHANGED:
        {
            const RECT *rect = (const RECT *)lParam;
            m_Dpi = HIWORD(wParam);
            SetWindowPos(m_Window, NULL, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            Scale(HIWORD(wParam));
            return 0;
        }

        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED)
                OnSize();
            return 0;

        case WM_ACTIVATE:
            m_Studio->SetWindowState(LOWORD(wParam) != WA_INACTIVE, IsZoomed(m_Window) != FALSE);
            break;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT:
            OnPaint();
            return 0;

        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT && (HWND)wParam == m_Window)
            {
                static const LPCWSTR Cursors[] = { IDC_ARROW, IDC_HAND, IDC_CROSS, IDC_SIZEALL, IDC_IBEAM, NULL,
                                                   IDC_SIZEALL };
                POINT at;
                GetCursorPos(&at);
                ScreenToClient(m_Window, &at);
                LPCWSTR name = Cursors[(int)m_Studio->CursorAt((float)at.x, (float)at.y)];
                SetCursor(name ? LoadCursorW(NULL, name) : NULL);
                return TRUE;
            }
            break;

        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
            if (m_Edit)
                FinishEdit(true);
            SetFocus(m_Window);
            m_Studio->PointerDown(x, y, message == WM_LBUTTONDOWN ? 0 : message == WM_RBUTTONDOWN ? 1 : 2,
                                  Modifiers(), 1);
            if (m_Studio->Tracking())
                SetCapture(m_Window);
            UpdateTip(-1, -1);
            return 0;

        case WM_LBUTTONDBLCLK:
            m_Studio->PointerDown(x, y, 0, Modifiers(), 1);
            m_Studio->DoubleClick(x, y);
            if (m_Studio->Tracking())
                SetCapture(m_Window);
            return 0;

        case WM_MOUSEMOVE:
            if (!m_TrackingMouse)
            {
                TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, m_Window, 0 };
                m_TrackingMouse = TrackMouseEvent(&track) != FALSE;
            }
            m_Studio->PointerMove(x, y, Modifiers(), 1);
            UpdateTip(x, y);
            return 0;

        case WM_MOUSELEAVE:
            m_TrackingMouse = false;
            m_Studio->PointerLeave();
            return 0;

        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
        {
            if (GetCapture() == m_Window)
            {
                m_Releasing = true;
                ReleaseCapture();
                m_Releasing = false;
            }
            m_Studio->PointerUp(x, y, Modifiers());
            return 0;
        }

        case WM_CAPTURECHANGED:
            if (!m_Releasing)
                m_Studio->PointerCancel();
            return 0;

        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
            if (HandlePointer(message, wParam))
                return 0;
            break;

        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
        {
            POINT at = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(m_Window, &at);
            m_Studio->Wheel((float)at.x, (float)at.y, GET_WHEEL_DELTA_WPARAM(wParam) / (float)WHEEL_DELTA, Modifiers(),
                            message == WM_MOUSEHWHEEL);
            return 0;
        }

        case WM_KEYDOWN:
            if (m_Studio->Key((int)wParam, Modifiers()))
                RefreshCursor();
            else if (wParam == VK_DELETE || (wParam == VK_BACK && !m_Studio->Typing()))
                m_Studio->Command(CMD_CLEAR);
            return 0;

        case WM_KEYUP:
            m_Studio->KeyReleased((int)wParam);
            RefreshCursor();
            return 0;

        case WM_CHAR:
            m_Studio->Char((wchar_t)wParam);
            return 0;

        case WM_SYSCHAR:
            for (int i = 0; i < 6; i++)
            {
                wchar_t name[64];
                Text(IDS_MENU_FILE + i, name, ARRAYSIZE(name));
                if (CharUpperW((LPWSTR)(ULONG_PTR)LOWORD(wParam)) == CharUpperW((LPWSTR)(ULONG_PTR)LOWORD(name[0])))
                {
                    m_Studio->OpenMenu(i);
                    return 0;
                }
            }
            break;

        case WM_MENUSELECT:
            if (m_MenuOpen && lParam)
            {
                m_MenuNested = (HMENU)lParam != m_MenuOpen;
                m_MenuOnPopup = (HIWORD(wParam) & MF_POPUP) != 0;
            }
            return 0;

        case WM_SYSCOMMAND:
            if ((wParam & 0xFFF0) == SC_KEYMENU && lParam == 0)
            {
                m_Studio->OpenMenu(0);
                return 0;
            }
            break;

        case WM_TIMER:
            if (wParam == BlinkTimer)
                m_Studio->Blink();
            else if (wParam == RecoveryTimer)
                m_Recovery.Save(m_Studio, GetTickCount());
            return 0;

        case WM_CTLCOLOREDIT:
        {
            static HBRUSH brush = CreateSolidBrush(RGB(0x1D, 0x1C, 0x1B));
            SetTextColor((HDC)wParam, RGB(0xEC, 0xEA, 0xE6));
            SetBkColor((HDC)wParam, RGB(0x1D, 0x1C, 0x1B));
            return (LRESULT)brush;
        }

        case WM_COMMAND:
            if (!lParam)
                Run((int)LOWORD(wParam));
            return 0;

        case WM_DROPFILES:
        {
            HDROP drop = (HDROP)wParam;
            UINT count = IsWindowEnabled(m_Window) ? DragQueryFileW(drop, 0xFFFFFFFF, NULL, 0) : 0;
            for (UINT i = 0; i < count; i++)
            {
                wchar_t path[MaxPathText];
                if (DragQueryFileW(drop, i, path, ARRAYSIZE(path)))
                    Open(path);
            }
            DragFinish(drop);
            return 0;
        }

        case WM_QUERYENDSESSION:
            return IsWindowEnabled(m_Window) && CloseAll();

        case WM_CLOSE:
            if (!IsWindowEnabled(m_Window))
            {
                SetForegroundWindow(GetLastActivePopup(m_Window));
                return 0;
            }
            SaveSettings();
            if (CloseAll())
                DestroyWindow(m_Window);
            return 0;

        case WM_DESTROY:
            KillTimer(m_Window, BlinkTimer);
            KillTimer(m_Window, RecoveryTimer);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(m_Window, message, wParam, lParam);
}

LRESULT CALLBACK Shell::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    Shell *self = (Shell *)GetWindowLongPtrW(window, GWLP_USERDATA);

    if (message == WM_NCCREATE)
    {
        self = (Shell *)((CREATESTRUCTW *)lParam)->lpCreateParams;
        self->m_Window = window;
        self->m_Dpi = GetDpiForWindow(window);
        SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)self);
    }
    if (!self)
        return DefWindowProcW(window, message, wParam, lParam);
    if (message == WM_NCDESTROY)
    {
        LRESULT result = DefWindowProcW(window, message, wParam, lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        self->m_Window = NULL;
        return result;
    }
    return self->Handle(message, wParam, lParam);
}

int Shell::Run(int argc, wchar_t **argv, int show)
{
    typedef int (WINAPI *PreferredAppModeProc)(int);
    PreferredAppModeProc setMode = (PreferredAppModeProc)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"),
                                                                       MAKEINTRESOURCEA(135));
    WNDCLASSEXW window;
    WINDOWPLACEMENT placement;
    DWORD size = sizeof(placement);
    MSG message;
    UINT dpi = GetDpiForSystem();
    bool print = false;
    int first = 1;

    if (setMode)
        setMode(2);
    LoadSettings();
    ZeroMemory(&window, sizeof(window));
    window.cbSize = sizeof(window);
    window.style = CS_DBLCLKS;
    window.lpfnWndProc = WindowProc;
    window.hInstance = m_Instance;
    window.hIcon = LoadIconW(m_Instance, MAKEINTRESOURCEW(IDI_PAINT));
    window.hIconSm = (HICON)LoadImageW(m_Instance, MAKEINTRESOURCEW(IDI_PAINT), IMAGE_ICON,
                                       GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    window.lpszClassName = ClassName;
    if (!RegisterClassExW(&window))
        return 1;
    m_Keys = LoadAcceleratorsW(m_Instance, MAKEINTRESOURCEW(IDA_KEYS));
    if (!CreateWindowExW(0, ClassName, L"", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                         MulDiv(1280, dpi, 96), MulDiv(800, dpi, 96), NULL, NULL, m_Instance, this))
        return 1;

    if (argc > 1 && (!lstrcmpiW(argv[1], L"/p") || !lstrcmpiW(argv[1], L"/pt")))
    {
        print = true;
        first = 2;
    }
    for (int i = first; i < argc; i++)
    {
        if (print && i > first)
            break;
        Open(argv[i]);
    }
    if (print)
    {
        if (argc > 3)
            Print(argv[3], argc > 4 ? argv[4] : NULL, false);
        else
            Print(NULL, NULL, false);
        DestroyWindow(m_Window);
        return 0;
    }
    Recover();
    if (!m_Studio->TabCount())
        NewPicture();

    if (RegGetValueW(HKEY_CURRENT_USER, SettingsKey, L"Window", RRF_RT_REG_BINARY, NULL, &placement, &size) ==
        ERROR_SUCCESS && size == sizeof(placement) && placement.length == sizeof(placement) &&
        MonitorFromRect(&placement.rcNormalPosition, MONITOR_DEFAULTTONULL))
    {
        if (show != SW_SHOWNORMAL && show != SW_SHOWDEFAULT)
            placement.showCmd = (UINT)show;
        else if (placement.showCmd == SW_SHOWMINIMIZED)
            placement.showCmd = SW_SHOWNORMAL;
        SetWindowPlacement(m_Window, &placement);
    }
    else
        ShowWindow(m_Window, show);
    UpdateWindow(m_Window);
    TitleChanged();
    while (GetMessageW(&message, NULL, 0, 0) > 0)
    {
        if (message.hwnd == m_Window && TranslateAcceleratorW(m_Window, m_Keys, &message))
            continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return (int)message.wParam;
}

}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int show)
{
    INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_STANDARD_CLASSES | ICC_BAR_CLASSES };
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    int argc = 0, result = 1;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    if (!argv || FAILED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)))
        return 1;
    InitCommonControlsEx(&controls);
    if (Gdiplus::GdiplusStartup(&token, &input, NULL) == Gdiplus::Ok)
    {
        {
            Paint::Shell shell(instance);
            result = shell.Run(argc, argv, show);
        }
        Gdiplus::GdiplusShutdown(token);
    }
    LocalFree(argv);
    CoUninitialize();
    return result;
}
