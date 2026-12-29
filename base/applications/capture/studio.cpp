/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The large window: picking a source and editing on a timeline
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "studio.h"

#include <commdlg.h>
#include <math.h>
#include <shellapi.h>
#include <strsafe.h>
#include <windowsx.h>

namespace Capture
{

static const Pixel Purple = 0xFF4C3A6Eu, Brown = 0xFF5C431Eu, Green = 0xFF8AD69Au;

Lens::Lens() : m_Notify(NULL), m_Message(0), m_Thread(NULL), m_Wake(CreateEventW(NULL, FALSE, FALSE, NULL)), m_Quit(0),
    m_Chosen(-1), m_Width(0), m_Height(0), m_Generation(0)
{
    InitializeCriticalSection(&m_Lock);
}

Lens::~Lens()
{
    Stop();
    CloseHandle(m_Wake);
    DeleteCriticalSection(&m_Lock);
}

void Lens::Start(HWND notify, UINT message)
{
    if (m_Thread)
        return;
    m_Notify = notify;
    m_Message = message;
    m_Quit = 0;
    m_Thread = CreateThread(NULL, 0, Thread, this, 0, NULL);
}

void Lens::Stop()
{
    if (m_Thread)
    {
        InterlockedExchange(&m_Quit, 1);
        SetEvent(m_Wake);
        WaitForSingleObject(m_Thread, INFINITE);
        CloseHandle(m_Thread);
        m_Thread = NULL;
    }
    for (size_t i = 0; i < m_Pictures.size(); i++)
        delete m_Pictures[i];
    m_Pictures.clear();
    m_Targets.clear();
    m_Preview.Resize(0, 0);
    m_Chosen = -1;
}

static bool Same(const Target &a, const Target &b)
{
    return a.From == b.From && a.Window == b.Window && EqualRect(&a.Area, &b.Area);
}

void Lens::Set(const std::vector<SourceTile> &tiles, int chosen, int width, int height)
{
    std::vector<Bitmap *> pictures;
    bool changed;

    EnterCriticalSection(&m_Lock);
    changed = tiles.size() != m_Targets.size() || chosen != m_Chosen;
    for (size_t i = 0; i < tiles.size() && !changed; i++)
        changed = !Same(tiles[i].What, m_Targets[i]);
    m_Width = width;
    m_Height = height;
    if (changed)
    {
        for (size_t i = 0; i < tiles.size(); i++)
        {
            Bitmap *held = NULL;
            for (size_t k = 0; k < m_Targets.size() && !held; k++)
            {
                if (tiles[i].What.From == m_Targets[k].From && tiles[i].What.Window == m_Targets[k].Window && m_Pictures[k])
                {
                    held = m_Pictures[k];
                    m_Pictures[k] = NULL;
                }
            }
            pictures.push_back(held ? held : new Bitmap);
        }
        for (size_t k = 0; k < m_Pictures.size(); k++)
            delete m_Pictures[k];
        m_Pictures.swap(pictures);
        m_Targets.clear();
        for (size_t i = 0; i < tiles.size(); i++)
            m_Targets.push_back(tiles[i].What);
        m_Chosen = chosen;
        m_Generation++;
    }
    LeaveCriticalSection(&m_Lock);
    if (changed)
        SetEvent(m_Wake);
}

bool Lens::Tile(Canvas &canvas, size_t index, const Box &box)
{
    bool found;

    EnterCriticalSection(&m_Lock);
    found = index < m_Pictures.size() && m_Pictures[index]->Data;
    if (found)
        canvas.Image(*m_Pictures[index], Fit(box, m_Pictures[index]->Width, m_Pictures[index]->Height));
    LeaveCriticalSection(&m_Lock);
    return found;
}

bool Lens::Preview(Canvas &canvas, const Box &box)
{
    bool found;

    EnterCriticalSection(&m_Lock);
    found = m_Preview.Data != NULL;
    if (found)
        canvas.Image(m_Preview, Fit(box, m_Preview.Width, m_Preview.Height));
    LeaveCriticalSection(&m_Lock);
    return found;
}

DWORD WINAPI Lens::Thread(void *context)
{
    ((Lens *)context)->Run();
    return 0;
}

bool Lens::Take(const Target &target, int width, int height, Bitmap &out)
{
    RECT area = target.From == Source::Window ? FrameOf(target.Window) : target.Area;
    Box place = Fit(MakeBox(0, 0, width, height), area.right - area.left, area.bottom - area.top);

    if (place.Empty() || (target.From == Source::Window && IsIconic(target.Window)) ||
        !m_Whole.Resize(area.right - area.left, area.bottom - area.top) || !Grab(target, m_Whole) ||
        !out.Resize(Min(place.Width(), m_Whole.Width), Min(place.Height(), m_Whole.Height)))
        return false;
    Area from = { 0, 0, (float)m_Whole.Width, (float)m_Whole.Height };
    Stretch(out, out.Bounds(), out.Bounds(), m_Whole, from);
    return true;
}

void Lens::Run()
{
    size_t next = 0;
    int turn = 0;

    while (!m_Quit)
    {
        std::vector<Target> targets;
        Bitmap picture;
        int chosen, width, height, generation;
        bool ready = false;
        EnterCriticalSection(&m_Lock);
        targets = m_Targets;
        chosen = m_Chosen;
        width = m_Width;
        height = m_Height;
        generation = m_Generation;
        for (size_t i = 0; i < m_Pictures.size() && !ready; i++)
        {
            if (!m_Pictures[i]->Data)
            {
                next = i;
                ready = true;
            }
        }
        LeaveCriticalSection(&m_Lock);
        if (!targets.empty() && (ready || !(++turn % 6)))
        {
            size_t index = next++ % targets.size();
            bool good = Take(targets[index], 480, 300, picture);
            if (!good && picture.Resize(16, 10))
                picture.Clear(Colors.Deep);
            EnterCriticalSection(&m_Lock);
            if (generation == m_Generation && index < m_Pictures.size() && (good || !m_Pictures[index]->Data))
                m_Pictures[index]->Swap(picture);
            LeaveCriticalSection(&m_Lock);
        }
        if (chosen >= 0 && chosen < (int)targets.size() && width > 0 && height > 0 &&
            Take(targets[(size_t)chosen], width, height, picture))
        {
            EnterCriticalSection(&m_Lock);
            m_Preview.Swap(picture);
            LeaveCriticalSection(&m_Lock);
        }
        PostMessageW(m_Notify, m_Message, 0, 0);
        WaitForSingleObject(m_Wake, ready ? 0 : targets.empty() ? INFINITE : 90);
    }
}

Studio::Studio() : m_Editing(false), m_Chosen(-1), m_TileScroll(0), m_Ticks(0), m_Picked(NULL), m_Document(false),
    m_Sliding(false), m_Zoom(0), m_Scroll(0), m_PerFrame(1), m_DragItem(-1), m_DragPart(0), m_DragFrom(0), m_DragStart(0),
    m_DragEnd(0), m_DragClip(-1), m_TakeOrigin(0), m_TakeStart(0), m_Taking(false)
{
    ZeroMemory(&m_Lane, sizeof(m_Lane));
}

bool Studio::Open()
{
    HDC screen = GetDC(NULL);
    float scale = GetDeviceCaps(screen, LOGPIXELSX) / 96.0f;
    RECT work = WorkArea(NULL), place;
    int width = Min<int>((int)(1130 * scale), work.right - work.left);
    int height = Min<int>((int)(730 * scale), work.bottom - work.top);

    ReleaseDC(NULL, screen);
    place.left = (work.left + work.right - width) / 2;
    place.top = (work.top + work.bottom - height) / 2;
    place.right = place.left + width;
    place.bottom = place.top + height;
    if (!Create(Str(IDS_APP), WS_OVERLAPPEDWINDOW, 0, place, NULL))
        return false;
    DragAcceptFiles(m_Window, TRUE);
    SetTimer(m_Window, 1, 40, NULL);
    SetEditing(false);
    return true;
}

void Studio::SetEditing(bool editing)
{
    m_Editing = editing;
    SetWindowDisplayAffinity(m_Window, editing ? WDA_NONE : WDA_EXCLUDEFROMCAPTURE);
    if (editing)
        m_Lens.Stop();
    else
    {
        SetWindowTextW(m_Window, Str(IDS_APP));
        LoadSources();
        m_Lens.Start(m_Window, WM_THUMBS);
    }
    Refresh();
}

bool Studio::OpenFile(const wchar_t *path)
{
    wchar_t title[MAX_PATH + 32];
    const wchar_t *name = wcsrchr(path, L'\\');

    if (m_Document.Exporter.Running())
        return false;
    m_Stage.Reset();
    m_Taking = false;
    if (!m_Document.Open(path, m_Window))
    {
        SetEditing(false);
        return false;
    }
    m_Zoom = 0;
    m_Scroll = 0;
    m_DragItem = m_DragClip = -1;
    StringCchPrintfW(title, ARRAYSIZE(title), L"%s - %s", name ? name + 1 : path, Str(IDS_APP));
    SetWindowTextW(m_Window, title);
    SetEditing(true);
    if (!IsZoomed(m_Window))
        ShowWindow(m_Window, SW_MAXIMIZE);
    return true;
}

enum { DoFolder = 1, DoRegion, DoBegin, DoChoose, DoExport, DoSpeed, DoVoice, DoSilence };

void Studio::Act(int action, int index)
{
    switch (action)
    {
        case DoFolder:
            Program->OpenFolder();
            break;
        case DoRegion:
            Program->Begin(Options.Video != 0, NULL, true);
            break;
        case DoBegin:
        {
            Target target = m_Tiles[(size_t)index].What;
            if (target.From == Source::Window)
            {
                if (IsIconic(target.Window))
                    ShowWindow(target.Window, SW_RESTORE);
                SetForegroundWindow(target.Window);
                target.Area = FrameOf(target.Window);
            }
            Program->Begin(Options.Video != 0, &target, true);
            break;
        }
        case DoChoose:
            ChooseFile();
            break;
        case DoExport:
            ExportAs();
            break;
        case DoSpeed:
            SpeedMenu();
            break;
        case DoVoice:
            ToggleVoice();
            break;
        case DoSilence:
            RemoveSilence();
            break;
    }
}

bool Studio::Message(UINT message, WPARAM wParam, LPARAM lParam, LRESULT *result)
{
    *result = 0;
    switch (message)
    {
        case WM_PLAYER:
            m_Document.Played();
            if (m_Taking && !m_Document.Player.Playing())
                ToggleVoice();
        case WM_THUMBS:
            Refresh();
            return true;

        case WM_EXPORTED:
            m_Document.Exported();
            Refresh();
            return true;

        case WM_TIMER:
            m_Meters.Update(!m_Editing && Options.Video && IsWindowVisible(m_Window) && !IsIconic(m_Window));
            if (!m_Editing && !(++m_Ticks % 25))
                LoadSources();
            if (m_Taking)
                PumpVoice(false);
            if (!m_Editing || m_Taking || m_Document.Exporter.Running())
                Refresh();
            return true;

        case WM_DROPFILES:
        {
            wchar_t path[MAX_PATH];
            if (DragQueryFileW((HDROP)wParam, 0, path, ARRAYSIZE(path)) && !OpenFile(path))
                MessageBoxW(m_Window, Str(IDS_NO_OPEN), Str(IDS_APP), MB_ICONERROR);
            DragFinish((HDROP)wParam);
            return true;
        }

        case WM_GETMINMAXINFO:
            ((MINMAXINFO *)lParam)->ptMinTrackSize.x = (LONG)(900 * Scale());
            ((MINMAXINFO *)lParam)->ptMinTrackSize.y = (LONG)(600 * Scale());
            return true;

        case WM_CLOSE:
            Program->Closed(this);
            return true;
    }
    return false;
}

static BOOL CALLBACK AddScreen(HMONITOR monitor, HDC, LPRECT, LPARAM context)
{
    std::vector<SourceTile> *list = (std::vector<SourceTile> *)context;
    MONITORINFO info = { sizeof(info) };
    SourceTile tile;

    if (!GetMonitorInfoW(monitor, &info))
        return TRUE;
    ZeroMemory(&tile, sizeof(tile));
    tile.What.From = Source::Screen;
    tile.What.Area = info.rcMonitor;
    StringCchPrintfW(tile.Name, ARRAYSIZE(tile.Name), Str(IDS_SCREEN_NUMBER), (int)list->size() + 1);
    StringCchPrintfW(tile.Title, ARRAYSIZE(tile.Title), L"%d x %d", info.rcMonitor.right - info.rcMonitor.left,
                     info.rcMonitor.bottom - info.rcMonitor.top);
    list->push_back(tile);
    return TRUE;
}

static void SplitTitle(const TopWindow &window, SourceTile *tile)
{
    const wchar_t *dash = NULL;

    for (const wchar_t *at = wcsstr(window.Title, L" - "); at; at = wcsstr(at + 1, L" - "))
        dash = at;
    if (dash)
    {
        StringCchCopyW(tile->Name, ARRAYSIZE(tile->Name), dash + 3);
        StringCchCopyNW(tile->Title, ARRAYSIZE(tile->Title), window.Title, (size_t)(dash - window.Title));
        return;
    }
    StringCchCopyW(tile->Name, ARRAYSIZE(tile->Name), window.Title);
    StringCchCopyW(tile->Title, ARRAYSIZE(tile->Title), window.Program);
}

void Studio::LoadSources()
{
    std::vector<SourceTile> tiles;
    SourceTile tile;

    if (Options.From == Source::Window)
    {
        std::vector<TopWindow> windows = ListWindows();
        for (size_t i = 0; i < windows.size(); i++)
        {
            ZeroMemory(&tile, sizeof(tile));
            tile.What.From = Source::Window;
            tile.What.Window = windows[i].Handle;
            SplitTitle(windows[i], &tile);
            size_t at = tiles.size();
            while (at && tiles[at - 1].What.Window > tile.What.Window)
                at--;
            tiles.insert(tiles.begin() + (ptrdiff_t)at, tile);
        }
    }
    else if (Options.From == Source::Screen)
        EnumDisplayMonitors(NULL, NULL, AddScreen, (LPARAM)&tiles);
    else if (!IsRectEmpty(&Options.Region))
    {
        ZeroMemory(&tile, sizeof(tile));
        tile.What.From = Source::Region;
        tile.What.Area = Options.Region;
        StringCchCopyW(tile.Name, ARRAYSIZE(tile.Name), Str(IDS_LAST_REGION));
        StringCchPrintfW(tile.Title, ARRAYSIZE(tile.Title), L"%d x %d", tile.What.Area.right - tile.What.Area.left,
                         tile.What.Area.bottom - tile.What.Area.top);
        tiles.push_back(tile);
    }
    m_Chosen = tiles.empty() ? -1 : 0;
    for (size_t i = 0; i < tiles.size(); i++)
    {
        if (m_Picked && tiles[i].What.Window == m_Picked)
            m_Chosen = (int)i;
    }
    m_Tiles.swap(tiles);
}

void Studio::ChooseFile()
{
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW info;

    ZeroMemory(&info, sizeof(info));
    info.lStructSize = sizeof(info);
    info.hwndOwner = m_Window;
    info.lpstrFilter = L"MP4, PNG, JPG\0*.mp4;*.mov;*.mkv;*.avi;*.wmv;*.png;*.jpg;*.jpeg\0*.*\0*.*\0";
    info.lpstrFile = path;
    info.nMaxFile = ARRAYSIZE(path);
    info.lpstrInitialDir = Options.Folder;
    info.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&info) && !OpenFile(path))
        MessageBoxW(m_Window, Str(IDS_NO_OPEN), Str(IDS_APP), MB_ICONERROR);
}

void Studio::DrawSources(UI &ui, const Box &box)
{
    int gap = ui.S(8), width = Max(ui.S(200), (box.Width() - 2 * gap) / 3), total = (int)m_Tiles.size() * (width + gap) - gap;
    Box old = ui.Clip();

    if (ui.In.Wheel && ui.Over(box))
        m_TileScroll -= ui.In.Wheel * width / 240;
    m_TileScroll = Clamp(m_TileScroll, 0, Max(0, total - box.Width()));
    ui.Limit(Intersect(box, old));
    for (size_t i = 0; i < m_Tiles.size(); i++)
    {
        Box tile = MakeBox(box.Left + (int)i * (width + gap) - m_TileScroll, box.Top, width, box.Height());
        bool chosen = m_Chosen == (int)i;
        if (tile.Right <= box.Left || tile.Left >= box.Right)
            continue;
        if (ui.Click(100 + (int)i, tile))
        {
            m_Chosen = (int)i;
            m_Picked = m_Tiles[i].What.Window;
        }
        ui.Round(tile, ui.S(5) * 1.0f, chosen ? Colors.Selected : ui.Hot == 100 + (int)i ? Colors.Hover : Colors.Field);
        ui.Frame(tile, ui.S(5) * 1.0f, ui.S(2) * 1.0f, chosen ? Colors.Accent : Colors.Line);
        Box picture = { tile.Left + ui.S(6), tile.Top + ui.S(6), tile.Right - ui.S(6), tile.Bottom - ui.S(32) };
        ui.Fill(picture, Colors.Deep);
        m_Lens.Tile(ui, i, picture);
        int name = Min(ui.TextWidth(m_Tiles[i].Name, 13 * ui.Scale, false) + ui.S(6), tile.Width() - ui.S(20));
        Box text = MakeBox(tile.Left + ui.S(8), tile.Bottom - ui.S(30), tile.Width() - ui.S(16), ui.S(26));
        ui.Label(MakeBox(text.Left, text.Top, name, text.Height()), m_Tiles[i].Name);
        if (text.Width() - name > ui.S(30))
            ui.Label(MakeBox(text.Left + name + ui.S(6), text.Top, text.Width() - name - ui.S(6), text.Height()),
                     m_Tiles[i].Title, Align::Right, true);
    }
    ui.Limit(old);
    if (m_Tiles.empty())
        ui.Label(box, Str(Options.From == Source::Region ? IDS_NO_REGION : IDS_NO_WINDOWS), Align::Center, true);
}

void Studio::DrawOptions(UI &ui, const Box &box)
{
    static const int names[] = { IDS_POINTER, IDS_CLICKS, IDS_KEYS };
    DWORD *options[] = { &Options.Pointer, &Options.Clicks, &Options.Keys };
    int left = box.Left, width = box.Width(), y = box.Top, chosen = m_Chosen;
    wchar_t text[128];
    bool value, changed = false;
    float level;

    ui.Label(MakeBox(left, y, width, ui.S(26)), Str(IDS_SOUND), Align::Left, false, true);
    y += ui.S(30);
    for (int i = 0; i < 2; i++)
    {
        DWORD &option = i ? Options.Microphone : Options.System;
        value = option != 0;
        changed |= ui.Toggle(10 + i, MakeBox(left, y, width, ui.S(28)), Str(i ? IDS_MICROPHONE : IDS_SYSTEM), value);
        option = value;
        ui.Meter(MakeBox(left, y + ui.S(32), width, ui.S(8)), m_Meters.Levels[i]);
        y += ui.S(50);
    }
    ui.Rule(MakeBox(left, y, width, 1));
    y += ui.S(6);
    ui.Label(MakeBox(left, y, width, ui.S(28)), Str(IDS_PICTURE_OPTIONS), Align::Left, false, true);
    y += ui.S(30);
    for (int i = 0; i < 3; i++)
    {
        value = *options[i] != 0;
        changed |= ui.Toggle(12 + i, MakeBox(left, y, width, ui.S(28)), Str(names[i]), value);
        *options[i] = value;
        y += ui.S(33);
    }
    level = (Options.Rate - 5) / 55.0f;
    StringCchPrintfW(text, ARRAYSIZE(text), L"%u", Options.Rate);
    if (ui.Slider(15, MakeBox(left, y, width, ui.S(40)), Str(IDS_RATE), text, level))
    {
        Options.Rate = (DWORD)(level * 11 + 0.5f) * 5 + 5;
        changed = true;
    }
    y += ui.S(43);
    RECT area = ScreenArea();
    if (chosen >= 0)
        area = m_Tiles[(size_t)chosen].What.From == Source::Window ? FrameOf(m_Tiles[(size_t)chosen].What.Window) :
                                                                    m_Tiles[(size_t)chosen].What.Area;
    level = Options.Quality / 100.0f;
    StringCchPrintfW(text, ARRAYSIZE(text), Str(IDS_BIT_RATE), Str(IDS_LOW + (int)Min(3u, (UINT)(Options.Quality / 26))),
                     Options.BitRate(area.right - area.left, area.bottom - area.top) / 1000000.0);
    if (ui.Slider(16, MakeBox(left, y, width, ui.S(40)), Str(IDS_QUALITY), text, level))
    {
        Options.Quality = (DWORD)(level * 100 + 0.5f);
        changed = true;
    }
    y += ui.S(46);
    ui.Rule(MakeBox(left, y, width, 1));
    y += ui.S(6);
    const wchar_t *tail = Options.Folder + wcslen(Options.Folder);
    for (int parts = 0; tail > Options.Folder && parts < 2; tail--)
        parts += tail[-1] == L'\\';
    if (tail > Options.Folder)
        tail++;
    while (*tail == L'\\')
        tail++;
    if (ui.Value(17, MakeBox(left, y, width, ui.S(28)), Str(IDS_SAVE_TO), tail))
        Later(DoFolder);
    y += ui.S(32);
    StringCchPrintfW(text, ARRAYSIZE(text), Str(IDS_SECONDS), Options.Delay);
    if (ui.Value(18, MakeBox(left, y, width, ui.S(28)), Str(IDS_START_AFTER), Options.Delay ? text : Str(IDS_AT_ONCE)))
    {
        Options.Delay = Options.Delay == 0 ? 3 : Options.Delay == 3 ? 5 : Options.Delay == 5 ? 10 : 0;
        changed = true;
    }
    if (changed)
        Options.Save();

    bool region = Options.From == Source::Region && chosen < 0;
    wchar_t name[96];
    StringCchCopyW(name, ARRAYSIZE(name), Options.From == Source::Window && chosen >= 0 ? m_Tiles[(size_t)chosen].Name :
                   Str(IDS_THE_REGION + (int)Options.From));
    StringCchPrintfW(text, ARRAYSIZE(text), Str(Options.Video ? IDS_RECORD_WHAT : IDS_SHOOT_WHAT), name);
    Box button = MakeBox(left, box.Bottom - ui.S(72), width, ui.S(44));
    bool go = ui.Button(19, button, Options.Video ? Icon::Record : Icon::Camera, text, Look::Danger, chosen >= 0 || region);
    ui.Label(MakeBox(left, button.Bottom + ui.S(4), width, ui.S(24)), Str(Options.Video ? IDS_HOTKEY : IDS_HOTKEY_PHOTO),
             Align::Center, true, false, 12);
    if (!go)
        return;
    if (region)
        Later(DoRegion);
    else
        Later(DoBegin, chosen);
}

void Studio::DrawCapture(UI &ui)
{
    static const Source order[3] = { Source::Screen, Source::Window, Source::Region };
    static const Icon icons[3] = { Icon::Screen, Icon::Window, Icon::Region };
    static const int names[3] = { IDS_SCREEN, IDS_WINDOW, IDS_REGION };
    int side = ui.S(312), pad = ui.S(10), right = m_Back.Width - side, y = pad, x = pad, width, row = ui.S(32);
    wchar_t text[64];

    for (int i = 0; i < 2; i++)
    {
        width = ui.ButtonWidth(Icon::Camera, Str(i ? IDS_VIDEO : IDS_PHOTO));
        if (ui.Button(1 + i, MakeBox(x, y, width, row), i ? Icon::Video : Icon::Camera, Str(i ? IDS_VIDEO : IDS_PHOTO),
                      Options.Video == (DWORD)i ? Look::Chosen : Look::Plain))
        {
            Options.Video = (DWORD)i;
            Options.Save();
        }
        x += width + ui.S(4);
    }
    width = ui.ButtonWidth(Icon::Open, Str(IDS_OPEN));
    if (ui.Button(3, MakeBox(right - pad - width, y, width, row), Icon::Open, Str(IDS_OPEN), Look::Plain))
        Later(DoChoose);
    StringCchPrintfW(text, ARRAYSIZE(text), Str(m_Tiles.size() == 1 ? IDS_ONE_SOURCE : IDS_SOURCES), (int)m_Tiles.size());
    ui.Label(MakeBox(right - pad - width - ui.S(170), y, ui.S(160), row), text, Align::Right, true);
    y += row + ui.S(6);
    x = pad;
    for (int i = 0; i < 3; i++)
    {
        width = ui.ButtonWidth(icons[i], Str(names[i]));
        if (ui.Button(5 + i, MakeBox(x, y, width, row), icons[i], Str(names[i]),
                      Options.From == order[i] ? Look::Chosen : Look::Plain))
        {
            Options.From = order[i];
            Options.Save();
            m_TileScroll = 0;
            LoadSources();
        }
        x += width + ui.S(4);
    }
    if (Options.From == Source::Region)
    {
        width = ui.ButtonWidth(Icon::Edit, Str(IDS_CHOOSE_REGION));
        if (ui.Button(8, MakeBox(right - pad - width, y, width, row), Icon::Edit, Str(IDS_CHOOSE_REGION)))
            Later(DoRegion);
    }
    y += row + ui.S(8);
    Box tiles = { pad, y, right - pad, y + Min(ui.S(184), (m_Back.Height - y) * 2 / 5) };
    DrawSources(ui, tiles);
    Box preview = { pad, tiles.Bottom + ui.S(8), right - pad, m_Back.Height - pad };
    ui.Round(preview, ui.S(5) * 1.0f, Colors.Deep);
    Box inside = Inset(preview, ui.S(8));
    m_Lens.Set(m_Tiles, m_Chosen, inside.Width(), inside.Height());
    if (m_Chosen >= 0)
        m_Lens.Preview(ui, inside);
    width = ui.TextWidth(Str(IDS_PREVIEW), 13 * ui.Scale, true) + ui.S(16);
    Box tag = MakeBox(preview.Left + ui.S(8), preview.Top + ui.S(8), width, ui.S(24));
    ui.Round(tag, ui.S(3) * 1.0f, Colors.Base, 0.85f);
    ui.Label(tag, Str(IDS_PREVIEW), Align::Center, false, true);
    ui.Rule(MakeBox(right, 0, 1, m_Back.Height));
    Box options = { right + pad, pad, m_Back.Width - pad, m_Back.Height - pad / 2 };
    DrawOptions(ui, options);
}

int Studio::XOf(double frame) const
{
    return m_Lane.Left + (int)floor((frame - m_Scroll) * m_PerFrame + 0.5);
}

double Studio::FrameAt(int x) const
{
    return (x - m_Lane.Left) / m_PerFrame + m_Scroll;
}

void Studio::SplitHere()
{
    m_Document.Edit.Mark();
    m_Document.Edit.Split(m_Document.Position);
}

void Studio::DeleteSelected()
{
    Edit &edit = m_Document.Edit;
    int clip = m_Document.CurrentClip();

    if (m_Stage.Selected >= 0)
    {
        m_Stage.Delete(m_Document);
        return;
    }
    edit.Mark();
    if (edit.Now.Clips[(size_t)clip].Gap)
        edit.DropGap(clip);
    else if (edit.Now.Clips.size() > 1)
        edit.Remove(clip);
}

void Studio::CloseGap()
{
    Edit &edit = m_Document.Edit;
    int clip = m_Document.CurrentClip();

    edit.Mark();
    if (edit.Now.Clips[(size_t)clip].Gap)
        edit.DropGap(clip);
    else
        edit.CloseGaps();
}

void Studio::RemoveSilence()
{
    std::vector<uint8_t> peaks = m_Document.Film.Tracks[0].Peaks;
    const std::vector<uint8_t> &other = m_Document.Film.Tracks[1].Peaks;
    wchar_t text[96];
    int found;

    if (peaks.size() < other.size())
        peaks.resize(other.size());
    for (size_t i = 0; i < other.size(); i++)
        peaks[i] = Max(peaks[i], other[i]);
    if (peaks.empty())
        return;
    m_Document.Edit.Mark();
    found = m_Document.Edit.Quiet(peaks, PeakRate, 5, 0.8f);
    if (!found)
    {
        StringCchCopyW(text, ARRAYSIZE(text), Str(IDS_NO_SILENCE));
        MessageBoxW(m_Window, text, Str(IDS_APP), MB_ICONINFORMATION);
    }
}

void Studio::SpeedMenu()
{
    static const float speeds[] = { 0.25f, 0.5f, 1, 1.5f, 2, 4, 8 };
    HMENU menu = CreatePopupMenu();
    Edit &edit = m_Document.Edit;
    size_t clip = (size_t)m_Document.CurrentClip();
    wchar_t text[16];
    POINT at;
    int chosen;

    for (int i = 0; i < (int)ARRAYSIZE(speeds); i++)
    {
        StringCchPrintfW(text, ARRAYSIZE(text), L"%gx", speeds[i]);
        AppendMenuW(menu, edit.Now.Clips[clip].Speed == speeds[i] ? MF_CHECKED : 0, (UINT_PTR)(i + 1), text);
    }
    GetCursorPos(&at);
    chosen = (int)TrackPopupMenu(menu, TPM_RETURNCMD, at.x, at.y, 0, m_Window, NULL);
    DestroyMenu(menu);
    if (!chosen)
        return;
    edit.Mark();
    edit.Now.Clips[clip].Speed = speeds[chosen - 1];
    edit.Changed();
}

void Studio::PumpVoice(bool last)
{
    LONGLONG wanted = (Clock() - m_TakeOrigin - (last ? 0 : Second / 5)) * SoundRate / Second;
    int count = (int)(wanted - (LONGLONG)m_Take.size() / 2);
    size_t held = m_Take.size();

    m_Mic.Pump(m_TakeOrigin, true);
    if (count <= 0)
        return;
    m_Take.resize(held + (size_t)count * 2);
    m_Mic.Read(&m_Take[held], count);
}

void Studio::ToggleVoice()
{
    Edit &edit = m_Document.Edit;
    int frames;

    if (!m_Taking)
    {
        if (!m_Mic.Open(false))
        {
            MessageBoxW(m_Window, Str(IDS_NO_MICROPHONE), Str(IDS_APP), MB_ICONERROR);
            return;
        }
        m_Take.clear();
        m_TakeStart = m_Document.Source();
        m_TakeOrigin = Clock();
        m_Mic.Restart();
        m_Taking = true;
        if (!m_Document.Player.Playing())
            m_Document.Play();
        return;
    }
    m_Taking = false;
    PumpVoice(true);
    m_Mic.Close();
    if (m_Document.Player.Playing())
        m_Document.Play();
    frames = (int)((double)m_Take.size() / 2 * edit.Rate() / SoundRate);
    if (frames < 3)
        return;
    Item item = MakeItem(Kind::Voice, m_TakeStart, Min(m_Document.Film.Frames, m_TakeStart + frames));
    edit.Mark();
    item.Sound = (int)m_Document.Voices.size();
    m_Document.Voices.push_back(m_Take);
    edit.Now.Items.push_back(item);
    edit.Changed();
    m_Stage.Selected = (int)edit.Now.Items.size() - 1;
}

void Studio::ExportAs()
{
    bool picture = m_Document.Film.Picture;
    wchar_t path[MAX_PATH];
    const wchar_t *name = wcsrchr(m_Document.Film.Path, L'\\');
    OPENFILENAMEW info;
    wchar_t *dot;

    StringCchCopyW(path, ARRAYSIZE(path), name ? name + 1 : m_Document.Film.Path);
    dot = wcsrchr(path, L'.');
    if (dot)
        *dot = 0;
    StringCchCatW(path, ARRAYSIZE(path), L" ");
    StringCchCatW(path, ARRAYSIZE(path), Str(IDS_EDITED));
    ZeroMemory(&info, sizeof(info));
    info.lStructSize = sizeof(info);
    info.hwndOwner = m_Window;
    info.lpstrFilter = picture ? L"PNG\0*.png\0" : L"MP4\0*.mp4\0";
    info.lpstrDefExt = picture ? L"png" : L"mp4";
    info.lpstrFile = path;
    info.nMaxFile = ARRAYSIZE(path);
    info.lpstrInitialDir = Options.Folder;
    info.Flags = OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&info))
        return;
    if (!lstrcmpiW(path, m_Document.Film.Path))
    {
        MessageBoxW(m_Window, Str(IDS_SAME_FILE), Str(IDS_APP), MB_ICONERROR);
        return;
    }
    m_Document.Export(path);
}

void Studio::Keys(UI &ui)
{
    Edit &edit = m_Document.Edit;
    int key = ui.In.Key;

    if (!key || (ui.ShowFocus && (key == VK_SPACE || key == VK_LEFT || key == VK_RIGHT)))
        return;
    ui.Again = true;
    if (ui.In.Control)
    {
        if (key == 'Z')
            ui.In.Shift ? edit.Redo() : edit.Undo();
        else if (key == 'Y')
            edit.Redo();
        else if (key == 'C')
            m_Document.Copy();
        else if (key == 'O')
            Later(DoChoose);
        else if (key == 'S')
            Later(DoExport);
        return;
    }
    if (key == VK_DELETE)
        DeleteSelected();
    else if (key == VK_ESCAPE)
        m_Stage.Reset();
    else if (m_Stage.Typing(m_Document))
        return;
    else if (key == VK_SPACE)
        m_Document.Play();
    else if (key == VK_LEFT || key == VK_RIGHT)
        m_Document.Step((key == VK_LEFT ? -1 : 1) * (ui.In.Shift ? (int)edit.Rate() : 1));
    else if (key == VK_HOME)
        m_Document.Go(0);
    else if (key == VK_END)
        m_Document.Go(m_Document.LengthFrames() - 1);
    else if (key == 'S')
        SplitHere();
}

void Studio::DrawTop(UI &ui, const Box &box)
{
    Edit &edit = m_Document.Edit;
    int row = ui.S(32), y = box.Top + (box.Height() - row) / 2, x = box.Left + ui.S(8), width, clip = m_Document.CurrentClip();
    const Clip &now = edit.Now.Clips[(size_t)clip];
    const wchar_t *title = m_Document.Film.TitleAt((now.Start + now.End) / 2);
    wchar_t text[160], kept[32], whole[32];
    int right = box.Right - ui.S(8);

    if (ui.Button(1, MakeBox(x, y, row, row), Icon::Undo, NULL, Look::Plain, edit.CanUndo(), Str(IDS_UNDO)))
        edit.Undo();
    if (ui.Button(2, MakeBox(x + row + ui.S(4), y, row, row), Icon::Redo, NULL, Look::Plain, edit.CanRedo(), Str(IDS_REDO)))
        edit.Redo();
    x += 2 * row + ui.S(12);
    ui.Rule(MakeBox(x, y + ui.S(4), 1, row - ui.S(8)));
    x += ui.S(10);
    if (!m_Document.Film.Picture)
    {
        StringCchPrintfW(text, ARRAYSIZE(text), Str(now.Gap ? IDS_GAP_NUMBER : IDS_CLIP_NUMBER), clip + 1);
        width = ui.TextWidth(text, 13 * ui.Scale, true) + ui.S(8);
        ui.Label(MakeBox(x, y, width, row), text, Align::Left, false, true);
        x += width;
        StringCchPrintfW(text, ARRAYSIZE(text), title[0] ? L"%.1f s, %s" : L"%.1f s", now.Length() / (double)edit.Rate(), title);
        ui.Label(MakeBox(x, y, box.Width() / 3, row), text, Align::Left, true);
    }
    if (m_Document.Exporter.Running())
    {
        Box bar = MakeBox(right - ui.S(150), y, ui.S(150), row);
        ui.Round(bar, ui.S(4) * 1.0f, Colors.Field);
        ui.Fill(MakeBox(bar.Left, bar.Bottom - ui.S(3), (int)(bar.Width() * m_Document.Exporter.Progress()), ui.S(3)), Colors.Accent);
        StringCchPrintfW(text, ARRAYSIZE(text), Str(IDS_SAVING), (int)(m_Document.Exporter.Progress() * 100));
        ui.Label(MakeBox(bar.Left + ui.S(10), y, bar.Width(), row), text);
        if (ui.Button(3, MakeBox(bar.Right - row, y, row, row), Icon::Dismiss, NULL, Look::Plain, true, Str(IDS_CANCEL)))
            m_Document.Exporter.Cancel();
        right = bar.Left;
    }
    else
    {
        width = ui.ButtonWidth(Icon::Export, Str(IDS_EXPORT));
        if (ui.Button(4, MakeBox(right - width, y, width, row), Icon::Export, Str(IDS_EXPORT), Look::Primary))
            Later(DoExport);
        right -= width;
    }
    static const struct { Icon Picture; int Name; } more[] =
    {
        { Icon::Video, IDS_NEW_RECORDING }, { Icon::Open, IDS_OPEN }, { Icon::Copy, IDS_COPY }
    };
    for (int i = 0; i < 3; i++)
    {
        right -= row + ui.S(4);
        if (!ui.Button(5 + i, MakeBox(right, y, row, row), more[i].Picture, NULL, Look::Plain, !m_Document.Exporter.Running(),
                       Str(more[i].Name)))
            continue;
        if (i == 0)
        {
            m_Document.Close();
            SetEditing(false);
            return;
        }
        if (i == 1)
            Later(DoChoose);
        else
            m_Document.Copy();
    }
    if (m_Document.Film.Picture)
        return;
    FormatTime(whole, ARRAYSIZE(whole), m_Document.Film.Frames / edit.Rate(), false);
    FormatTime(kept, ARRAYSIZE(kept), edit.Length(false) / edit.Rate(), false);
    StringCchPrintfW(text, ARRAYSIZE(text), Str(IDS_KEPT), whole, kept);
    ui.Label(MakeBox(right - ui.S(220), y, ui.S(212), row), text, Align::Right, true);
}

void Studio::DrawTools(UI &ui, const Box &box)
{
    static const struct { Tool What; Icon Picture; int Name; bool Photo; } tools[] =
    {
        { Tool::Select, Icon::Cursor, IDS_SELECT, true }, { Tool::Cut, Icon::Cut, IDS_CUT_TOOL, false },
        { Tool::Crop, Icon::Crop, IDS_CROP, true }, { Tool::Zoom, Icon::ZoomIn, IDS_ZOOM, false },
        { Tool::Text, Icon::Text, IDS_ADD_TEXT, true }, { Tool::Arrow, Icon::Arrow, IDS_ARROW, true },
        { Tool::Blur, Icon::Blur, IDS_BLUR, true }, { Tool::Speed, Icon::Speed, IDS_SPEED, false },
        { Tool::Voice, Icon::Mic, IDS_VOICE, false }
    };
    int size = ui.S(36), y = box.Top + ui.S(6), x = box.Left + (box.Width() - size) / 2;

    for (size_t i = 0; i < ARRAYSIZE(tools); i++)
    {
        bool chosen = tools[i].What == m_Stage.Tool || (tools[i].What == Tool::Voice && m_Taking);
        if (m_Document.Film.Picture && !tools[i].Photo)
            continue;
        if (ui.Button(20 + (int)i, MakeBox(x, y, size, size), tools[i].Picture, NULL,
                      m_Taking && tools[i].What == Tool::Voice ? Look::Danger : chosen ? Look::Chosen : Look::Plain, true,
                      Str(m_Taking && tools[i].What == Tool::Voice ? IDS_VOICE_STOP : tools[i].Name)))
        {
            if (tools[i].What == Tool::Speed)
                Later(DoSpeed);
            else if (tools[i].What == Tool::Voice)
                Later(DoVoice);
            else
            {
                m_Stage.Tool = tools[i].What;
                if (tools[i].What != Tool::Select)
                    m_Stage.Selected = -1;
            }
        }
        y += size + ui.S(3);
    }
}

void Studio::DrawTransport(UI &ui, const Box &box)
{
    static const Icon icons[5] = { Icon::First, Icon::Back, Icon::Play, Icon::Forward, Icon::Last };
    static const int names[5] = { IDS_FIRST, IDS_FRAME_BACK, IDS_PLAY, IDS_FRAME_ON, IDS_LAST };
    bool playing = m_Document.Player.Playing();
    int size = ui.S(32), x = (box.Left + box.Right - 5 * size - ui.S(110)) / 2, y = box.Top + (box.Height() - size) / 2;
    wchar_t text[32];

    for (int i = 0; i < 5; i++, x += size + ui.S(4))
    {
        bool play = i == 2;
        if (!ui.Button(30 + i, MakeBox(x, y, size, size), play && playing ? Icon::Pause : icons[i], NULL,
                       play ? Look::Panel : Look::Plain, true, Str(play && playing ? IDS_PAUSE : names[i])))
            continue;
        if (play)
            m_Document.Play();
        else if (i == 0 || i == 4)
            m_Document.Go(i ? m_Document.LengthFrames() - 1 : 0);
        else
            m_Document.Step(i == 1 ? -1 : 1);
    }
    FormatTime(text, ARRAYSIZE(text), m_Document.Position / m_Document.Edit.Rate(), true);
    ui.Label(MakeBox(x + ui.S(6), y, ui.S(70), size), text, Align::Left, false, true);
    if (ui.Button(36, MakeBox(x + ui.S(76), y, size, size), Icon::Camera, NULL, Look::Plain, true, Str(IDS_SAVE_FRAME)))
        m_Document.SaveFrame();
}

void Studio::DrawActions(UI &ui, const Box &box)
{
    static const Icon icons[4] = { Icon::Split, Icon::Delete, Icon::Close, Icon::Mute };
    static const int names[4] = { IDS_SPLIT, IDS_DELETE, IDS_CLOSE_GAP, IDS_NO_SILENCE_ACTION };
    int row = ui.S(30), y = box.Top + (box.Height() - row) / 2, x = box.Left + ui.S(8);
    bool gaps = false;

    for (const Clip &clip : m_Document.Edit.Now.Clips)
        gaps = gaps || clip.Gap;
    for (int i = 0; i < 4; i++)
    {
        int width = ui.ButtonWidth(icons[i], Str(names[i]));
        bool enabled = i == 0 || (i == 1 && (m_Stage.Selected >= 0 || m_Document.Edit.Now.Clips.size() > 1)) ||
                       (i == 2 && gaps) || (i == 3 && m_Document.Film.SoundDone && (m_Document.Film.Tracks[0].Count() ||
                                                                                  m_Document.Film.Tracks[1].Count()));
        if (ui.Button(40 + i, MakeBox(x, y, width, row), icons[i], Str(names[i]), Look::Plain, enabled))
            i == 0 ? SplitHere() : i == 1 ? DeleteSelected() : i == 2 ? CloseGap() : Later(DoSilence);
        x += width + ui.S(4);
    }
    x = box.Right - ui.S(8) - row;
    if (ui.Button(45, MakeBox(x, y, row, row), Icon::ZoomIn, NULL, Look::Plain, true, Str(IDS_CLOSER)))
        m_Zoom = Min(1.0f, m_Zoom + 0.1f);
    x -= ui.S(126);
    ui.Track(46, MakeBox(x, y, ui.S(120), row), m_Zoom);
    x -= row + ui.S(6);
    if (ui.Button(47, MakeBox(x, y, row, row), Icon::ZoomOut, NULL, Look::Plain, true, Str(IDS_FARTHER)))
        m_Zoom = Max(0.0f, m_Zoom - 0.1f);
}

void Studio::DrawClips(UI &ui, const Box &row, int kind)
{
    Edit &edit = m_Document.Edit;
    int start = 0, current = m_Document.CurrentClip(), count = (int)edit.Now.Clips.size(), edge = ui.S(6);
    Pixel color = kind == 1 ? Colors.Accent : Green;
    bool quiet = kind && edit.Now.Quiet[kind - 1];
    wchar_t text[32];

    for (int i = 0; i < count; i++)
    {
        Clip clip = edit.Now.Clips[(size_t)i];
        int length = clip.Length();
        Box box = { XOf(start), row.Top, XOf(start + length) - ui.S(2), row.Bottom };
        double from = clip.Start / (double)edit.Rate(), to = clip.End / (double)edit.Rate();
        start += length;
        if (box.Right <= row.Left || box.Left >= row.Right || box.Empty())
            continue;
        if (clip.Gap)
        {
            ui.Frame(box, ui.S(3) * 1.0f, 1, i == current && !kind ? Colors.Accent : Colors.Line);
            if (!kind && box.Width() > ui.S(40))
                ui.Label(box, Str(IDS_GAP), Align::Center, true, false, 12);
            continue;
        }
        if (kind)
        {
            ui.Round(box, ui.S(3) * 1.0f, Mix(Colors.Base, color, quiet || clip.Muted ? 0.06f : 0.18f));
            DrawWave(ui, Inset(box, 1), m_Document.Film, kind - 1, from, to, quiet || clip.Muted ? Colors.Faint : color);
            ui.Frame(box, ui.S(3) * 1.0f, 1, Mix(Colors.Base, color, quiet || clip.Muted ? 0.2f : 0.5f));
            continue;
        }
        DrawStrip(ui, box, m_Document, clip.Start, clip.End, Max(8, row.Height() * m_Document.Film.Width / m_Document.Film.Height));
        ui.Frame(box, ui.S(3) * 1.0f, i == current ? ui.S(2) * 1.0f : 1.0f, i == current ? Colors.Accent : Colors.Line);
        StringCchPrintfW(text, ARRAYSIZE(text), Str(IDS_CLIP_NUMBER), i + 1);
        int width = ui.TextWidth(text, 12 * ui.Scale, true) + ui.S(10);
        if (width + ui.S(8) < box.Width())
        {
            Box tag = MakeBox(Max(box.Left, row.Left) + ui.S(4), box.Top + ui.S(4), width, ui.S(18));
            ui.Round(tag, ui.S(3) * 1.0f, 0xFF000000u, 0.7f);
            ui.Label(tag, text, Align::Center, false, true, 12);
        }
        if (clip.Next != Join::Cut && i + 1 < count)
            ui.Glyph(clip.Next == Join::Fade ? Icon::Blur : Icon::Forward, MakeBox(box.Right - ui.S(9), box.Top, ui.S(20), box.Height()),
                     ui.S(16) * 1.0f, Rgb(255, 255, 255));
        if (!ui.Pressed(box))
            continue;
        m_Stage.Selected = -1;
        m_DragClip = i;
        m_DragFrom = ui.In.X;
        m_DragStart = clip.Start;
        m_DragEnd = clip.End;
        m_DragPart = ui.In.X < box.Left + edge ? 1 : ui.In.X >= box.Right - edge ? 2 : 0;
        if (m_Stage.Tool == Tool::Cut)
        {
            edit.Mark();
            edit.Split((int)FrameAt(ui.In.X));
            m_DragClip = -1;
            ui.Again = true;
            return;
        }
        if (box.Width() > 4 * edge && m_DragPart)
            edit.Mark();
        else
            m_DragPart = 0;
    }
    if (kind)
        return;
    if (!ui.In.Down)
        m_DragClip = -1;
    if (m_DragClip < 0 || m_DragClip >= count || ui.In.X == m_DragFrom)
        return;
    Clip &clip = edit.Now.Clips[(size_t)m_DragClip];
    int moved = (int)((ui.In.X - m_DragFrom) / m_PerFrame * clip.Speed);
    if (m_DragPart == 1)
    {
        int next = Clamp(m_DragStart + moved, 0, clip.End - 2);
        if (next != clip.Start)
        {
            clip.Start = next;
            edit.Changed();
            ui.Again = true;
        }
    }
    else if (m_DragPart == 2)
    {
        int next = Clamp(m_DragEnd + moved, clip.Start + 2, edit.Frames());
        if (next != clip.End)
        {
            clip.End = next;
            edit.Changed();
            ui.Again = true;
        }
    }
    else if (abs(ui.In.X - m_DragFrom) > ui.S(12))
    {
        int over = edit.At((int)Clamp(FrameAt(ui.In.X), 0.0, (double)edit.Length() - 1)).Clip, begin = edit.StartOf(over);
        int middle = XOf(begin + edit.Now.Clips[(size_t)over].Length() / 2.0);
        if ((over > m_DragClip && ui.In.X > middle) || (over < m_DragClip && ui.In.X < middle))
        {
            edit.Mark();
            Clip held = edit.Now.Clips[(size_t)m_DragClip];
            edit.Now.Clips.erase(edit.Now.Clips.begin() + m_DragClip);
            edit.Now.Clips.insert(edit.Now.Clips.begin() + over, held);
            edit.Changed();
            m_DragClip = over;
            m_Document.Go(edit.StartOf(over));
            ui.Again = true;
        }
    }
}

static int KindRow(Kind what)
{
    return what == Kind::Zoom ? 0 : what == Kind::Voice ? 2 : 1;
}

int Studio::Lanes(int kind, std::vector<int> *lanes) const
{
    const std::vector<Item> &items = m_Document.Edit.Now.Items;
    int count = 1;

    lanes->assign(items.size(), 0);
    for (size_t i = 0; i < items.size(); i++)
    {
        bool taken[3] = { false, false, false };
        int lane = 0;
        if (KindRow(items[i].What) != kind)
            continue;
        for (size_t j = 0; j < i; j++)
        {
            if (KindRow(items[j].What) == kind && items[j].Start < items[i].End && items[i].Start < items[j].End)
                taken[(*lanes)[j]] = true;
        }
        while (lane < 2 && taken[lane])
            lane++;
        (*lanes)[i] = lane;
        count = Max(count, lane + 1);
    }
    return count;
}

void Studio::DrawBlocks(UI &ui, const Box &row, int kind)
{
    static const int names[] = { 0, 0, IDS_ARROW, IDS_BLUR, IDS_VOICE_NAME };
    Edit &edit = m_Document.Edit;
    Pixel color = kind == 0 ? Purple : kind == 1 ? Brown : Rgb(36, 96, 60);
    std::vector<int> lanes;
    int edge = ui.S(5), count = Lanes(kind, &lanes);
    wchar_t text[64];

    for (int i = 0; i < (int)edit.Now.Items.size(); i++)
    {
        const Item &item = edit.Now.Items[(size_t)i];
        int start = 0;
        if (KindRow(item.What) != kind)
            continue;
        if (item.What == Kind::Zoom)
            StringCchPrintfW(text, ARRAYSIZE(text), L"%d%%", (int)(item.Amount * 100 + 0.5f));
        else
            StringCchCopyW(text, ARRAYSIZE(text), item.What == Kind::Text ? item.Text : Str(names[(int)item.What]));
        for (const Clip &clip : edit.Now.Clips)
        {
            int from = Max(item.Start, clip.Start), to = Min(item.End, clip.End), begin = start;
            start += clip.Length();
            if (clip.Gap || from >= to)
                continue;
            Box box = { XOf(begin + (from - clip.Start) / clip.Speed), row.Top + row.Height() * lanes[(size_t)i] / count + ui.S(1),
                        XOf(begin + (to - clip.Start) / clip.Speed), row.Top + row.Height() * (lanes[(size_t)i] + 1) / count - ui.S(1) };
            box.Right = Max(box.Right, box.Left + ui.S(6));
            ui.Round(box, ui.S(3) * 1.0f, color, kind == 2 ? 0.85f : 1);
            ui.Frame(box, ui.S(3) * 1.0f, 1, i == m_Stage.Selected ? Rgb(255, 255, 255) : Mix(color, Rgb(255, 255, 255), 0.25f));
            Box label = { Max(box.Left, row.Left) + ui.S(6), box.Top, box.Right - ui.S(2), box.Bottom };
            if (label.Width() > ui.S(12))
                ui.Label(label, text, Align::Left, false, false, 12);
            if (ui.Pressed(box))
            {
                m_Stage.Selected = m_DragItem = i;
                m_Stage.Tool = Tool::Select;
                m_DragClip = -1;
                m_DragFrom = ui.In.X;
                m_DragStart = item.Start;
                m_DragEnd = item.End;
                m_DragPart = ui.In.X < box.Left + edge ? 1 : ui.In.X >= box.Right - edge ? 2 : 0;
                edit.Mark();
                if (m_Document.Source() < item.Start || m_Document.Source() >= item.End)
                    m_Document.Go(Max(0, edit.FrameOf(from)));
                ui.Again = true;
            }
        }
    }
}

void Studio::DrawTimeline(UI &ui, const Box &box)
{
    static const Icon icons[5] = { Icon::Screen, Icon::ZoomIn, Icon::Text, Icon::Sound, Icon::Mic };
    static const int names[5] = { IDS_SCREEN_TRACK, IDS_ZOOM, IDS_TEXT, IDS_SYSTEM, IDS_MICROPHONE };
    Edit &edit = m_Document.Edit;
    int column = ui.S(132), y = box.Top + ui.S(26), length = m_Document.LengthFrames(), zooms, texts;
    std::vector<int> lanes;
    int heights[5], spare;
    double fit, step;
    wchar_t text[32];
    Box old = ui.Clip(), rows[5];

    zooms = ui.S(Lanes(0, &lanes) * 20 + 6);
    texts = ui.S(Lanes(1, &lanes) * 20 + 6);
    spare = box.Height() - zooms - texts - ui.S(26 + 20);
    heights[0] = spare * 4 / 10;
    heights[1] = zooms;
    heights[2] = texts;
    heights[3] = heights[4] = spare * 3 / 10;
    m_Lane.Left = box.Left + column;
    m_Lane.Top = box.Top;
    m_Lane.Right = box.Right - ui.S(8);
    m_Lane.Bottom = box.Bottom;
    fit = m_Lane.Width() * 0.94 / Max(1, length);
    m_PerFrame = fit * pow(Max(1.0, ui.S(60) / fit), (double)m_Zoom);
    if (ui.In.Wheel && ui.Over(box))
    {
        if (ui.In.Control)
        {
            double under = FrameAt(ui.In.X);
            m_Zoom = Clamp(m_Zoom + ui.In.Wheel / 1200.0f, 0.0f, 1.0f);
            m_PerFrame = fit * pow(Max(1.0, ui.S(60) / fit), (double)m_Zoom);
            m_Scroll = under - (ui.In.X - m_Lane.Left) / m_PerFrame;
        }
        else
            m_Scroll -= ui.In.Wheel / 120.0 * ui.S(80) / m_PerFrame;
        ui.Again = true;
    }
    if (m_Document.Player.Playing() && (XOf(m_Document.Position) > m_Lane.Right || XOf(m_Document.Position) < m_Lane.Left))
        m_Scroll = m_Document.Position;
    m_Scroll = Clamp(m_Scroll, 0.0, Max(0.0, length - m_Lane.Width() * 0.94 / m_PerFrame));
    for (int i = 0; i < 5; i++)
    {
        bool quiet = i >= 3 && edit.Now.Quiet[i - 3];
        rows[i] = MakeBox(m_Lane.Left, y, m_Lane.Width(), Max(ui.S(16), heights[i]));
        Box label = MakeBox(box.Left + ui.S(4), y, column - ui.S(8), rows[i].Height());
        if (i >= 3 && ui.Click(50 + i, label))
        {
            edit.Mark();
            edit.Now.Quiet[i - 3] = !quiet;
            edit.Changed();
        }
        if (i >= 3 && ui.Hot == 50 + i)
        {
            ui.Round(label, ui.S(4) * 1.0f, Colors.Hover);
            ui.Tip = Str(quiet ? IDS_TRACK_ON : IDS_TRACK_OFF);
            ui.TipBox = label;
        }
        ui.Glyph(quiet ? Icon::Mute : icons[i], MakeBox(label.Left + ui.S(4), y, ui.S(20), label.Height()), ui.S(18) * 1.0f,
                 quiet ? Colors.Faint : Colors.Text);
        ui.Label(MakeBox(label.Left + ui.S(30), y, label.Width() - ui.S(30), label.Height()), Str(names[i]), Align::Left, quiet);
        ui.Fill(rows[i], Colors.Deep);
        y += rows[i].Height() + ui.S(5);
    }
    static const double steps[] = { 0.1, 0.2, 0.5, 1, 2, 3, 5, 10, 15, 30, 60, 120, 300, 600, 1800, 3600 };
    step = steps[ARRAYSIZE(steps) - 1];
    for (size_t i = ARRAYSIZE(steps); i-- > 0;)
    {
        if (steps[i] * edit.Rate() * m_PerFrame >= ui.S(72))
            step = steps[i];
    }
    ui.Limit(Intersect(m_Lane, old));
    for (double time = floor(m_Scroll / edit.Rate() / step) * step; XOf(time * edit.Rate()) < m_Lane.Right; time += step)
    {
        int x = XOf(time * edit.Rate());
        FormatTime(text, ARRAYSIZE(text), time, step < 1);
        ui.Label(MakeBox(x, box.Top, ui.S(70), ui.S(24)), text, Align::Left, true, false, 12);
    }
    Box ruler = MakeBox(m_Lane.Left, box.Top, m_Lane.Width(), ui.S(26));
    if (ui.Drag(60, ruler) && ui.In.X != XOf(m_Document.Position))
        m_Document.Go((int)FrameAt(ui.In.X));
    if (!ui.In.Down)
        m_DragItem = -1;
    for (int i = 0; i < 5; i++)
    {
        Box from = Intersect(rows[i], old);
        ui.Limit(from);
        if (i == 0 || i >= 3)
            DrawClips(ui, rows[i], i ? i - 2 : 0);
        if (i == 1 || i == 2 || i == 4)
            DrawBlocks(ui, rows[i], i == 4 ? 2 : i - 1);
        if (ui.Pressed(rows[i]) && m_DragItem < 0)
        {
            int frame = (int)FrameAt(ui.In.X);
            m_Stage.Selected = -1;
            m_Document.Go(frame);
            ui.Again = true;
        }
    }
    ui.Limit(Intersect(m_Lane, old));
    if (m_DragItem >= 0 && m_DragItem < (int)edit.Now.Items.size() && ui.In.X != m_DragFrom)
    {
        Item &item = edit.Now.Items[(size_t)m_DragItem];
        int moved = (int)((ui.In.X - m_DragFrom) / m_PerFrame * edit.Now.Clips[(size_t)m_Document.CurrentClip()].Speed);
        int first = m_DragStart, last = m_DragEnd;
        if (m_DragPart == 0)
            moved = Clamp(moved, -m_DragStart, Max(0, edit.Frames() - m_DragEnd));
        if (m_DragPart != 2)
            first = Clamp(m_DragStart + moved, 0, m_DragPart ? m_DragEnd - 1 : edit.Frames() - 1);
        if (m_DragPart != 1)
            last = Clamp(m_DragEnd + moved, first + 1, edit.Frames());
        if (first != item.Start || last != item.End)
        {
            item.Start = first;
            item.End = last;
            edit.Changed();
            ui.Again = true;
        }
    }
    int head = XOf(m_Document.Position);
    ui.Fill(MakeBox(head - ui.S(1), box.Top + ui.S(18), ui.S(2), y - box.Top - ui.S(18)), Rgb(255, 255, 255));
    ui.Round(MakeBox(head - ui.S(6), box.Top + ui.S(12), ui.S(12), ui.S(10)), ui.S(3) * 1.0f, Rgb(255, 255, 255));
    ui.Limit(old);
}

bool Studio::Slide(UI &ui, int id, Box *row, int name, const wchar_t *shown, float value, float *changed)
{
    bool moved;

    *changed = value;
    moved = ui.Slider(id, MakeBox(row->Left, row->Top, row->Width(), ui.S(40)), Str(name), shown, *changed);
    row->Top += ui.S(43);
    if (moved && !m_Sliding)
    {
        m_Document.Edit.Mark();
        m_Sliding = ui.In.Down;
    }
    return moved;
}

bool Studio::Swatches(UI &ui, Box *row, uint32_t *color)
{
    static const Pixel choices[] = { 0xFFFFFFFFu, 0xFFE5342Bu, 0xFFFFC83Du, 0xFF4CC38Au, 0xFF6CB4EEu, 0xFFB48CF2u, 0xFF14171Du };
    int size = ui.S(26);
    bool changed = false;

    ui.Label(MakeBox(row->Left, row->Top, row->Width(), ui.S(24)), Str(IDS_COLOR));
    for (int i = 0; i < (int)ARRAYSIZE(choices); i++)
    {
        Box box = MakeBox(row->Left + i * (size + ui.S(6)), row->Top + ui.S(26), size, size);
        if (ui.Click(90 + i, box))
        {
            m_Document.Edit.Mark();
            *color = choices[i];
            changed = true;
        }
        ui.Round(box, ui.S(4) * 1.0f, choices[i]);
        ui.Frame(box, ui.S(4) * 1.0f, *color == choices[i] ? ui.S(2) * 1.0f : 1.0f, *color == choices[i] ? Colors.Accent : Colors.Line);
    }
    row->Top += ui.S(62);
    return changed;
}

void Studio::DrawItemPanel(UI &ui, Box row, Item &item)
{
    static const int titles[] = { IDS_ZOOM, IDS_TEXT, IDS_ARROW, IDS_BLUR, IDS_VOICE_NAME };
    Edit &edit = m_Document.Edit;
    wchar_t text[32];
    float value;

    ui.Label(MakeBox(row.Left, row.Top, row.Width(), ui.S(26)), Str(titles[(int)item.What]), Align::Left, false, true);
    row.Top += ui.S(26);
    if (!m_Document.Film.Picture)
    {
        FormatTime(text, ARRAYSIZE(text), Max(0, edit.FrameOf(item.Start)) / edit.Rate(), true);
        ui.Label(MakeBox(row.Left, row.Top, row.Width(), ui.S(24)), Str(IDS_START));
        ui.Label(MakeBox(row.Left, row.Top, row.Width(), ui.S(24)), text, Align::Right, true);
        StringCchPrintfW(text, ARRAYSIZE(text), L"%.1f s", (item.End - item.Start) / (double)edit.Rate());
        ui.Label(MakeBox(row.Left, row.Top + ui.S(24), row.Width(), ui.S(24)), Str(IDS_LENGTH));
        ui.Label(MakeBox(row.Left, row.Top + ui.S(24), row.Width(), ui.S(24)), text, Align::Right, true);
        row.Top += ui.S(52);
    }
    if (item.What == Kind::Zoom)
    {
        StringCchPrintfW(text, ARRAYSIZE(text), L"%d%%", (int)(item.Amount * 100 + 0.5f));
        if (Slide(ui, 80, &row, IDS_ZOOM, text, (item.Amount - 1) / 4, &value))
        {
            float middle = (item.X0 + item.X1) / 2, across = (item.Y0 + item.Y1) / 2, half;
            item.Amount = Max(1.05f, 1 + floorf(value * 80 + 0.5f) / 20);
            half = 0.5f / item.Amount;
            middle = Clamp(middle, half, 1 - half);
            across = Clamp(across, half, 1 - half);
            item.X0 = middle - half;
            item.X1 = middle + half;
            item.Y0 = across - half;
            item.Y1 = across + half;
            edit.Changed();
        }
    }
    else if (item.What == Kind::Text || item.What == Kind::Arrow)
    {
        float most = item.What == Kind::Text ? 0.25f : 0.05f, least = item.What == Kind::Text ? 0.02f : 0.003f;
        StringCchPrintfW(text, ARRAYSIZE(text), L"%d", (int)(item.Amount * m_Document.Film.Height + 0.5f));
        if (Slide(ui, 81, &row, IDS_SIZE, text, (item.Amount - least) / (most - least), &value))
        {
            item.Amount = least + value * (most - least);
            edit.Changed();
        }
        if (Swatches(ui, &row, &item.Color))
            edit.Changed();
        if (item.What == Kind::Text)
            ui.Label(MakeBox(row.Left, row.Top, row.Width(), ui.S(24)), Str(IDS_TYPE_HINT), Align::Left, true);
    }
    else if (item.What == Kind::Blur)
    {
        StringCchPrintfW(text, ARRAYSIZE(text), L"%d%%", (int)(item.Amount * 100 + 0.5f));
        if (Slide(ui, 82, &row, IDS_STRENGTH, text, item.Amount, &value))
        {
            item.Amount = Max(0.05f, value);
            edit.Changed();
        }
    }
}

void Studio::DrawCropPanel(UI &ui, Box row)
{
    static const struct { const wchar_t *Name; float Shape; } shapes[] =
    {
        { NULL, 0 }, { L"16:9", 16 / 9.0f }, { L"4:3", 4 / 3.0f }, { L"1:1", 1 }, { L"9:16", 9 / 16.0f }
    };
    Edit &edit = m_Document.Edit;
    float *crop = edit.Now.Crop, film = m_Document.Film.Width / (float)m_Document.Film.Height;
    wchar_t text[32];
    int width, height;

    ui.Label(MakeBox(row.Left, row.Top, row.Width(), ui.S(26)), Str(IDS_CROP), Align::Left, false, true);
    OutputSize(m_Document.Film, edit.Now, &width, &height);
    StringCchPrintfW(text, ARRAYSIZE(text), L"%d x %d", width, height);
    ui.Label(MakeBox(row.Left, row.Top, row.Width(), ui.S(26)), text, Align::Right, true);
    row.Top += ui.S(32);
    for (int i = 0; i < (int)ARRAYSIZE(shapes); i++)
    {
        Box box = i ? MakeBox(row.Left + (i - 1) * (row.Width() + ui.S(4)) / 4, row.Top + ui.S(36),
                              (row.Width() - 3 * ui.S(4)) / 4, ui.S(30)) : MakeBox(row.Left, row.Top, row.Width(), ui.S(30));
        if (!ui.Button(84 + i, box, Icon::None, i ? shapes[i].Name : Str(IDS_WHOLE_PICTURE)))
            continue;
        float wide = i ? Min(1.0f, shapes[i].Shape / film) : 1, high = i ? Min(1.0f, film / shapes[i].Shape) : 1;
        edit.Mark();
        crop[0] = (1 - wide) / 2;
        crop[1] = (1 - high) / 2;
        crop[2] = crop[0] + wide;
        crop[3] = crop[1] + high;
        edit.Changed();
    }
}

void Studio::DrawPanel(UI &ui, const Box &box)
{
    static const int joins[3] = { IDS_JOIN_CUT, IDS_JOIN_FADE, IDS_JOIN_SLIDE };
    Edit &edit = m_Document.Edit;
    int index = m_Document.CurrentClip();
    Clip &clip = edit.Now.Clips[(size_t)index];
    Box row = Inset(box, ui.S(10));
    wchar_t text[32];
    float value;
    bool on;

    if (!ui.In.Down)
        m_Sliding = false;
    if (m_Stage.Tool == Tool::Crop)
    {
        DrawCropPanel(ui, row);
        return;
    }
    if (m_Stage.Selected >= 0 && m_Stage.Selected < (int)edit.Now.Items.size())
    {
        DrawItemPanel(ui, row, edit.Now.Items[(size_t)m_Stage.Selected]);
        return;
    }
    if (m_Document.Film.Picture)
        return;
    StringCchPrintfW(text, ARRAYSIZE(text), Str(clip.Gap ? IDS_GAP_NUMBER : IDS_CLIP_NUMBER), index + 1);
    ui.Label(MakeBox(row.Left, row.Top, row.Width(), ui.S(24)), text, Align::Left, false, true);
    row.Top += ui.S(25);
    FormatTime(text, ARRAYSIZE(text), edit.StartOf(index) / edit.Rate(), true);
    ui.Label(MakeBox(row.Left, row.Top, row.Width(), ui.S(24)), Str(IDS_START));
    ui.Label(MakeBox(row.Left, row.Top, row.Width(), ui.S(24)), text, Align::Right, true);
    StringCchPrintfW(text, ARRAYSIZE(text), L"%.1f s", clip.Length() / (double)edit.Rate());
    ui.Label(MakeBox(row.Left, row.Top + ui.S(24), row.Width(), ui.S(24)), Str(IDS_LENGTH));
    ui.Label(MakeBox(row.Left, row.Top + ui.S(24), row.Width(), ui.S(24)), text, Align::Right, true);
    row.Top += ui.S(50);
    if (clip.Gap)
    {
        if (ui.Button(70, MakeBox(row.Left, row.Top, row.Width(), ui.S(32)), Icon::Restore, Str(IDS_RESTORE_PART)))
        {
            edit.Mark();
            edit.Restore(index);
        }
        if (ui.Button(71, MakeBox(row.Left, row.Top + ui.S(38), row.Width(), ui.S(32)), Icon::Close, Str(IDS_CLOSE_GAP)))
        {
            edit.Mark();
            edit.DropGap(index);
        }
        return;
    }
    StringCchPrintfW(text, ARRAYSIZE(text), L"%.3gx", clip.Speed);
    if (Slide(ui, 72, &row, IDS_SPEED, text, log2f(clip.Speed / 0.25f) / 5, &value))
    {
        float speed = 0.25f * powf(2, value * 5);
        speed = speed > 0.93f && speed < 1.07f ? 1 : floorf(speed * 20 + 0.5f) / 20;
        clip.Speed = Clamp(speed, 0.25f, 8.0f);
        edit.Changed();
    }
    StringCchPrintfW(text, ARRAYSIZE(text), L"%d%%", (int)(clip.Volume * 100 + 0.5f));
    if (Slide(ui, 73, &row, IDS_SOUND, text, clip.Volume, &value))
    {
        clip.Volume = value;
        clip.Muted = false;
        edit.Changed();
    }
    ui.Rule(MakeBox(row.Left, row.Top, row.Width(), 1));
    row.Top += ui.S(4);
    if (!m_Document.Film.Pointers.empty())
    {
        ui.Label(MakeBox(row.Left, row.Top, row.Width(), ui.S(26)), Str(IDS_PICTURE_OPTIONS), Align::Left, false, true);
        row.Top += ui.S(27);
        on = clip.Pointer;
        if (ui.Toggle(74, MakeBox(row.Left, row.Top, row.Width(), ui.S(26)), Str(IDS_POINTER_SHOWN), on))
        {
            edit.Mark();
            clip.Pointer = on;
            edit.Changed();
        }
        row.Top += ui.S(30);
        StringCchPrintfW(text, ARRAYSIZE(text), L"%d%%", (int)(clip.PointerSize * 100 + 0.5f));
        if (Slide(ui, 75, &row, IDS_POINTER_SIZE, text, (clip.PointerSize - 0.5f) / 2.5f, &value))
        {
            clip.PointerSize = floorf((0.5f + value * 2.5f) * 10 + 0.5f) / 10;
            edit.Changed();
        }
        on = clip.Marks;
        if (ui.Toggle(76, MakeBox(row.Left, row.Top, row.Width(), ui.S(26)), Str(IDS_CLICKS), on))
        {
            edit.Mark();
            clip.Marks = on;
            edit.Changed();
        }
        row.Top += ui.S(32);
        ui.Rule(MakeBox(row.Left, row.Top, row.Width(), 1));
        row.Top += ui.S(4);
    }
    if (index + 1 >= (int)edit.Now.Clips.size())
        return;
    ui.Label(MakeBox(row.Left, row.Top, row.Width(), ui.S(26)), Str(IDS_JOIN), Align::Left, false, true);
    int x = row.Left;
    for (int i = 0; i < 3; i++)
    {
        int width = ui.ButtonWidth(Icon::None, Str(joins[i]));
        if (ui.Button(77 + i, MakeBox(x, row.Top + ui.S(28), width, ui.S(30)), Icon::None, Str(joins[i]),
                      clip.Next == (Join)i ? Look::Chosen : Look::Panel))
        {
            edit.Mark();
            clip.Next = (Join)i;
            edit.Changed();
        }
        x += width + ui.S(4);
    }
}

void Studio::DrawEditor(UI &ui)
{
    bool picture = m_Document.Film.Picture;
    int top = ui.S(40), tools = ui.S(48), side = ui.S(260), actions = ui.S(36);
    int line = picture ? 0 : Clamp(m_Back.Height * 36 / 100, ui.S(210), ui.S(330));
    Box head = MakeBox(0, 0, m_Back.Width, top), foot = MakeBox(0, m_Back.Height - line, m_Back.Width, line);
    int middle = picture ? m_Back.Height : foot.Top - actions, transport = picture ? 0 : ui.S(40);
    Box stage = { tools, top, m_Back.Width - side, middle - transport };

    Keys(ui);
    if (!m_Document.IsOpen())
        return;
    m_Document.Position = Clamp(m_Document.Position, 0, Max(0, m_Document.LengthFrames() - 1));
    m_Document.Thumbs.Begin();
    m_Stage.Draw(ui, stage, m_Document);
    if (DrawSaved(ui, m_Document, (stage.Left + stage.Right) / 2, stage.Bottom - ui.S(8)))
        Later(DoFolder);
    DrawTop(ui, head);
    if (!m_Editing)
        return;
    ui.Rule(MakeBox(0, top - 1, m_Back.Width, 1));
    DrawTools(ui, MakeBox(0, top, tools, middle - top));
    ui.Rule(MakeBox(stage.Right, top, 1, middle - top));
    DrawPanel(ui, MakeBox(stage.Right, top, side, middle - top));
    if (!picture)
    {
        DrawTransport(ui, MakeBox(stage.Left, stage.Bottom, stage.Width(), transport));
        ui.Rule(MakeBox(0, middle, m_Back.Width, 1));
        DrawActions(ui, MakeBox(0, middle, m_Back.Width, actions));
        ui.Rule(MakeBox(0, foot.Top - 1, m_Back.Width, 1));
        m_Document.Position = Clamp(m_Document.Position, 0, Max(0, m_Document.LengthFrames() - 1));
        DrawTimeline(ui, foot);
    }
    m_Document.Thumbs.End();
}

void Studio::Draw(UI &ui)
{
    if (m_Editing)
        DrawEditor(ui);
    else
        DrawCapture(ui);
}

}
