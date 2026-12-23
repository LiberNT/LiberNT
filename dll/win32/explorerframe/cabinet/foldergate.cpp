/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window that reaches a slow folder for the Open and Save dialogs
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "cabinet.h"
#include <libernt/foldergate.h>

#define NDEBUG
#include <debug.h>

#define GATE_CLASS L"LntFolderGate"
#define IDT_GATE 1
#define GATE_QUIET_MS 500

class CFolderGate
{
public:
    static HWND Create(HWND parent, PLNT_FOLDER_REACHED reached, PVOID context);

private:
    CFolderGate(PLNT_FOLDER_REACHED reached, PVOID context);
    ~CFolderGate();
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    void MakeFonts();
    BOOL Reach(PCIDLIST_ABSOLUTE pidl, PCWSTR path);
    BOOL Leave();
    void Retry();
    void Update();
    void OnOpened(ULONG ticket, CFolderOpen *open);

    HWND m_hwnd;
    CFolderPage m_Page;
    HFONT m_TitleFont;
    FOLDER_WAIT m_Wait;
    CFolderOpen *m_Opening;
    PIDLIST_ABSOLUTE m_Pidl;
    PWSTR m_Path;
    const PLNT_FOLDER_REACHED m_Reached;
    const PVOID m_Context;
};

CFolderGate::CFolderGate(PLNT_FOLDER_REACHED reached, PVOID context) :
    m_hwnd(NULL), m_TitleFont(NULL), m_Wait(), m_Opening(NULL), m_Pidl(NULL), m_Path(NULL), m_Reached(reached), m_Context(context)
{
}

CFolderGate::~CFolderGate()
{
    ASSERT(!m_Opening);
    if (m_TitleFont)
        DeleteObject(m_TitleFont);
}

HWND
CFolderGate::Create(HWND parent, PLNT_FOLDER_REACHED reached, PVOID context)
{
    WNDCLASSEXW wc = { sizeof(wc) };
    CFolderGate *gate = new CFolderGate(reached, context);
    HWND hwnd;

    if (!gate)
        return NULL;
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = CabinetModule();
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = GATE_CLASS;
    RegisterClassExW(&wc);
    hwnd = CreateWindowExW(WS_EX_CONTROLPARENT, GATE_CLASS, NULL, WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 0, 0,
                           parent, NULL, CabinetModule(), gate);
    if (!hwnd)
        return NULL;
    if (!gate->m_Page.Create(hwnd))
    {
        DestroyWindow(hwnd);
        return NULL;
    }
    gate->MakeFonts();
    return hwnd;
}

void
CFolderGate::MakeFonts()
{
    HFONT text = (HFONT)SendMessageW(GetParent(m_hwnd), WM_GETFONT, 0, 0);
    LOGFONTW font;

    if (!text)
        text = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    if (GetObjectW(text, sizeof(font), &font))
    {
        font.lfHeight = MulDiv(font.lfHeight, 4, 3);
        m_TitleFont = CreateFontIndirectW(&font);
    }
    m_Page.SetFonts(m_TitleFont ? m_TitleFont : text, text);
}

void
CFolderGate::Update()
{
    WCHAR name[MAX_PATH] = L"";
    PWSTR text = NULL;

    if (m_Wait.State == FolderWaitIdle || m_Wait.State == FolderWaitQuiet)
    {
        m_Page.Hide();
        ShowWindow(m_hwnd, SW_HIDE);
        return;
    }
    if (m_Path)
        StringCchCopyW(name, _countof(name), m_Path);
    else if (SUCCEEDED(SHGetNameFromIDList(m_Pidl, SIGDN_DESKTOPABSOLUTEEDITING, &text)))
        StringCchCopyW(name, _countof(name), text);
    CoTaskMemFree(text);
    if (m_Wait.State == FolderWaitSpinner && PathIsUNCW(name))
        name[2 + wcscspn(name + 2, L"\\")] = UNICODE_NULL;
    m_Page.Show(m_Wait.State, name, m_Wait.Error);
    SetWindowPos(m_hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

BOOL
CFolderGate::Leave()
{
    BOOL busy = m_Wait.State != FolderWaitIdle;

    FolderWaitLeave(&m_Wait);
    if (m_Opening)
    {
        m_Opening->Cancel();
        m_Opening->Release();
        m_Opening = NULL;
    }
    KillTimer(m_hwnd, IDT_GATE);
    ILFree(m_Pidl);
    m_Pidl = NULL;
    CoTaskMemFree(m_Path);
    m_Path = NULL;
    Update();
    return busy;
}

BOOL
CFolderGate::Reach(PCIDLIST_ABSOLUTE pidl, PCWSTR path)
{
    PIDLIST_ABSOLUTE folder = pidl ? ILClone(pidl) : NULL;
    PWSTR text = NULL;
    ULONG ticket;

    if (!pidl && path)
        SHStrDupW(path, &text);
    Leave();
    if (!folder && !text)
        return FALSE;
    m_Pidl = folder;
    m_Path = text;
    ticket = FolderWaitBegin(&m_Wait);
    m_Opening = CFolderOpen::Start(m_hwnd, ticket, m_Pidl, m_Path);
    if (m_Opening)
        SetTimer(m_hwnd, IDT_GATE, GATE_QUIET_MS, NULL);
    else
        FolderWaitAnswer(&m_Wait, ticket, ERROR_NOT_ENOUGH_MEMORY);
    Update();
    return TRUE;
}

void
CFolderGate::Retry()
{
    PIDLIST_ABSOLUTE pidl = m_Pidl ? ILClone(m_Pidl) : NULL;
    PWSTR path = NULL;

    if (m_Path)
        SHStrDupW(m_Path, &path);
    Reach(pidl, path);
    ILFree(pidl);
    CoTaskMemFree(path);
}

void
CFolderGate::OnOpened(ULONG ticket, CFolderOpen *open)
{
    PIDLIST_ABSOLUTE pidl;

    switch (FolderWaitAnswer(&m_Wait, ticket, open->Error()))
    {
        case FolderWaitIgnore:
            return;
        case FolderWaitShowError:
            m_Opening->Release();
            m_Opening = NULL;
            KillTimer(m_hwnd, IDT_GATE);
            Update();
            return;
        case FolderWaitBrowse:
            break;
    }
    pidl = ILClone(open->Location());
    Leave();
    if (pidl)
        m_Reached(m_Context, pidl);
    ILFree(pidl);
}

LRESULT CALLBACK
CFolderGate::WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    CFolderGate *self = (CFolderGate *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    if (msg == WM_NCCREATE)
    {
        self = (CFolderGate *)((CREATESTRUCTW *)lParam)->lpCreateParams;
        self->m_hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
    }
    if (msg == WM_NCDESTROY && self)
    {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        delete self;
        self = NULL;
    }
    return self ? self->HandleMessage(msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT
CFolderGate::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam)
{
    RECT client;
    MSG late;

    switch (msg)
    {
        case LNT_GATE_REACH:
            return Reach((PCIDLIST_ABSOLUTE)wParam, (PCWSTR)lParam);
        case LNT_GATE_LEAVE:
            return Leave();
        case LNT_GATE_BUSY:
            return m_Wait.State != FolderWaitIdle;
        case WM_CABINET_OPENED:
        {
            CFolderOpen *open = (CFolderOpen *)lParam;

            OnOpened((ULONG)wParam, open);
            open->Release();
            return 0;
        }
        case WM_CABINET_OPENOWNER:
            return FolderWaitCurrent(&m_Wait, (ULONG)wParam) ? (LRESULT)GetAncestor(m_hwnd, GA_ROOT) : 0;
        case WM_TIMER:
            KillTimer(m_hwnd, IDT_GATE);
            if (FolderWaitDelayPassed(&m_Wait, m_Wait.Ticket))
                Update();
            return 0;
        case WM_SIZE:
            GetClientRect(m_hwnd, &client);
            if (m_Page.Window())
                m_Page.Place(client);
            return 0;
        case WM_COMMAND:
            if (LOWORD(wParam) == IDC_CABINET_RETRY)
                Retry();
            return 0;
        case WM_DESTROY:
            Leave();
            while (PeekMessageW(&late, m_hwnd, WM_CABINET_OPENED, WM_CABINET_OPENED, PM_REMOVE))
                ((CFolderOpen *)late.lParam)->Release();
            return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wParam, lParam);
}

EXTERN_C HWND WINAPI
LntCreateFolderGate(HWND Parent, PLNT_FOLDER_REACHED Reached, PVOID Context)
{
    return CFolderGate::Create(Parent, Reached, Context);
}
