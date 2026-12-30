/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Commands, one running copy and the way from a click to a file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "app.h"
#include "command.h"
#include "studio.h"

#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <strsafe.h>

namespace Capture
{

App *Program;
static const wchar_t HostClass[] = L"LiberNTCaptureHost";

App::App() : Host(NULL), m_Flyout(NULL), m_Chip(NULL), m_Ring(NULL), m_Pen(NULL), m_Picker(NULL), m_Countdown(NULL),
    m_Studio(NULL), m_Video(false), m_ForStudio(false)
{
    ZeroMemory(&m_Target, sizeof(m_Target));
}

App::~App()
{
    for (size_t i = 0; i < m_Dead.size(); i++)
        delete m_Dead[i];
}

bool App::Busy() const
{
    return m_Picker || m_Countdown || Recorder.Now() != State::Idle;
}

void App::Closed(Window *window)
{
    for (size_t i = 0; i < m_Dead.size(); i++)
    {
        if (m_Dead[i] == window)
            return;
    }
    if (window == m_Flyout)
        m_Flyout = NULL;
    else if (window == m_Chip)
        m_Chip = NULL;
    else if (window == m_Ring)
        m_Ring = NULL;
    else if (window == m_Pen)
        m_Pen = NULL;
    else if (window == m_Picker)
        m_Picker = NULL;
    else if (window == m_Countdown)
        m_Countdown = NULL;
    else if (window == m_Studio)
        m_Studio = NULL;
    for (size_t i = 0; i < m_Viewers.size(); i++)
    {
        if (m_Viewers[i] == window)
        {
            m_Viewers.erase(m_Viewers.begin() + (ptrdiff_t)i);
            break;
        }
    }
    m_Dead.push_back(window);
    ShowWindow(window->Handle(), SW_HIDE);
    PostMessageW(Host, WM_APP, 0, 0);
}

void App::Begin(bool video, const Target *target, bool studio)
{
    if (Busy())
        return;
    m_Video = video;
    m_ForStudio = studio;
    if (m_Flyout)
        Closed(m_Flyout);
    if (studio && m_Studio)
        ShowWindow(m_Studio->Handle(), SW_HIDE);
    if (target)
    {
        Picked(*target, NULL);
        return;
    }
    if (Options.From == Source::Screen)
    {
        Target screen = { Source::Screen, ScreenArea(), NULL };
        Picked(screen, NULL);
        return;
    }
    m_Picker = new Picker;
    if (!m_Picker->Open(Options.From, video))
        Closed(m_Picker);
}

void App::Picked(const Target &target, const Bitmap *frozen)
{
    m_Target = target;
    if (target.From == Source::Region)
    {
        Options.Region = target.Area;
        Options.Save();
    }
    if (m_Picker)
        Closed(m_Picker);
    if (!Options.Delay)
    {
        if (!m_Video && target.From != Source::Window)
            Shoot(frozen);
        else
            Go();
        return;
    }
    m_Countdown = new Countdown;
    if (!m_Countdown->Open(target.Area, (int)Options.Delay))
    {
        Closed(m_Countdown);
        Go();
    }
}

void App::Cancelled()
{
    if (m_Picker)
        Closed(m_Picker);
    if (m_Countdown)
        Closed(m_Countdown);
    if (m_ForStudio && m_Studio)
        ShowWindow(m_Studio->Handle(), SW_SHOW);
}

void App::Go()
{
    if (m_Countdown)
        Closed(m_Countdown);
    if (!m_Video)
    {
        Shoot(NULL);
        return;
    }
    if (!Recorder.Start(m_Target, Options, Host, WM_RECORDED))
    {
        MessageBoxW(NULL, Str(IDS_NO_START), Str(IDS_APP), MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
        Cancelled();
        return;
    }
    m_Chip = new Chip;
    if (!m_Chip->Open())
        Closed(m_Chip);
    if (m_Target.From != Source::Screen)
    {
        m_Ring = new Ring;
        if (!m_Ring->Open(m_Target))
            Closed(m_Ring);
    }
}

void App::Shoot(const Bitmap *frozen)
{
    wchar_t path[MAX_PATH];
    Bitmap picture;
    RECT screen = ScreenArea(), area = m_Target.Area;
    bool good;

    if (!frozen)
        good = Capture::Shoot(m_Target, picture);
    else if ((good = picture.Resize(area.right - area.left, area.bottom - area.top) && picture.Data))
    {
        for (int y = 0; y < picture.Height; y++)
            CopyMemory(picture.Row(y), frozen->Row(y + area.top - screen.top) + area.left - screen.left,
                       (size_t)picture.Width * sizeof(Pixel));
    }
    if (good)
    {
        for (size_t i = 0; i < (size_t)picture.Width * (size_t)picture.Height; i++)
            picture.Data[i] |= 0xFF000000u;
        good = Options.NewPath(Str(IDS_PICTURE), L"png", path) && SavePicture(path, picture);
    }
    if (!good)
    {
        MessageBoxW(NULL, Str(IDS_NO_START), Str(IDS_APP), MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
        Cancelled();
        return;
    }
    CopyPicture(Host, picture);
    OpenFilm(path, m_ForStudio);
}

void App::StopRecording()
{
    Recorder.Stop();
}

void App::TogglePen()
{
    if (m_Pen)
    {
        Closed(m_Pen);
        return;
    }
    if (Recorder.Now() == State::Idle)
        return;
    m_Pen = new Pen;
    if (!m_Pen->Open(m_Target.From == Source::Window ? FrameOf(m_Target.Window) : m_Target.Area))
        Closed(m_Pen);
    else if (m_Chip)
        SetWindowPos(m_Chip->Handle(), HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void App::Recorded()
{
    Recorder.Wait();
    if (m_Pen)
        Closed(m_Pen);
    if (m_Ring)
        Closed(m_Ring);
    if (m_Chip)
        Closed(m_Chip);
    if (FAILED(Recorder.Result()))
    {
        wchar_t text[256];
        StringCchPrintfW(text, ARRAYSIZE(text), Str(IDS_RECORD_FAILED), Recorder.Result());
        MessageBoxW(NULL, text, Str(IDS_APP), MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
        Cancelled();
        return;
    }
    OpenFilm(Recorder.Path(), m_ForStudio);
}

void App::OpenFilm(const wchar_t *path, bool studio)
{
    wchar_t held[MAX_PATH];

    StringCchCopyW(held, ARRAYSIZE(held), path);
    if (m_Flyout)
        Closed(m_Flyout);
    if (studio)
    {
        for (size_t i = m_Viewers.size(); i-- > 0;)
            Closed(m_Viewers[i]);
        SendMessageW(Host, WM_APP, 0, 0);
        OpenStudio();
        if (m_Studio && !m_Studio->OpenFile(held))
            MessageBoxW(m_Studio->Handle(), Str(IDS_NO_OPEN), Str(IDS_APP), MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
        return;
    }
    Viewer *viewer = new Viewer;
    m_Viewers.push_back(viewer);
    if (!viewer->Open(held))
    {
        Closed(viewer);
        MessageBoxW(NULL, Str(IDS_NO_OPEN), Str(IDS_APP), MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
    }
}

void App::OpenStudio()
{
    if (!m_Studio)
    {
        m_Studio = new Studio;
        if (!m_Studio->Open())
        {
            Closed(m_Studio);
            return;
        }
    }
    ShowWindow(m_Studio->Handle(), IsIconic(m_Studio->Handle()) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(m_Studio->Handle());
}

void App::OpenFolder()
{
    SHCreateDirectoryExW(NULL, Options.Folder, NULL);
    ShellExecuteW(NULL, L"open", Options.Folder, NULL, NULL, SW_SHOWNORMAL);
}

void App::Command(const wchar_t *command)
{
    if (!lstrcmpiW(command, L"/record"))
    {
        if (Recorder.Now() != State::Idle)
            StopRecording();
        else
            Begin(true, NULL, false);
    }
    else if (!lstrcmpiW(command, L"/stop"))
        StopRecording();
    else if (!lstrcmpiW(command, L"/region"))
    {
        Source from = Options.From;
        Options.From = Source::Region;
        Begin(false, NULL, false);
        Options.From = from;
    }
    else if (!lstrcmpiW(command, L"/photo"))
        Begin(false, NULL, false);
    else if (!lstrcmpiW(command, L"/pause"))
        Recorder.Pause(Recorder.Now() == State::Running);
    else if (!lstrcmpiW(command, L"/pen"))
        TogglePen();
    else if (!lstrcmpiW(command, L"/flyout"))
    {
        if (m_Flyout)
            Closed(m_Flyout);
        else
        {
            m_Flyout = new Flyout;
            if (!m_Flyout->Open())
                Closed(m_Flyout);
        }
    }
    else if (command[0] && command[0] != L'/')
        OpenFilm(command, false);
    else
        OpenStudio();
}

void App::Menu(HWND window, const Box &place, bool quality)
{
    static const DWORD rates[] = { 15, 30, 60 }, qualities[] = { 10, 40, 66, 100 }, delays[] = { 0, 3, 5, 10 };
    HMENU menu = CreatePopupMenu(), delay;
    RECT at = { place.Left, place.Top, place.Right, place.Bottom };
    wchar_t text[64];
    int chosen;

    MapWindowPoints(window, NULL, (POINT *)&at, 2);
    if (quality)
    {
        for (int i = 0; i < 4; i++)
            AppendMenuW(menu, Options.Quality == qualities[i] ? MF_CHECKED : 0, (UINT_PTR)(110 + i), Str(IDS_LOW + i));
        AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
        for (int i = 0; i < 3; i++)
        {
            StringCchPrintfW(text, ARRAYSIZE(text), Str(IDS_PER_SECOND), (int)rates[i]);
            AppendMenuW(menu, Options.Rate == rates[i] ? MF_CHECKED : 0, (UINT_PTR)(100 + i), text);
        }
    }
    else
    {
        delay = CreatePopupMenu();
        for (int i = 0; i < 4; i++)
        {
            StringCchPrintfW(text, ARRAYSIZE(text), Str(IDS_SECONDS), delays[i]);
            AppendMenuW(delay, Options.Delay == delays[i] ? MF_CHECKED : 0, (UINT_PTR)(120 + i), i ? text : Str(IDS_AT_ONCE));
        }
        AppendMenuW(menu, MF_POPUP, (UINT_PTR)delay, Str(IDS_START_AFTER));
        AppendMenuW(menu, Options.Keys ? MF_CHECKED : 0, 2, Str(IDS_KEYS));
        AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
        AppendMenuW(menu, 0, 3, Str(IDS_SAVE_TO));
        if (!m_Studio)
            AppendMenuW(menu, 0, 4, Str(IDS_OPEN_STUDIO));
    }
    chosen = (int)TrackPopupMenu(menu, TPM_RETURNCMD | (quality ? 0 : TPM_RIGHTALIGN), quality ? at.left : at.right, at.bottom, 0,
                                 window, NULL);
    DestroyMenu(menu);
    if (chosen >= 100 && chosen < 103)
        Options.Rate = rates[chosen - 100];
    else if (chosen >= 110 && chosen < 114)
        Options.Quality = qualities[chosen - 110];
    else if (chosen >= 120 && chosen < 124)
        Options.Delay = delays[chosen - 120];
    else if (chosen == 2)
        Options.Keys = !Options.Keys;
    else if (chosen == 3)
    {
        BROWSEINFOW info;
        PIDLIST_ABSOLUTE list;
        wchar_t folder[MAX_PATH];
        ZeroMemory(&info, sizeof(info));
        info.hwndOwner = window;
        info.lpszTitle = Str(IDS_SAVE_TO_TITLE);
        info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        list = SHBrowseForFolderW(&info);
        if (list && SHGetPathFromIDListW(list, folder))
            StringCchCopyW(Options.Folder, ARRAYSIZE(Options.Folder), folder);
        CoTaskMemFree(list);
    }
    else if (chosen == 4)
        PostMessageW(Host, WM_APP + 20, 0, 0);
    if (chosen)
        Options.Save();
}

LRESULT CALLBACK App::Proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
        case WM_APP:
            if (Window::Working)
                return 0;
            while (!Program->m_Dead.empty())
            {
                Window *dead = Program->m_Dead.back();
                Program->m_Dead.pop_back();
                delete dead;
            }
            if (!Program->m_Flyout && !Program->m_Studio && Program->m_Viewers.empty() && !Program->Busy())
                PostQuitMessage(0);
            return 0;

        case WM_APP + 20:
            if (Program->m_Flyout)
                Program->Closed(Program->m_Flyout);
            Program->OpenStudio();
            return 0;

        case WM_RECORDED:
            Program->Recorded();
            return 0;

        case WM_COPYDATA:
        {
            const COPYDATASTRUCT *data = (const COPYDATASTRUCT *)lParam;
            const wchar_t *text = (const wchar_t *)data->lpData;
            if (data->dwData == 1 && data->cbData >= sizeof(wchar_t) && !(data->cbData & 1) &&
                !text[data->cbData / sizeof(wchar_t) - 1])
                Program->Command(text);
            return TRUE;
        }

        case WM_QUERYENDSESSION:
            Program->Recorder.Stop();
            Program->Recorder.Wait();
            return TRUE;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

int App::Run(const wchar_t *command)
{
    WNDCLASSW info;
    HWND other = FindWindowW(HostClass, NULL);
    MSG message;

    if (other)
    {
        COPYDATASTRUCT data = { 1, (DWORD)((wcslen(command) + 1) * sizeof(wchar_t)), (void *)command };
        DWORD process;
        GetWindowThreadProcessId(other, &process);
        AllowSetForegroundWindow(process);
        SendMessageW(other, WM_COPYDATA, 0, (LPARAM)&data);
        return 0;
    }
    if (!lstrcmpiW(command, L"/stop"))
        return 1;
    ZeroMemory(&info, sizeof(info));
    info.lpfnWndProc = Proc;
    info.hInstance = GetModuleHandleW(NULL);
    info.lpszClassName = HostClass;
    RegisterClassW(&info);
    Host = CreateWindowExW(WS_EX_TOOLWINDOW, HostClass, Str(IDS_APP), WS_POPUP, 0, 0, 0, 0, NULL, NULL, info.hInstance, NULL);
    if (!Host)
        return 1;
    Window::Reaper = Host;
    Command(command);
    while (GetMessageW(&message, NULL, 0, 0) > 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}

}

typedef int (WINAPI *PreferredMode)(int);

#if DBG
extern "C" int SelfTest();
#endif

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int)
{
    INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_STANDARD_CLASSES };
    HMODULE theme = LoadLibraryW(L"uxtheme.dll");
    PreferredMode prefer = theme ? (PreferredMode)(void *)GetProcAddress(theme, MAKEINTRESOURCEA(135)) : NULL;
    int count, result;
    wchar_t **words = CommandLineToArgvW(GetCommandLineW(), &count);

#if DBG
    int failed = SelfTest();
    if (failed >= 0)
        return failed;
#endif
    if (prefer)
        prefer(2);
    InitCommonControlsEx(&controls);
    OleInitialize(NULL);
    MFStartup(MF_VERSION, MFSTARTUP_FULL);
    Capture::LoadTheme();
    Capture::Options.Load();
    result = Capture::CarryOut(count, words);
    if (result < 0)
    {
        Capture::App app;
        Capture::Program = &app;
        result = app.Run(words && count > 1 ? words[1] : L"");
    }
    LocalFree(words);
    MFShutdown();
    OleUninitialize();
    return result;
}
