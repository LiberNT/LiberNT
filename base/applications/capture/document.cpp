/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A film being edited, its preview and its strips
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "app.h"

#include <assert.h>
#include <math.h>
#include <shlobj.h>
#include <strsafe.h>

namespace Capture
{

static const int MaxFrames = 1 << 24;

Document::Document(bool skipGaps) : Position(0), m_Window(NULL), m_Skip(skipGaps), m_CopyAfter(false),
    m_ViewVersion(-1), m_ShownVersion(-1), m_ShownFrame(-1), m_ShownWidth(0), m_ShownHeight(0), m_ViewWhole(false)
{
    Saved[0] = 0;
}

bool Document::Open(const wchar_t *path, HWND window)
{
    Close();
    m_Window = window;
    if (!Film.Open(path))
    {
        Film.Close();
        return false;
    }
    Edit.Open(Film.Frames, Film.Rate);
    Recall();
    Position = 0;
    m_ShownVersion = m_ViewVersion = -1;
    Saved[0] = 0;
    return Player.Open(Film, window, WM_PLAYER) && Thumbs.Open(Film, window, WM_THUMBS);
}

void Document::Close()
{
    Player.Close();
    Thumbs.Close();
    if (Film.Frames)
        Keep();
    Film.Close();
    Voices.clear();
}

static const DWORD StoreMagic = '4tdE';

bool Document::StorePath(wchar_t *path) const
{
    WIN32_FILE_ATTRIBUTE_DATA data;
    ULONGLONG hash = 14695981039346656037ULL;
    PWSTR folder = NULL;
    HRESULT hr;

    if (!GetFileAttributesExW(Film.Path, GetFileExInfoStandard, &data) ||
        FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, NULL, &folder)))
        return false;
    for (const wchar_t *c = Film.Path; *c; c++)
        hash = (hash ^ (ULONGLONG)towlower(*c)) * 1099511628211ULL;
    hash = (hash ^ data.nFileSizeLow) * 1099511628211ULL;
    hash = (hash ^ data.ftLastWriteTime.dwLowDateTime) * 1099511628211ULL;
    hr = StringCchPrintfW(path, MAX_PATH, L"%s\\LiberNT\\Capture", folder);
    CoTaskMemFree(folder);
    if (FAILED(hr))
        return false;
    SHCreateDirectoryExW(NULL, path, NULL);
    return SUCCEEDED(StringCchPrintfW(path + wcslen(path), MAX_PATH - wcslen(path), L"\\%016I64x.edit", hash));
}

template <class T> static bool Put(HANDLE file, const T *data, size_t count)
{
    DWORD done, size = (DWORD)(count * sizeof(T));

    return !size || (WriteFile(file, data, size, &done, NULL) && done == size);
}

template <class T> static bool Take(HANDLE file, T *data, size_t count)
{
    DWORD done, size = (DWORD)(count * sizeof(T));

    return !size || (ReadFile(file, data, size, &done, NULL) && done == size);
}

void Document::Keep()
{
    wchar_t path[MAX_PATH];
    HANDLE file;
    DWORD head[4] = { StoreMagic, (DWORD)Edit.Now.Clips.size(), (DWORD)Edit.Now.Items.size(), (DWORD)Voices.size() };
    bool good;

    if (!StorePath(path) || (!Edit.Touched() && GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES))
        return;
    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return;
    good = Put(file, head, 4) && Put(file, Edit.Now.Crop, 4) && Put(file, Edit.Now.Quiet, 2) && Put(file, Edit.Now.Fade, 2) &&
            Put(file, &Edit.Now.Saved, 1) &&
           Put(file, &Edit.Now.Clips[0], head[1]) && (!head[2] || Put(file, &Edit.Now.Items[0], head[2]));
    for (size_t i = 0; good && i < Voices.size(); i++)
    {
        DWORD size = (DWORD)Voices[i].size();
        good = Put(file, &size, 1) && (!size || Put(file, &Voices[i][0], size));
    }
    CloseHandle(file);
    if (!good)
        DeleteFileW(path);
}

void Document::Recall()
{
    wchar_t path[MAX_PATH];
    LARGE_INTEGER size;
    DWORD head[4];
    HANDLE file;
    VoiceList voices;
    Cut cut;
    bool good;

    if (!StorePath(path))
        return;
    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return;
    good = GetFileSizeEx(file, &size) && Take(file, head, 4) && head[0] == StoreMagic && head[1] >= 1 &&
           head[1] <= 10000 && head[2] <= 10000 && head[3] <= 1000 && Take(file, cut.Crop, 4) && Take(file, cut.Quiet, 2) &&
           Take(file, cut.Fade, 2) &&
           Take(file, &cut.Saved, 1) && cut.Saved.Size >= 10 && cut.Saved.Size <= 100 && cut.Saved.Rate >= 0 &&
           cut.Saved.Rate <= 240;
    if (good)
    {
        cut.Clips.resize(head[1]);
        cut.Items.resize(head[2]);
        good = Take(file, &cut.Clips[0], head[1]) && (!head[2] || Take(file, &cut.Items[0], head[2]));
    }
    for (DWORD i = 0; good && i < head[3]; i++)
    {
        DWORD count = 0;
        good = Take(file, &count, 1) && !(count & 1) && count * (LONGLONG)sizeof(short) <= size.QuadPart;
        voices.push_back(std::vector<short>());
        if (good && count)
        {
            voices.back().resize(count);
            good = Take(file, &voices.back()[0], count);
        }
    }
    for (size_t i = 0; good && i < cut.Clips.size(); i++)
    {
        const Clip &clip = cut.Clips[i];
        good = clip.Start >= 0 && clip.End > clip.Start && clip.End <= Film.Frames &&
               clip.Speed >= (clip.End - clip.Start == 1 ? 0.001f : 0.1f) &&
               clip.Speed <= 10 && clip.Volume >= 0 && clip.Volume <= 4 && clip.PointerSize >= 0.25f &&
               clip.PointerSize <= 8 && clip.Next >= Join::Cut && clip.Next <= Join::Slide;
    }
    for (size_t i = 0; good && i < cut.Items.size(); i++)
    {
        Item &item = cut.Items[i];
        item.Text[ARRAYSIZE(item.Text) - 1] = 0;
        good = item.What >= Kind::Zoom && item.What <= Kind::Voice && item.Form >= Figure::Arrow &&
               item.Form <= Figure::Marker && item.Start >= 0 && item.End > item.Start &&
               item.End <= MaxFrames && item.Amount > 0 && item.Amount <= 16 && item.Sound < (int)voices.size() &&
               (item.What != Kind::Voice || (item.Sound >= 0 && item.X0 >= 0 && item.X0 <= MaxFrames));
    }
    good = good && cut.Crop[0] >= 0 && cut.Crop[1] >= 0 && cut.Crop[2] <= 1 && cut.Crop[3] <= 1 &&
           cut.Crop[2] > cut.Crop[0] && cut.Crop[3] > cut.Crop[1];
    CloseHandle(file);
    if (!good)
        return;
    Edit.Mark();
    Edit.Now = cut;
    Edit.Changed();
    Voices.swap(voices);
}

Edit Document::Closed() const
{
    Capture::Edit closed = Edit;

    if (m_Skip)
        closed.CloseGaps();
    return closed;
}

int Document::ToClosed(int frame) const
{
    int start = 0, out = 0;

    if (!m_Skip)
        return frame;
    for (const Clip &clip : Edit.Now.Clips)
    {
        int length = clip.Length();
        if (frame < start + length)
            return clip.Gap ? out : out + frame - start;
        start += length;
        out += clip.Gap ? 0 : length;
    }
    return out;
}

int Document::FromClosed(int frame) const
{
    int start = 0;

    if (!m_Skip)
        return frame;
    for (const Clip &clip : Edit.Now.Clips)
    {
        int length = clip.Length();
        if (!clip.Gap)
        {
            if (frame < length)
                return start + frame;
            frame -= length;
        }
        start += length;
    }
    return Max(0, start - 1);
}

void Document::Show(int width, int height, bool whole)
{
    if (Player.Playing())
        whole = false;
    if (m_ViewVersion != Edit.Version() || m_ViewWhole != whole)
    {
        m_View = Edit;
        for (Clip &clip : m_View.Now.Clips)
            clip.Gap = clip.Gap && !m_Skip;
        if (whole)
        {
            std::vector<Item> &items = m_View.Now.Items;
            m_View.Now.Crop[0] = m_View.Now.Crop[1] = 0;
            m_View.Now.Crop[2] = m_View.Now.Crop[3] = 1;
            m_View.Now.Fade[0] = m_View.Now.Fade[1] = false;
            for (size_t i = items.size(); i-- > 0;)
            {
                if (items[i].What == Kind::Zoom)
                    items.erase(items.begin() + (ptrdiff_t)i);
            }
        }
        m_View.Changed();
        m_ViewVersion = Edit.Version();
        m_ViewWhole = whole;
    }
    if (m_ShownVersion == m_View.Version() && m_ShownFrame == Position && m_ShownWidth == width && m_ShownHeight == height)
        return;
    m_ShownVersion = m_View.Version();
    m_ShownFrame = Position;
    m_ShownWidth = width;
    m_ShownHeight = height;
    if (!Player.Playing())
        Player.Show(m_View, Voices, Position, width, height);
}

void Document::Go(int frame)
{
    if (Player.Playing())
        Player.Stop();
    Position = Clamp(frame, 0, Max(0, LengthFrames() - 1));
}

void Document::Step(int by)
{
    Go(Position + by);
}

void Document::SetSpeed(float speed)
{
    Place place = Edit.At(Position);

    Edit.Now.Clips[(size_t)place.Clip].Speed = speed;
    Edit.Changed();
    Go(Edit.FrameIn(place.Clip, place.Source));
}

void Document::Play()
{
    if (Film.Picture)
        return;
    if (Player.Playing())
    {
        Player.Stop();
        m_ShownVersion = -1;
        return;
    }
    Capture::Edit closed = Closed();
    int frame = ToClosed(Position);
    if (frame >= closed.Length() - 1)
        frame = 0;
    Player.Play(closed, Voices, frame);
}

void Document::Played()
{
    if (Player.Playing())
        Position = FromClosed(Player.Frame());
}

bool Document::Export(const wchar_t *path, bool still)
{
    int width, height;

    OutputSize(Film, Edit.Now, &width, &height);
    StringCchCopyW(Saved, ARRAYSIZE(Saved), path);
    return Exporter.Start(Film.Path, Closed(), Voices, path, Options.BitRate(width, height), m_Window, WM_EXPORTED,
                          still ? ToClosed(Position) : -1);
}

bool Document::SaveBeside()
{
    wchar_t path[MAX_PATH], stem[MAX_PATH];
    const wchar_t *dot = wcsrchr(Film.Path, L'.');
    const wchar_t *extension = Film.Picture ? L".png" : L".mp4";

    if (Exporter.Running() || FAILED(StringCchCopyNW(stem, ARRAYSIZE(stem), Film.Path, (size_t)(dot - Film.Path))))
        return false;
    for (int i = 1; i < 1000; i++)
    {
        HRESULT hr = i == 1 ? StringCchPrintfW(path, ARRAYSIZE(path), L"%s %s%s", stem, Str(IDS_EDITED), extension) :
                              StringCchPrintfW(path, ARRAYSIZE(path), L"%s %s %d%s", stem, Str(IDS_EDITED), i, extension);
        if (FAILED(hr))
            return false;
        if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
            return Export(path);
    }
    return false;
}

void Document::CopyFrame()
{
    Renderer renderer;
    Bitmap picture;
    int width, height;

    OutputSize(Film, Edit.Now, &width, &height);
    if (renderer.Open(Film) && picture.Resize(width, height) && renderer.Draw(Edit, Position, picture))
        CopyPicture(m_Window, picture);
}

void Document::Copy()
{
    if (Film.Picture)
    {
        CopyFrame();
        return;
    }
    if (!Edit.Touched())
        CopyFileName(m_Window, Film.Path);
    else if (SaveBeside())
        m_CopyAfter = true;
}

void Document::Exported()
{
    Exporter.Wait();
    if (m_CopyAfter && SUCCEEDED(Exporter.Result()))
        CopyFileName(m_Window, Exporter.Path());
    m_CopyAfter = false;
}

static bool ToClipboard(HWND window, UINT format, HGLOBAL data)
{
    if (OpenClipboard(window))
    {
        EmptyClipboard();
        if (SetClipboardData(format, data))
            data = NULL;
        CloseClipboard();
    }
    if (data)
        GlobalFree(data);
    return !data;
}

void CopyPicture(HWND window, const Bitmap &picture)
{
    size_t row = (size_t)picture.Width * sizeof(Pixel);
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + row * (size_t)picture.Height);
    BITMAPINFOHEADER *head = data ? (BITMAPINFOHEADER *)GlobalLock(data) : NULL;

    if (!head)
        return;
    ZeroMemory(head, sizeof(*head));
    head->biSize = sizeof(*head);
    head->biWidth = picture.Width;
    head->biHeight = picture.Height;
    head->biPlanes = 1;
    head->biBitCount = 32;
    head->biSizeImage = (DWORD)(row * (size_t)picture.Height);
    for (int y = 0; y < picture.Height; y++)
        CopyMemory((BYTE *)(head + 1) + row * (size_t)y, picture.Row(picture.Height - 1 - y), row);
    GlobalUnlock(data);
    ToClipboard(window, CF_DIB, data);
}

void CopyFileName(HWND window, const wchar_t *path)
{
    size_t size = (wcslen(path) + 2) * sizeof(wchar_t);
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + size);
    DROPFILES *head = data ? (DROPFILES *)GlobalLock(data) : NULL;

    if (!head)
        return;
    head->pFiles = sizeof(*head);
    head->fWide = TRUE;
    CopyMemory(head + 1, path, size - sizeof(wchar_t));
    GlobalUnlock(data);
    ToClipboard(window, CF_HDROP, data);
}

void FormatTime(wchar_t *text, size_t size, double seconds, bool tenths)
{
    int whole = (int)seconds;

    if (tenths)
        StringCchPrintfW(text, size, L"%d:%02d.%d", whole / 60, whole % 60, (int)((seconds - whole) * 10 + 0.01));
    else
        StringCchPrintfW(text, size, L"%d:%02d", whole / 60, whole % 60);
}

bool DrawSaved(UI &ui, const Document &document, int center, int bottom)
{
    const wchar_t *name = wcsrchr(document.Saved, L'\\');
    wchar_t text[MAX_PATH + 32];
    int width;
    Box box;

    if (!name || document.Exporter.Running())
        return false;
    StringCchPrintfW(text, ARRAYSIZE(text), Str(SUCCEEDED(document.Exporter.Result()) ? IDS_SAVED : IDS_NOT_SAVED), name + 1);
    width = ui.Wide(text) + ui.S(24);
    box = MakeBox(center - width / 2, bottom - ui.S(28), width, ui.S(28));
    ui.Round(box, ui.S(4) * 1.0f, Colors.Base, 0.9f);
    ui.Frame(box, ui.S(4) * 1.0f, 1, Colors.Line);
    ui.Label(box, text, Align::Center);
    return ui.Click(43, box);
}

void DrawProgress(UI &ui, Document &document, const Box &box)
{
    float done = document.Exporter.Progress();
    wchar_t text[64];

    ui.Round(box, ui.S(3) * 1.0f, Colors.Field);
    ui.Fill(MakeBox(box.Left, box.Bottom - ui.S(2), (int)(box.Width() * done), ui.S(2)), Colors.Accent);
    StringCchPrintfW(text, ARRAYSIZE(text), Str(IDS_SAVING), (int)(done * 100));
    ui.Label(MakeBox(box.Left + ui.S(8), box.Top, box.Width(), box.Height()), text);
    if (ui.Button(40, MakeBox(box.Right - box.Height(), box.Top, box.Height(), box.Height()), Icon::Dismiss, NULL, Look::Plain,
                  true, Str(IDS_CANCEL)))
        document.Exporter.Cancel();
}

void DrawHatch(UI &ui, const Box &box)
{
    Box old = ui.Clip();
    int height = box.Height(), step = ui.S(9);

    ui.Limit(Intersect(box, old));
    ui.Fill(box, Colors.Red, 0.45f);
    for (int x = box.Left - height; x < box.Right; x += step)
        ui.Line((float)x, (float)box.Bottom, (float)(x + height), (float)box.Top, ui.S(3) * 1.0f, Rgb(40, 10, 10), 0.45f);
    ui.Limit(old);
}

void DrawStrip(UI &ui, const Box &box, Document &document, int from, int to, int tile)
{
    Box old = ui.Clip(), view = Intersect(box, old);

    ui.Limit(view);
    ui.Fill(box, Colors.Deep);
    for (int x = box.Left; x < box.Right; x += tile)
    {
        Box one = MakeBox(x, box.Top, tile, box.Height());
        double middle = Min(x + tile / 2, box.Right - 1) - box.Left;
        if (one.Right <= view.Left || one.Left >= view.Right)
            continue;
        document.Thumbs.Paint(ui, one, from + (int)((to - from) * middle / Max(1, box.Width())), false);
    }
    ui.Limit(old);
}

std::vector<uint8_t> WaveOf(const std::vector<short> &voice)
{
    const size_t part = 2 * SoundRate / PeakRate;
    std::vector<uint8_t> peaks(voice.size() / part);

    for (size_t i = 0; i < peaks.size(); i++)
    {
        int peak = 0;
        for (size_t j = 0; j < part; j += 16)
            peak = Max(peak, abs(voice[i * part + j]));
        peaks[i] = (uint8_t)Min(255, peak >> 7);
    }
    return peaks;
}

void DrawWave(UI &ui, const Box &box, const std::vector<uint8_t> &peaks, int count, double from, double to, Pixel color)
{
    int step = Max(3, ui.S(4)), thick = Max(1, ui.S(2)), middle = (box.Top + box.Bottom) / 2, half = box.Height() / 2 - 1;
    double per = (to - from) * PeakRate / Max(1, box.Width());

    for (int x = Max(box.Left, box.Left + (ui.Clip().Left - box.Left) / step * step); x + thick <= box.Right; x += step)
    {
        int first = (int)(from * PeakRate + (x - box.Left) * per), last = (int)(from * PeakRate + (x - box.Left + step) * per);
        int peak = 0;
        if (x >= ui.Clip().Right)
            break;
        last = Max(last, first + 1);
        for (int i = Max(0, first); i < last && i < count; i += Max(1, (last - first) / 32))
            peak = Max(peak, (int)peaks[(size_t)i]);
        peak = Max(1, (int)(sqrtf(peak / 255.0f) * half));
        ui.Fill(MakeBox(x, middle - peak, thick, 2 * peak), color);
    }
}

Stage::Stage() : Tool(Tool::Select), Form(Figure::Arrow), Selected(-1), m_FromX(0), m_FromY(0), m_Grip(-1)
{
    ZeroMemory(m_View, sizeof(m_View));
    ZeroMemory(m_Start, sizeof(m_Start));
    ZeroMemory(&m_Place, sizeof(m_Place));
}

void Stage::Reset()
{
    Tool = Tool::Select;
    Selected = -1;
    m_Grip = -1;
}

bool Stage::Typing(const Document &document) const
{
    return Selected >= 0 && Selected < (int)document.Edit.Now.Items.size() &&
           document.Edit.Now.Items[(size_t)Selected].What == Kind::Text;
}

void Stage::Delete(Document &document)
{
    std::vector<Item> &items = document.Edit.Now.Items;

    if (Selected < 0 || Selected >= (int)items.size())
        return;
    document.Edit.Mark();
    items.erase(items.begin() + Selected);
    document.Edit.Changed();
    Selected = -1;
}

void Stage::Handle(UI &ui, float x, float y)
{
    ui.Circle(x, y, ui.S(5) * 1.0f, Colors.Base);
    ui.Circle(x, y, ui.S(4) * 1.0f, Rgb(255, 255, 255));
}

int Stage::Grip(UI &ui, const float *corners, bool arrow) const
{
    float reach = ui.S(10) * 1.0f;

    for (int i = 0; i < 4; i++)
    {
        float x = corners[i & 1 ? 2 : 0], y = corners[i & 2 ? 3 : 1];
        if (arrow && i != 0 && i != 3)
            continue;
        if (fabsf(ui.In.X - x) <= reach && fabsf(ui.In.Y - y) <= reach)
            return i;
    }
    return ui.In.X >= Min(corners[0], corners[2]) - reach / 2 && ui.In.X <= Max(corners[0], corners[2]) + reach / 2 &&
           ui.In.Y >= Min(corners[1], corners[3]) - reach / 2 && ui.In.Y <= Max(corners[1], corners[3]) + reach / 2 ? 4 : -1;
}

static void MoveCorners(float *corners, const float *start, int grip, float x, float y)
{
    if (grip == 4)
    {
        x = Clamp(x, -Min(start[0], start[2]), 1 - Max(start[0], start[2]));
        y = Clamp(y, -Min(start[1], start[3]), 1 - Max(start[1], start[3]));
        corners[0] = start[0] + x;
        corners[1] = start[1] + y;
        corners[2] = start[2] + x;
        corners[3] = start[3] + y;
        return;
    }
    corners[grip & 1 ? 2 : 0] = Clamp(start[grip & 1 ? 2 : 0] + x, 0.0f, 1.0f);
    corners[grip & 2 ? 3 : 1] = Clamp(start[grip & 2 ? 3 : 1] + y, 0.0f, 1.0f);
}

static const int StageId = 9000;

void Stage::DrawCrop(UI &ui, Document &document)
{
    float *crop = document.Edit.Now.Crop, at[4];
    float x = (ui.In.X - m_Place.Left) / (float)m_Place.Width(), y = (ui.In.Y - m_Place.Top) / (float)m_Place.Height();
    Box inside;

    for (int i = 0; i < 4; i++)
        at[i] = i & 1 ? m_Place.Top + crop[i] * m_Place.Height() : m_Place.Left + crop[i] * m_Place.Width();
    if (ui.Drag(StageId, Inset(m_Place, -ui.S(8))))
    {
        if (ui.In.Pressed)
        {
            m_Grip = Grip(ui, at, false);
            m_FromX = x;
            m_FromY = y;
            CopyMemory(m_Start, crop, sizeof(m_Start));
            if (m_Grip < 0 || (m_Grip == 4 && crop[2] - crop[0] == 1 && crop[3] - crop[1] == 1))
            {
                m_Start[0] = m_Start[2] = Clamp(x, 0.0f, 1.0f);
                m_Start[1] = m_Start[3] = Clamp(y, 0.0f, 1.0f);
                m_Grip = 3;
            }
            document.Edit.Mark();
        }
        else if (x != m_FromX || y != m_FromY)
        {
            float next[4];
            CopyMemory(next, m_Start, sizeof(next));
            MoveCorners(next, m_Start, m_Grip, x - m_FromX, y - m_FromY);
            for (int i = 0; i < 2; i++)
            {
                if (next[i] > next[i + 2])
                    std::swap(next[i], next[i + 2]);
            }
            if (next[2] - next[0] >= 0.05f && next[3] - next[1] >= 0.05f && memcmp(next, crop, sizeof(next)))
            {
                CopyMemory(crop, next, sizeof(next));
                document.Edit.Changed();
                ui.Again = true;
            }
        }
    }
    inside.Left = (int)at[0];
    inside.Top = (int)at[1];
    inside.Right = (int)at[2];
    inside.Bottom = (int)at[3];
    ui.Fill(MakeBox(m_Place.Left, m_Place.Top, m_Place.Width(), inside.Top - m_Place.Top), 0xFF000000u, 0.6f);
    ui.Fill(MakeBox(m_Place.Left, inside.Bottom, m_Place.Width(), m_Place.Bottom - inside.Bottom), 0xFF000000u, 0.6f);
    ui.Fill(MakeBox(m_Place.Left, inside.Top, inside.Left - m_Place.Left, inside.Height()), 0xFF000000u, 0.6f);
    ui.Fill(MakeBox(inside.Right, inside.Top, m_Place.Right - inside.Right, inside.Height()), 0xFF000000u, 0.6f);
    ui.Frame(inside, 0, ui.S(2) * 1.0f, Rgb(255, 255, 255));
    for (int i = 0; i < 4; i++)
        Handle(ui, at[i & 1 ? 2 : 0], at[i & 2 ? 3 : 1]);
}

static bool Creates(Tool tool, Kind *kind)
{
    *kind = tool == Tool::Zoom ? Kind::Zoom : tool == Tool::Text ? Kind::Text : tool == Tool::Arrow ? Kind::Arrow :
                                                                                                   Kind::Blur;
    return tool >= Tool::Zoom && tool <= Tool::Blur;
}

static bool Thin(const Item &item)
{
    return item.What == Kind::Arrow && (item.Form == Figure::Arrow || item.Form == Figure::Line);
}

void Stage::DrawItems(UI &ui, Document &document)
{
    std::vector<Item> &items = document.Edit.Now.Items;
    int source = document.Source();
    float x = m_View[0] + (ui.In.X - m_Place.Left) * (m_View[2] - m_View[0]) / m_Place.Width();
    float y = m_View[1] + (ui.In.Y - m_Place.Top) * (m_View[3] - m_View[1]) / m_Place.Height();
    float across = (ui.In.X - m_Place.Left) / (float)m_Place.Width(), down = (ui.In.Y - m_Place.Top) / (float)m_Place.Height();
    Kind kind;
    bool pressed = false;

    if (Selected >= (int)items.size())
        Selected = -1;
    if (ui.Drag(StageId, m_Place))
    {
        pressed = ui.In.Pressed;
        if (pressed)
        {
            m_Grip = -1;
            m_FromX = x;
            m_FromY = y;
        }
        if (pressed && Creates(Tool, &kind))
        {
            Item item = MakeItem(kind, source, Min(document.Film.Frames, source + (int)(3 * document.Film.Rate)));
            item.Form = kind == Kind::Arrow ? Form : Figure::Arrow;
            document.Edit.Mark();
            if (kind == Kind::Text)
            {
                item.X0 = item.X1 = across;
                item.Y0 = item.Y1 = down;
                StringCchCopyW(item.Text, ARRAYSIZE(item.Text), Str(IDS_TEXT));
            }
            else
            {
                item.X0 = item.X1 = x;
                item.Y0 = item.Y1 = y;
                m_Grip = 3;
            }
            items.push_back(item);
            Selected = (int)items.size() - 1;
            m_Start[0] = m_Start[2] = x;
            m_Start[1] = m_Start[3] = y;
            Tool = Tool::Select;
            document.Edit.Changed();
            pressed = false;
            ui.Again = true;
        }
    }
    int hit = -1, grip = -1;
    for (int i = 0; i < (int)items.size(); i++)
    {
        Item &item = items[(size_t)i];
        float at[4], place[4] = { item.X0, item.Y0, item.X1, item.Y1 };
        if (item.What == Kind::Voice || source < item.Start || source >= item.End)
            continue;
        if (item.What == Kind::Zoom && (i != Selected || document.Player.Playing()))
            continue;
        if (item.What == Kind::Text)
        {
            float size = Max(6.0f, item.Amount * m_Place.Height());
            float half = (ui.TextWidth(item.Text, size, true) + size) / 2;
            at[0] = m_Place.Left + (item.X0 + item.X1) / 2 * m_Place.Width() - half;
            at[1] = m_Place.Top + (item.Y0 + item.Y1) / 2 * m_Place.Height() - size * 0.85f;
            at[2] = at[0] + 2 * half;
            at[3] = at[1] + size * 1.7f;
        }
        else
        {
            for (int k = 0; k < 4; k++)
                at[k] = k & 1 ? m_Place.Top + (place[k] - m_View[1]) / (m_View[3] - m_View[1]) * m_Place.Height() :
                                m_Place.Left + (place[k] - m_View[0]) / (m_View[2] - m_View[0]) * m_Place.Width();
        }
        int over = Grip(ui, at, Thin(item));
        if (item.What == Kind::Text && over >= 0)
            over = 4;
        if (over >= 0 && (hit != Selected || hit < 0))
        {
            hit = i;
            grip = over;
        }
        if (i != Selected || document.Player.Playing())
            continue;
        if (item.What != Kind::Arrow)
        {
            Box frame = { (int)Min(at[0], at[2]), (int)Min(at[1], at[3]), (int)Max(at[0], at[2]), (int)Max(at[1], at[3]) };
            ui.Frame(frame, 0, ui.S(2) * 1.0f, Colors.Accent);
        }
        for (int k = 0; k < 4 && item.What != Kind::Text; k++)
        {
            if (!Thin(item) || k == 0 || k == 3)
                Handle(ui, at[k & 1 ? 2 : 0], at[k & 2 ? 3 : 1]);
        }
    }
    if (pressed)
    {
        Selected = hit;
        m_Grip = grip;
        ui.Again = true;
        if (hit >= 0)
        {
            const Item &item = items[(size_t)hit];
            document.Edit.Mark();
            m_Start[0] = item.X0;
            m_Start[1] = item.Y0;
            m_Start[2] = item.X1;
            m_Start[3] = item.Y1;
            if (item.What == Kind::Text)
            {
                m_FromX = across;
                m_FromY = down;
            }
        }
    }
    else if (ui.Active == StageId && Selected >= 0 && m_Grip >= 0)
    {
        Item &item = items[(size_t)Selected];
        float place[4], moveX = (item.What == Kind::Text ? across : x) - m_FromX;
        float moveY = (item.What == Kind::Text ? down : y) - m_FromY;
        if (moveX != 0 || moveY != 0)
        {
            CopyMemory(place, m_Start, sizeof(place));
            MoveCorners(place, m_Start, m_Grip, moveX, moveY);
            if (item.What == Kind::Zoom && m_Grip != 4)
            {
                int side = m_Grip & 1 ? 2 : 0;
                float wide = Clamp(fabsf(place[2] - place[0]), 0.125f, 1.0f);
                float left = side ? place[0] : place[2] - (place[2] >= place[0] ? wide : 0);
                float top = m_Grip & 2 ? place[1] : place[3] - wide;
                if (side && place[2] < place[0])
                    left = place[0] - wide;
                if ((m_Grip & 2) && place[3] < place[1])
                    top = place[1] - wide;
                place[0] = Clamp(left, 0.0f, 1 - wide);
                place[1] = Clamp(top, 0.0f, 1 - wide);
                place[2] = place[0] + wide;
                place[3] = place[1] + wide;
                item.Amount = 1 / wide;
            }
            item.X0 = place[0];
            item.Y0 = place[1];
            item.X1 = place[2];
            item.Y1 = place[3];
            document.Edit.Changed();
            ui.Again = true;
        }
    }
    if (ui.In.Released && Selected >= 0 && m_Grip == 3)
    {
        Item &item = items[(size_t)Selected];
        if (fabsf(item.X1 - item.X0) < 0.01f && fabsf(item.Y1 - item.Y0) < 0.01f)
        {
            float half = item.What == Kind::Zoom ? 0.5f / item.Amount : 0.12f;
            float left = Clamp(item.X0 - half, 0.0f, 1 - 2 * half), top = Clamp(item.Y0 - half, 0.0f, 1 - 2 * half);
            item.X0 = left;
            item.Y0 = top;
            item.X1 = left + 2 * half;
            item.Y1 = top + 2 * half;
            document.Edit.Changed();
        }
        m_Grip = -1;
    }
    if (Typing(document) && (ui.In.Char >= 32 || ui.In.Char == 8))
    {
        Item &item = items[(size_t)Selected];
        size_t length = wcslen(item.Text);
        bool untouched = !wcscmp(item.Text, Str(IDS_TEXT));
        if (untouched)
            length = 0;
        if (ui.In.Char == 8)
            item.Text[length ? length - 1 : 0] = 0;
        else if (length + 1 < ARRAYSIZE(item.Text))
        {
            item.Text[length] = ui.In.Char;
            item.Text[length + 1] = 0;
        }
        ui.In.Char = 0;
        document.Edit.Changed();
        ui.Again = true;
    }
}

void Stage::Draw(UI &ui, const Box &box, Document &document)
{
    const Cut &cut = document.Edit.Now;
    bool playing = document.Player.Playing();
    bool whole = !playing && (Tool == Tool::Crop || Tool == Tool::Zoom || (Selected >= 0 &&
                 Selected < (int)cut.Items.size() && cut.Items[(size_t)Selected].What == Kind::Zoom));
    int width = document.Film.Width, height = document.Film.Height;
    Box old = ui.Clip();
    float zoom, x, y;

    ui.Fill(box, Colors.Deep);
    if (!document.IsOpen() || box.Empty())
        return;
    if (!whole)
        OutputSize(document.Film, cut, &width, &height);
    m_Place = Fit(Inset(box, ui.S(10)), width, height);
    if (document.Film.Picture && m_Place.Width() > width)
        m_Place = MakeBox((box.Left + box.Right - width) / 2, (box.Top + box.Bottom - height) / 2, width, height);
    if (m_Place.Empty())
        return;
    document.Show(m_Place.Width(), m_Place.Height(), whole);
    document.Player.Paint(ui, m_Place);
    m_View[0] = whole ? 0 : cut.Crop[0];
    m_View[1] = whole ? 0 : cut.Crop[1];
    m_View[2] = whole ? 1 : cut.Crop[2];
    m_View[3] = whole ? 1 : cut.Crop[3];
    zoom = whole ? 1 : ZoomAt(cut, document.Source(), &x, &y);
    if (zoom > 1)
    {
        float wide = (m_View[2] - m_View[0]) / zoom, high = (m_View[3] - m_View[1]) / zoom;
        m_View[0] = Clamp(x - wide / 2, cut.Crop[0], cut.Crop[2] - wide);
        m_View[1] = Clamp(y - high / 2, cut.Crop[1], cut.Crop[3] - high);
        m_View[2] = m_View[0] + wide;
        m_View[3] = m_View[1] + high;
    }
    if (playing)
        return;
    ui.Limit(Intersect(box, old));
    if (Tool == Tool::Crop)
        DrawCrop(ui, document);
    else
        DrawItems(ui, document);
    ui.Limit(old);
}

Shelf::Shelf() : m_Thread(NULL), m_Notify(NULL), m_Message(0)
{
    for (int i = 0; i < Count; i++)
    {
        Items[i].Path[0] = m_Next[i].Path[0] = 0;
        Items[i].Seconds = m_Next[i].Seconds = 0;
    }
}

Shelf::~Shelf()
{
    if (m_Thread)
    {
        WaitForSingleObject(m_Thread, INFINITE);
        CloseHandle(m_Thread);
    }
}

void Shelf::Load(HWND notify, UINT message)
{
    if (m_Thread)
        return;
    m_Notify = notify;
    m_Message = message;
    StringCchCopyW(m_Folder, ARRAYSIZE(m_Folder), Options.Folder);
    m_Thread = CreateThread(NULL, 0, Thread, this, 0, NULL);
}

void Shelf::Take()
{
    if (!m_Thread)
        return;
    WaitForSingleObject(m_Thread, INFINITE);
    CloseHandle(m_Thread);
    m_Thread = NULL;
    for (int i = 0; i < Count; i++)
    {
        StringCchCopyW(Items[i].Path, MAX_PATH, m_Next[i].Path);
        Items[i].Seconds = m_Next[i].Seconds;
        Items[i].Picture.Swap(m_Next[i].Picture);
    }
}

DWORD WINAPI Shelf::Thread(void *context)
{
    Shelf *self = (Shelf *)context;
    ULONGLONG times[Count] = { 0, 0, 0 };
    wchar_t pattern[MAX_PATH];
    WIN32_FIND_DATAW found;
    HANDLE find;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    for (int i = 0; i < Count; i++)
        self->m_Next[i].Path[0] = 0;
    StringCchPrintfW(pattern, ARRAYSIZE(pattern), L"%s\\*", self->m_Folder);
    find = FindFirstFileW(pattern, &found);
    if (find != INVALID_HANDLE_VALUE)
    {
        do
        {
            const wchar_t *dot = wcsrchr(found.cFileName, L'.');
            ULONGLONG time = (ULONGLONG)found.ftLastWriteTime.dwHighDateTime << 32 | found.ftLastWriteTime.dwLowDateTime;
            if (!dot || (lstrcmpiW(dot, L".mp4") && lstrcmpiW(dot, L".png")))
                continue;
            for (int i = 0; i < Count; i++)
            {
                if (time <= times[i])
                    continue;
                for (int k = Count - 1; k > i; k--)
                {
                    times[k] = times[k - 1];
                    StringCchCopyW(self->m_Next[k].Path, MAX_PATH, self->m_Next[k - 1].Path);
                }
                times[i] = time;
                StringCchPrintfW(self->m_Next[i].Path, MAX_PATH, L"%s\\%s", self->m_Folder, found.cFileName);
                break;
            }
        } while (FindNextFileW(find, &found));
        FindClose(find);
    }
    for (int i = 0; i < Count; i++)
    {
        ShelfItem &item = self->m_Next[i];
        Film film;
        Decoder decoder;
        Bitmap whole;
        item.Seconds = 0;
        item.Picture.Resize(0, 0);
        if (item.Path[0] && film.Open(item.Path, false) && decoder.Open(film) && decoder.Near(0, whole))
        {
            Area from = { 0, 0, (float)whole.Width, (float)whole.Height };
            if (item.Picture.Resize(Max(1, 140 * whole.Width / whole.Height), 140))
                Stretch(item.Picture, item.Picture.Bounds(), item.Picture.Bounds(), whole, from);
            item.Seconds = film.Picture ? 0 : Max(1, (int)(film.Frames / film.Rate + 0.5f));
        }
    }
    CoUninitialize();
    PostMessageW(self->m_Notify, self->m_Message, 0, 0);
    return 0;
}

void Meters::Update(bool wanted)
{
    if (!m_Open)
        m_Tried[0] = m_Tried[1] = false;
    m_Open = wanted;
    for (int i = 0; i < 2; i++)
    {
        bool on = wanted && Program->Recorder.Now() == State::Idle && (i ? Options.Microphone : Options.System);
        float level = 0;
        if (on && !m_Inputs[i].IsOpen() && !m_Tried[i])
        {
            m_Tried[i] = true;
            m_Inputs[i].Open(!i);
        }
        else if (!on)
        {
            if (m_Inputs[i].IsOpen())
                m_Inputs[i].Close();
            m_Tried[i] = false;
        }
        if (m_Inputs[i].IsOpen())
        {
            m_Inputs[i].Pump(0, false);
            level = m_Inputs[i].Level();
        }
        else if (Program->Recorder.Now() != State::Idle)
            level = Program->Recorder.Level(i);
        Levels[i] = Max(level, Levels[i] - 0.04f);
        if (Levels[i] < 0.02f)
            Levels[i] = 0;
    }
}

}
