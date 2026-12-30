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
#include <shlwapi.h>
#include <strsafe.h>
#include <windowsx.h>

namespace Capture
{

static const Pixel Blue = 0xFF1F4E7Eu, Purple = 0xFF41366Cu;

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
    m_DragEnd(0), m_DragClip(-1), m_DragSkip(0), m_TakeOrigin(0), m_TakeStart(0), m_Taking(false)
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

enum { DoFolder = 1, DoRegion, DoBegin, DoChoose, DoExport, DoSpeed, DoVoice, DoSilence, DoSettings, DoPick };
enum { PickJoin, PickSize, PickRate, PickShape };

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
        case DoSettings:
            Program->Menu(m_Window, m_Ui.PickBox, index != 0);
            break;
        case DoPick:
            Pick(index);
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
        ui.Round(tile, ui.S(3) * 1.0f, chosen ? Colors.Selected : ui.Hot == 100 + (int)i ? Colors.Hover : Colors.Field);
        Box picture = { tile.Left + ui.S(6), tile.Top + ui.S(6), tile.Right - ui.S(6), tile.Bottom - ui.S(32) };
        ui.Fill(picture, Colors.Deep);
        m_Lens.Tile(ui, i, picture);
        int name = Min(ui.Wide(m_Tiles[i].Name) + ui.S(6), tile.Width() - ui.S(20));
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

void Studio::DrawCapture(UI &ui)
{
    int top = ui.S(34), side = ui.S(224), pad = ui.S(10), right = m_Back.Width - side, size = ui.S(28), y = ui.S(3), x, width;
    bool region = Options.From == Source::Region && m_Chosen < 0;

    DrawMode(ui, MakeBox(pad, y, right, size));
    x = m_Back.Width - ui.S(6) - size;
    if (ui.Button(4, MakeBox(x, y, size, size), Icon::Settings, NULL, Look::Plain, true, Str(IDS_SETTINGS)))
    {
        ui.PickBox = MakeBox(x, y, size, size);
        Later(DoSettings);
    }
    width = ui.ButtonWidth(Icon::Open, Str(IDS_OPEN));
    x -= width + ui.S(4);
    if (ui.Button(3, MakeBox(x, y, width, size), Icon::Open, Str(IDS_OPEN), Look::Plain))
        Later(DoChoose);
    ui.Rule(MakeBox(0, top - 1, m_Back.Width, 1));
    ui.Rule(MakeBox(right, top, 1, m_Back.Height - top));

    y = top + ui.S(8);
    if (DrawSource(ui, 6, MakeBox(pad, y, ui.S(300), size), Options.From))
    {
        Options.Save();
        m_TileScroll = 0;
        LoadSources();
    }
    if (Options.From == Source::Region)
    {
        width = ui.ButtonWidth(Icon::Edit, Str(IDS_CHOOSE_REGION));
        if (ui.Button(9, MakeBox(right - pad - width, y, width, size), Icon::Edit, Str(IDS_CHOOSE_REGION), Look::Plain))
            Later(DoRegion);
    }
    y += size + ui.S(8);
    Box tiles = { pad, y, right - pad, y + Min(ui.S(184), (m_Back.Height - y) * 2 / 5) };
    DrawSources(ui, tiles);
    Box preview = { pad, tiles.Bottom + ui.S(8), right - pad, m_Back.Height - pad };
    ui.Fill(preview, Colors.Deep);
    m_Lens.Set(m_Tiles, m_Chosen, preview.Width(), preview.Height());
    if (m_Chosen >= 0)
        m_Lens.Preview(ui, preview);

    Box row = { right + pad, top + ui.S(6), m_Back.Width - pad, m_Back.Height };
    Asked asked = DrawRecorder(ui, &row, m_Meters, m_Chosen >= 0 || region);
    if (asked == Asked::Quality)
        Later(DoSettings, 1);
    else if (asked == Asked::Begin && region)
        Later(DoRegion);
    else if (asked == Asked::Begin)
        Later(DoBegin, m_Chosen);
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

void Studio::Duplicate()
{
    Edit &edit = m_Document.Edit;
    std::vector<Item> &items = edit.Now.Items;
    std::vector<Clip> &clips = edit.Now.Clips;
    int clip = m_Document.CurrentClip();

    if (m_Stage.Selected >= 0 && m_Stage.Selected < (int)items.size())
    {
        Item item = items[(size_t)m_Stage.Selected];
        if (item.What != Kind::Voice)
        {
            float x = Min(0.03f, 1 - Max(item.X0, item.X1)), y = Min(0.03f, 1 - Max(item.Y0, item.Y1));
            item.X0 += x;
            item.X1 += x;
            item.Y0 += y;
            item.Y1 += y;
        }
        edit.Mark();
        items.push_back(item);
        m_Stage.Selected = (int)items.size() - 1;
    }
    else if (!m_Document.Film.Picture)
    {
        Clip copy = clips[(size_t)clip];
        edit.Mark();
        clips[(size_t)clip].Next = Join::Cut;
        clips.insert(clips.begin() + clip + 1, copy);
        m_Document.Go(edit.StartOf(clip + 1));
    }
    else
        return;
    edit.Changed();
}

void Studio::Freeze()
{
    int at;

    m_Document.Edit.Mark();
    at = m_Document.Edit.Freeze(m_Document.Position, 2);
    if (at >= 0)
        m_Document.Go(m_Document.Edit.StartOf(at));
}

void Studio::Jump(int by)
{
    int clip = m_Document.CurrentClip(), start = m_Document.Edit.StartOf(clip);

    if (by > 0)
        m_Document.Go(m_Document.Edit.StartOf(clip + 1));
    else
        m_Document.Go(m_Document.Position > start ? start : m_Document.Edit.StartOf(Max(0, clip - 1)));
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
    static const wchar_t names[][32] = { L"0.25x", L"0.5x", L"1x", L"1.5x", L"2x", L"4x", L"8x" };
    static const float speeds[] = { 0.25f, 0.5f, 1, 1.5f, 2, 4, 8 };
    Edit &edit = m_Document.Edit;
    const Clip &clip = edit.Now.Clips[(size_t)m_Document.CurrentClip()];
    float speed = clip.Speed;
    int now = 0;

    if (clip.Still())
        return;
    while (now < (int)ARRAYSIZE(speeds) && speeds[now] != speed)
        now++;
    now = Choose(names, ARRAYSIZE(speeds), now);
    if (now < 0)
        return;
    edit.Mark();
    m_Document.SetSpeed(speeds[now]);
}

static const int Shapes[] = { IDS_ARROW, IDS_LINE, IDS_BOX, IDS_MARKER };
static const int Sizes[] = { 100, 75, 50, 25 }, Rates[] = { 0, 30, 15, 10, 5 };

void Studio::Pick(int what)
{
    Edit &edit = m_Document.Edit;
    size_t clip = (size_t)m_Document.CurrentClip();
    wchar_t names[5][32];
    int values[5], count = 0, now = -1, width, height, chosen;
    Cut cut = edit.Now;

    if (what == PickJoin)
    {
        for (; count < 3; count++)
            StringCchCopyW(names[count], ARRAYSIZE(names[count]), Str(IDS_JOIN_CUT + count));
        now = (int)cut.Clips[clip].Next;
    }
    else if (what == PickShape)
    {
        if (m_Stage.Selected < 0 || m_Stage.Selected >= (int)cut.Items.size())
            return;
        for (; count < 4; count++)
            StringCchCopyW(names[count], ARRAYSIZE(names[count]), Str(Shapes[count]));
        now = (int)cut.Items[(size_t)m_Stage.Selected].Form;
    }
    else if (what == PickSize)
    {
        for (int size : Sizes)
        {
            now = size == edit.Now.Saved.Size ? count : now;
            cut.Saved.Size = values[count] = size;
            OutputSize(m_Document.Film, cut, &width, &height);
            StringCchPrintfW(names[count++], ARRAYSIZE(names[0]), L"%d x %d", width, height);
        }
    }
    else
    {
        for (int rate : Rates)
        {
            if (rate >= m_Document.Film.Rate)
                continue;
            now = rate == edit.Now.Saved.Rate ? count : now;
            cut.Saved.Rate = values[count] = rate;
            StringCchPrintfW(names[count++], ARRAYSIZE(names[0]), Str(IDS_PER_SECOND), (int)(OutputRate(m_Document.Film, cut) + 0.5f));
        }
    }
    chosen = Choose(names, count, now);
    if (chosen < 0)
        return;
    edit.Mark();
    if (what == PickJoin)
        edit.Now.Clips[clip].Next = (Join)chosen;
    else if (what == PickShape)
        edit.Now.Items[(size_t)m_Stage.Selected].Form = m_Stage.Form = (Figure)chosen;
    else
        (what == PickSize ? edit.Now.Saved.Size : edit.Now.Saved.Rate) = values[chosen];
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
        if (m_Document.Position >= m_Document.LengthFrames() - 1)
            m_Document.Go(0);
        m_TakeStart = m_Document.Position;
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
    int source = edit.At(m_TakeStart).Source;
    Item item = MakeItem(Kind::Voice, source, source + Min(frames, m_Document.LengthFrames() - m_TakeStart));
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
    info.lpstrFilter = picture ? L"PNG\0*.png\0" : L"MP4\0*.mp4\0PNG\0*.png\0";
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
    if (info.nFilterIndex == 2 && !PathRenameExtensionW(path, L".png"))
        return;
    m_Document.Export(path, info.nFilterIndex == 2);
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
        else if (key == 'D')
            Duplicate();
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
    else if (m_Document.Film.Picture)
        return;
    else if (key == VK_UP || key == VK_DOWN)
        Jump(key == VK_UP ? -1 : 1);
    else if (key == 'S')
        SplitHere();
    else if (key == 'F')
        Freeze();
    else if (key == 'M' && !edit.Now.Clips[(size_t)m_Document.CurrentClip()].Still())
    {
        edit.Mark();
        edit.Now.Clips[(size_t)m_Document.CurrentClip()].Muted ^= true;
        edit.Changed();
    }
}

void Studio::DrawTop(UI &ui, const Box &box)
{
    const struct { Icon Picture; int Name; } more[] =
    {
        { Icon::Open, IDS_OPEN }, { Icon::Copy, m_Document.Film.Picture ? IDS_COPY : IDS_COPY_FRAME }, { Icon::Video, IDS_NEW_RECORDING }
    };
    Edit &edit = m_Document.Edit;
    int size = ui.S(28), y = box.Top + ui.S(3), width = ui.S(150), right = box.Right - ui.S(6);

    if (ui.Button(1, MakeBox(ui.S(4), y, size, size), Icon::Undo, NULL, Look::Plain, edit.CanUndo(), Str(IDS_UNDO)))
        edit.Undo();
    if (ui.Button(2, MakeBox(ui.S(4) + size, y, size, size), Icon::Redo, NULL, Look::Plain, edit.CanRedo(), Str(IDS_REDO)))
        edit.Redo();
    if (m_Document.Exporter.Running())
        DrawProgress(ui, m_Document, MakeBox(right - width, y, width, size));
    else
    {
        width = ui.ButtonWidth(Icon::Export, Str(IDS_EXPORT));
        if (ui.Button(4, MakeBox(right - width, y, width, size), Icon::Export, Str(IDS_EXPORT), Look::Primary))
            Later(DoExport);
    }
    right -= width;
    for (int i = 0; i < 3; i++)
    {
        width = ui.ButtonWidth(more[i].Picture, Str(more[i].Name));
        right -= width + ui.S(4);
        if (!ui.Button(5 + i, MakeBox(right, y, width, size), more[i].Picture, Str(more[i].Name), Look::Plain,
                       !m_Document.Exporter.Running()))
            continue;
        if (i == 0)
            Later(DoChoose);
        else if (i == 1)
            m_Document.CopyFrame();
        else
        {
            m_Document.Close();
            SetEditing(false);
            return;
        }
    }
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
    int size = ui.S(28), y = box.Top + ui.S(4), x = box.Left + ui.S(4);

    for (size_t i = 0; i < ARRAYSIZE(tools); i++)
    {
        bool chosen = tools[i].What == m_Stage.Tool || (tools[i].What == Tool::Voice && m_Taking);
        if (m_Document.Film.Picture && !tools[i].Photo)
            continue;
        if (tools[i].What == Tool::Zoom || tools[i].What == Tool::Voice)
        {
            ui.Rule(MakeBox(x, y + ui.S(2), size, 1));
            y += ui.S(7);
        }
        if (ui.Button(20 + (int)i, MakeBox(x, y, size, size), tools[i].Picture, NULL,
                      m_Taking && tools[i].What == Tool::Voice ? Look::Danger : chosen ? Look::Chosen : Look::Plain, true,
                      Str(m_Taking && tools[i].What == Tool::Voice ? IDS_VOICE_STOP : tools[i].Name)))
        {
            if (tools[i].What == Tool::Speed)
            {
                ui.PickBox = MakeBox(x + size, y, 0, 0);
                Later(DoSpeed);
            }
            else if (tools[i].What == Tool::Voice)
                Later(DoVoice);
            else
            {
                m_Stage.Tool = tools[i].What;
                if (tools[i].What != Tool::Select)
                    m_Stage.Selected = -1;
            }
        }
        y += size + ui.S(2);
    }
}

void Studio::DrawTransport(UI &ui, const Box &box)
{
    static const Icon icons[5] = { Icon::First, Icon::Back, Icon::Play, Icon::Forward, Icon::Last };
    static const int names[5] = { IDS_FIRST, IDS_FRAME_BACK, IDS_PLAY, IDS_FRAME_ON, IDS_LAST };
    bool playing = m_Document.Player.Playing();
    int size = ui.S(28), x = (box.Left + box.Right - 5 * size - ui.S(110)) / 2, y = box.Top + (box.Height() - size) / 2, width;
    wchar_t text[32];

    for (int i = 0; i < 5; i++, x += size + ui.S(4))
    {
        bool play = i == 2;
        if (!ui.Button(30 + i, MakeBox(x, y, size, size), play && playing ? Icon::Pause : icons[i], NULL,
                       Look::Plain, true, Str(play && playing ? IDS_PAUSE : names[i])))
            continue;
        if (play)
            m_Document.Play();
        else if (i == 0 || i == 4)
            m_Document.Go(i ? m_Document.LengthFrames() - 1 : 0);
        else
            m_Document.Step(i == 1 ? -1 : 1);
    }
    FormatTime(text, ARRAYSIZE(text), m_Document.Position / m_Document.Edit.Rate(), true);
    width = ui.Wide(text, true);
    ui.Label(MakeBox(x + ui.S(6), y, width, size), text, Align::Left, false, true);
    StringCchCopyW(text, ARRAYSIZE(text), L" / ");
    FormatTime(text + 3, ARRAYSIZE(text) - 3, m_Document.LengthFrames() / m_Document.Edit.Rate(), true);
    ui.Label(MakeBox(x + ui.S(6) + width, y, ui.S(80), size), text, Align::Left, true);
}

void Studio::DrawActions(UI &ui, const Box &box)
{
    static const Icon icons[5] = { Icon::Split, Icon::Copy, Icon::Pause, Icon::Delete, Icon::Mute };
    static const int names[5] = { IDS_SPLIT, IDS_DUPLICATE, IDS_FREEZE, IDS_DELETE, IDS_NO_SILENCE_ACTION };
    int row = ui.S(28), y = box.Top + (box.Height() - row) / 2, x = box.Left + ui.S(4);
    const Capture::Film &film = m_Document.Film;

    for (int i = 0; i < 5; i++)
    {
        int width = ui.ButtonWidth(icons[i], Str(names[i]));
        bool enabled = i < 2 || (i == 2 && !m_Document.Edit.Now.Clips[(size_t)m_Document.CurrentClip()].Gap) ||
                       (i == 3 && (m_Stage.Selected >= 0 || m_Document.Edit.Now.Clips.size() > 1)) ||
                       (i == 4 && film.SoundDone && (film.Tracks[0].Count() || film.Tracks[1].Count()));
        if (ui.Button(100 + i, MakeBox(x, y, width, row), icons[i], Str(names[i]), Look::Plain, enabled))
            i == 0 ? SplitHere() : i == 1 ? Duplicate() : i == 2 ? Freeze() : i == 3 ? DeleteSelected() : Later(DoSilence);
        x += width + ui.S(4);
    }
    x = box.Right - ui.S(8) - row;
    if (ui.Button(45, MakeBox(x, y, row, row), Icon::ZoomIn, NULL, Look::Plain, true, Str(IDS_CLOSER)))
        m_Zoom = Min(1.0f, m_Zoom + 0.1f);
    x -= ui.S(126);
    ui.Track(46, MakeBox(x, y, ui.S(120), row), m_Zoom);
    x -= row + ui.S(4);
    if (ui.Button(47, MakeBox(x, y, row, row), Icon::ZoomOut, NULL, Look::Plain, true, Str(IDS_FARTHER)))
        m_Zoom = Max(0.0f, m_Zoom - 0.1f);
}

void Studio::DrawClips(UI &ui, const Box &row, int kind)
{
    Edit &edit = m_Document.Edit;
    int start = 0, current = m_Document.CurrentClip(), count = (int)edit.Now.Clips.size(), edge = ui.S(6);
    Pixel color = kind == 1 ? Colors.Accent : Green;
    bool quiet = kind && edit.Now.Quiet[kind - 1];

    if (kind && m_Document.Film.SoundDone && !m_Document.Film.Tracks[kind - 1].Count())
        return;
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
                ui.Label(box, Str(IDS_GAP), Align::Center, true);
            continue;
        }
        if (kind)
        {
            ui.Round(box, ui.S(3) * 1.0f, Mix(Colors.Base, color, quiet || clip.Muted ? 0.06f : 0.18f));
            const Sound &track = m_Document.Film.Tracks[kind - 1];
            DrawWave(ui, Inset(box, 1), track.Peaks, track.PeakCount(), from, to, quiet || clip.Muted ? Colors.Faint : color);
            ui.Frame(box, ui.S(3) * 1.0f, 1, Mix(Colors.Base, color, quiet || clip.Muted ? 0.2f : 0.5f));
            continue;
        }
        DrawStrip(ui, box, m_Document, clip.Start, clip.End, Max(8, row.Height() * m_Document.Film.Width / m_Document.Film.Height));
        ui.Frame(box, ui.S(3) * 1.0f, i == current ? ui.S(2) * 1.0f : 1.0f, i == current ? Colors.Accent : Colors.Line);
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
        if (box.Width() > 4 * edge && m_DragPart && !clip.Still())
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
    std::vector<Item> items = m_Document.Edit.Now.Items;
    int count = 1, skipped;

    for (Item &item : items)
    {
        if (item.What == Kind::Voice && !m_Document.Edit.VoiceAt(item, &item.Start, &item.End, &skipped))
            item.Start = item.End;
    }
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
    Pixel color = kind == 0 ? Blue : kind == 1 ? Purple : Rgb(36, 96, 60);
    std::vector<int> lanes;
    int edge = ui.S(5), count = Lanes(kind, &lanes);
    wchar_t text[64];

    for (int i = 0; i < (int)edit.Now.Items.size(); i++)
    {
        const Item &item = edit.Now.Items[(size_t)i];
        int start = 0, first, last, skipped;
        if (KindRow(item.What) != kind)
            continue;
        if (item.What == Kind::Zoom)
            StringCchPrintfW(text, ARRAYSIZE(text), L"%d%%", (int)(item.Amount * 100 + 0.5f));
        else
            StringCchCopyW(text, ARRAYSIZE(text), item.What == Kind::Text ? item.Text :
                                                        Str(item.What == Kind::Arrow ? Shapes[(int)item.Form] : names[(int)item.What]));
        auto block = [&](double from, double to)
        {
            Box box = { XOf(from), row.Top + row.Height() * lanes[(size_t)i] / count + ui.S(1),
                        XOf(to), row.Top + row.Height() * (lanes[(size_t)i] + 1) / count - ui.S(1) };
            box.Right = Max(box.Right, box.Left + ui.S(6));
            ui.Round(box, ui.S(3) * 1.0f, color, kind == 2 ? 0.85f : 1);
            if (i == m_Stage.Selected)
                ui.Frame(box, ui.S(3) * 1.0f, 1, Rgb(255, 255, 255));
            if (kind == 2)
            {
                std::vector<uint8_t> wave = WaveOf(m_Document.Voices[(size_t)item.Sound]);
                double start = item.X0 + skipped / edit.Rate();
                DrawWave(ui, Inset(box, 1), wave, (int)wave.size(), start, start + (to - from) / edit.Rate(), Green);
            }
            Box label = { Max(box.Left, row.Left) + ui.S(6), box.Top, box.Right - ui.S(2), box.Bottom };
            if (label.Width() > ui.S(12))
                ui.Label(label, text);
            if (!ui.Pressed(box))
                return;
            m_Stage.Selected = m_DragItem = i;
            m_Stage.Tool = Tool::Select;
            m_DragClip = -1;
            m_DragFrom = ui.In.X;
            m_DragStart = kind == 2 ? first : item.Start;
            m_DragEnd = kind == 2 ? last : item.End;
            m_DragSkip = kind == 2 ? item.X0 + skipped / edit.Rate() : 0;
            m_DragPart = ui.In.X < box.Left + edge ? 1 : ui.In.X >= box.Right - edge ? 2 : 0;
            edit.Mark();
            if (m_Document.Position < from || m_Document.Position >= to)
                m_Document.Go((int)ceil(from));
            ui.Again = true;
        };
        if (kind == 2)
        {
            if (edit.VoiceAt(item, &first, &last, &skipped))
                block(first, last);
            continue;
        }
        for (const Clip &clip : edit.Now.Clips)
        {
            int from = Max(item.Start, clip.Start), to = Min(item.End, clip.End), begin = start;
            start += clip.Length();
            if (!clip.Gap && from < to)
                block(begin + (from - clip.Start) / clip.Speed, begin + (to - clip.Start) / clip.Speed);
        }
    }
}

void Studio::DragVoice(Item &item, int x)
{
    Edit &edit = m_Document.Edit;
    int moved = (int)((x - m_DragFrom) / m_PerFrame), start = m_DragStart, end = m_DragEnd;
    int held = (int)((m_Document.Voices[(size_t)item.Sound].size() / 2 / (float)SoundRate - m_DragSkip) * edit.Rate());
    Item next = item;

    if (m_DragPart == 2)
        end = Clamp(end + moved, start + 1, Max(end, Min(edit.Length(), start + held)));
    else
        start = Clamp(start + moved, m_DragPart ? Max(0, start - (int)(m_DragSkip * edit.Rate())) : 0,
                      m_DragPart ? end - 1 : edit.Length() - 1);
    next.Start = edit.At(start).Source;
    next.End = next.Start + end - (m_DragPart ? start : m_DragStart);
    next.X0 = m_DragSkip + (m_DragPart == 1 ? (start - m_DragStart) / edit.Rate() : 0);
    if (next.Start != item.Start || next.End != item.End || next.X0 != item.X0)
    {
        item = next;
        edit.Changed();
    }
}

int Studio::Rows(UI &ui, int *heights) const
{
    std::vector<int> lanes;
    int total = ui.S(24 + 4);

    heights[0] = ui.S(44);
    heights[1] = ui.S(18.0f * Lanes(0, &lanes));
    heights[2] = ui.S(18.0f * Lanes(1, &lanes));
    heights[3] = heights[4] = ui.S(26);
    for (int i = 0; i < 5; i++)
        total += heights[i] + ui.S(4);
    return total;
}

void Studio::DrawTimeline(UI &ui, const Box &box)
{
    static const Icon icons[5] = { Icon::Screen, Icon::ZoomIn, Icon::Text, Icon::Sound, Icon::Mic };
    static const int names[5] = { IDS_SCREEN, IDS_ZOOM, IDS_TEXT, IDS_SOUND, IDS_VOICE_NAME };
    Edit &edit = m_Document.Edit;
    int column = ui.S(96), y = box.Top + ui.S(24), length = m_Document.LengthFrames(), heights[5];
    double fit, step;
    wchar_t text[32];
    Box old = ui.Clip(), rows[5];

    Rows(ui, heights);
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
        rows[i] = MakeBox(m_Lane.Left, y, m_Lane.Width(), heights[i]);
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
        ui.Glyph(quiet ? Icon::Mute : icons[i], MakeBox(label.Left + ui.S(4), y, ui.S(18), label.Height()), ui.S(18) * 1.0f,
                 Colors.Faint);
        ui.Label(MakeBox(label.Left + ui.S(30), y, label.Width() - ui.S(30), label.Height()), Str(names[i]), Align::Left, quiet);
        ui.Fill(rows[i], Colors.Deep);
        y += rows[i].Height() + ui.S(4);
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
        if (x + ui.Wide(text) <= m_Lane.Right)
            ui.Label(MakeBox(x, box.Top, ui.S(70), ui.S(20)), text, Align::Left, true);
    }
    Box ruler = MakeBox(m_Lane.Left, box.Top, m_Lane.Width(), ui.S(24));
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
    if (m_DragItem >= 0 && m_DragItem < (int)edit.Now.Items.size() && ui.In.X != m_DragFrom &&
        edit.Now.Items[(size_t)m_DragItem].What == Kind::Voice)
    {
        DragVoice(edit.Now.Items[(size_t)m_DragItem], ui.In.X);
        ui.Again = true;
    }
    else if (m_DragItem >= 0 && m_DragItem < (int)edit.Now.Items.size() && ui.In.X != m_DragFrom)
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

void Studio::Head(UI &ui, Box *row, const wchar_t *title, const wchar_t *shown)
{
    Box line = MakeBox(row->Left, row->Top, row->Width(), ui.S(26));

    ui.Label(line, title, Align::Left, false, true);
    if (shown)
        ui.Label(line, shown, Align::Right, true);
    row->Top += line.Height();
}

void Studio::Part(UI &ui, Box *row)
{
    row->Top += ui.S(8);
    ui.Rule(MakeBox(row->Left - ui.S(10), row->Top, row->Width() + ui.S(20), 1));
    row->Top += ui.S(6);
}

bool Studio::Check(UI &ui, int id, Box *row, int name, bool *value)
{
    bool on = *value, changed = ui.Toggle(id, MakeBox(row->Left, row->Top, row->Width(), ui.S(24)), Str(name), on);

    row->Top += ui.S(24);
    if (!changed)
        return false;
    m_Document.Edit.Mark();
    *value = on;
    m_Document.Edit.Changed();
    return true;
}

void Studio::PickRow(UI &ui, Box *row, int name, const wchar_t *shown, int what)
{
    if (ui.Pick(64 + what, MakeBox(row->Left, row->Top, row->Width(), ui.S(24)), Str(name), shown))
        Later(DoPick, what);
    row->Top += ui.S(24);
}

bool Studio::Slide(UI &ui, int id, Box *row, int name, const wchar_t *shown, float value, float *changed)
{
    bool moved;

    *changed = value;
    moved = ui.Slider(id, MakeBox(row->Left, row->Top, row->Width(), ui.S(24)), Str(name), shown, *changed);
    row->Top += ui.S(24);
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
    int size = ui.S(20);
    bool changed = false;

    ui.Label(MakeBox(row->Left, row->Top, row->Width(), ui.S(24)), Str(IDS_COLOR), Align::Left, true);
    for (int i = 0; i < (int)ARRAYSIZE(choices); i++)
    {
        Box box = MakeBox(row->Left + i * (size + ui.S(6)), row->Top + ui.S(24), size, size);
        if (ui.Click(90 + i, box))
        {
            m_Document.Edit.Mark();
            *color = choices[i];
            changed = true;
        }
        ui.Round(box, ui.S(3) * 1.0f, choices[i]);
        ui.Frame(box, ui.S(3) * 1.0f, *color == choices[i] ? ui.S(2) * 1.0f : 1.0f, *color == choices[i] ? Colors.Accent : Colors.Line);
    }
    row->Top += ui.S(52);
    return changed;
}

void Studio::DrawItemPanel(UI &ui, Box row, Item &item)
{
    static const int titles[] = { IDS_ZOOM, IDS_TEXT, IDS_ARROW, IDS_BLUR, IDS_VOICE_NAME };
    Edit &edit = m_Document.Edit;
    wchar_t text[32];
    float value;

    FormatTime(text, ARRAYSIZE(text), (item.End - item.Start) / (double)edit.Rate(), true);
    Head(ui, &row, Str(item.What == Kind::Arrow ? Shapes[(int)item.Form] : titles[(int)item.What]), m_Document.Film.Picture ? NULL : text);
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
        if (item.What == Kind::Arrow)
            PickRow(ui, &row, IDS_SHAPE, Str(Shapes[(int)item.Form]), PickShape);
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
    else if (item.What == Kind::Voice)
    {
        StringCchPrintfW(text, ARRAYSIZE(text), L"%d%%", (int)(item.Amount * 100 + 0.5f));
        if (Slide(ui, 83, &row, IDS_SOUND, text, item.Amount / 2, &value))
        {
            item.Amount = Max(0.01f, value * 2);
            edit.Changed();
        }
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

    OutputSize(m_Document.Film, edit.Now, &width, &height);
    StringCchPrintfW(text, ARRAYSIZE(text), L"%d x %d", width, height);
    Head(ui, &row, Str(IDS_CROP), text);
    for (int i = 0; i < (int)ARRAYSIZE(shapes); i++)
    {
        Box box = i ? MakeBox(row.Left + (i - 1) * (row.Width() + ui.S(4)) / 4, row.Top + ui.S(32),
                              (row.Width() - 3 * ui.S(4)) / 4, ui.S(28)) : MakeBox(row.Left, row.Top, row.Width(), ui.S(28));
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
    Edit &edit = m_Document.Edit;
    int index = m_Document.CurrentClip(), width, height;
    Clip &clip = edit.Now.Clips[(size_t)index];
    Box row = { box.Left + ui.S(10), box.Top + ui.S(4), box.Right - ui.S(10), box.Bottom };
    wchar_t text[32], shown[32];
    float value;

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
    if (!m_Document.Film.Picture)
    {
        StringCchPrintfW(text, ARRAYSIZE(text), Str(clip.Gap ? IDS_GAP_NUMBER : IDS_CLIP_NUMBER), index + 1);
        FormatTime(shown, ARRAYSIZE(shown), clip.Length() / (double)edit.Rate(), true);
        Head(ui, &row, text, shown);
        if (clip.Gap)
        {
            if (ui.Button(70, MakeBox(row.Left, row.Top, row.Width(), ui.S(28)), Icon::Restore, Str(IDS_RESTORE_PART)))
            {
                edit.Mark();
                edit.Restore(index);
            }
            if (ui.Button(71, MakeBox(row.Left, row.Top + ui.S(32), row.Width(), ui.S(28)), Icon::Close, Str(IDS_CLOSE_GAP)))
                DeleteSelected();
            return;
        }
        if (clip.Still())
        {
            float seconds = 1 / (clip.Speed * edit.Rate());
            StringCchPrintfW(text, ARRAYSIZE(text), L"%.1f s", seconds);
            if (Slide(ui, 72, &row, IDS_LENGTH, text, (seconds - 0.5f) / 9.5f, &value))
                m_Document.SetSpeed(1 / (floorf((0.5f + value * 9.5f) * 10 + 0.5f) / 10 * edit.Rate()));
            if (index + 1 < (int)edit.Now.Clips.size())
                PickRow(ui, &row, IDS_JOIN, Str(IDS_JOIN_CUT + (int)clip.Next), PickJoin);
            return;
        }
        StringCchPrintfW(text, ARRAYSIZE(text), L"%.3gx", clip.Speed);
        if (Slide(ui, 72, &row, IDS_SPEED, text, log2f(clip.Speed / 0.25f) / 5, &value))
        {
            float speed = 0.25f * powf(2, value * 5);
            speed = speed > 0.93f && speed < 1.07f ? 1 : floorf(speed * 20 + 0.5f) / 20;
            m_Document.SetSpeed(Clamp(speed, 0.25f, 8.0f));
        }
        StringCchPrintfW(text, ARRAYSIZE(text), L"%d%%", (int)(clip.Volume * 100 + 0.5f));
        if (Slide(ui, 73, &row, IDS_SOUND, text, clip.Volume, &value))
        {
            clip.Volume = value;
            clip.Muted = false;
            edit.Changed();
        }
        if (index + 1 < (int)edit.Now.Clips.size())
            PickRow(ui, &row, IDS_JOIN, Str(IDS_JOIN_CUT + (int)clip.Next), PickJoin);
        Part(ui, &row);
        if (!m_Document.Film.Pointers.empty())
        {
            Head(ui, &row, Str(IDS_POINTER), NULL);
            Check(ui, 74, &row, IDS_POINTER_SHOWN, &clip.Pointer);
            StringCchPrintfW(text, ARRAYSIZE(text), L"%d%%", (int)(clip.PointerSize * 100 + 0.5f));
            if (Slide(ui, 75, &row, IDS_SIZE, text, (clip.PointerSize - 0.5f) / 2.5f, &value))
            {
                clip.PointerSize = floorf((0.5f + value * 2.5f) * 10 + 0.5f) / 10;
                edit.Changed();
            }
            Check(ui, 76, &row, IDS_CLICKS, &clip.Marks);
            if (!m_Document.Film.Keys.empty())
                Check(ui, 77, &row, IDS_KEYS, &clip.Keys);
            Part(ui, &row);
        }
    }
    Head(ui, &row, Str(IDS_SAVED_PICTURE), NULL);
    OutputSize(m_Document.Film, edit.Now, &width, &height);
    StringCchPrintfW(text, ARRAYSIZE(text), L"%d x %d", width, height);
    PickRow(ui, &row, IDS_SIZE, text, PickSize);
    if (m_Document.Film.Picture)
        return;
    StringCchPrintfW(text, ARRAYSIZE(text), Str(IDS_PER_SECOND), (int)(OutputRate(m_Document.Film, edit.Now) + 0.5f));
    PickRow(ui, &row, IDS_FRAMES, text, PickRate);
    Check(ui, 105, &row, IDS_FADE_IN, &edit.Now.Fade[0]);
    Check(ui, 106, &row, IDS_FADE_OUT, &edit.Now.Fade[1]);
}

void Studio::DrawEditor(UI &ui)
{
    bool picture = m_Document.Film.Picture;
    int top = ui.S(34), tools = ui.S(36), side = ui.S(224), actions = ui.S(34), heights[5];
    int line = picture ? 0 : Rows(ui, heights);
    Box head = MakeBox(0, 0, m_Back.Width, top), foot = MakeBox(0, m_Back.Height - line, m_Back.Width, line);
    int middle = picture ? m_Back.Height : foot.Top - actions, transport = picture ? 0 : ui.S(36);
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
    ui.Rule(MakeBox(tools, top, 1, middle - top));
    ui.Rule(MakeBox(stage.Right, top, 1, middle - top));
    DrawPanel(ui, MakeBox(stage.Right, top, side, middle - top));
    if (!picture)
    {
        DrawTransport(ui, MakeBox(stage.Left, stage.Bottom, stage.Width(), transport));
        ui.Rule(MakeBox(0, middle, m_Back.Width, 1));
        DrawActions(ui, MakeBox(0, middle, m_Back.Width, actions));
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
