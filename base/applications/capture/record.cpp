/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Grabbing the screen and recording it with its sound
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "record.h"
#include "resource.h"
#include "ui.h"

#include <assert.h>
#include <dwmapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <hidusage.h>
#include <mferror.h>
#include <mmreg.h>
#include <shlobj.h>
#include <strsafe.h>
#include <mmsystem.h>

extern "C"
{
NTSYSAPI LONG NTAPI RtlGetCompressionWorkSpaceSize(USHORT format, PULONG size, PULONG fragment);
NTSYSAPI LONG NTAPI RtlCompressBuffer(USHORT format, PUCHAR data, ULONG size, PUCHAR out, ULONG outSize, ULONG chunk,
                                      PULONG done, PVOID workspace);
}

namespace Capture
{

static const wchar_t SettingsKey[] = L"Software\\LiberNT\\Capture";
Settings Options;

void Settings::Load()
{
    PWSTR videos = NULL;
    DWORD size = sizeof(*this);
    Settings held;

    if (RegGetValueW(HKEY_CURRENT_USER, SettingsKey, L"Settings", RRF_RT_REG_BINARY, NULL, &held, &size) ==
        ERROR_SUCCESS && size == sizeof(held) && held.Size == sizeof(held) && held.From <= Source::Screen &&
        held.Rate >= 5 && held.Rate <= 60 && held.Quality <= 100 && held.Delay <= 10)
    {
        held.Folder[ARRAYSIZE(held.Folder) - 1] = 0;
        *this = held;
        return;
    }
    ZeroMemory(this, sizeof(*this));
    Size = sizeof(*this);
    Video = System = Pointer = Clicks = 1;
    From = Source::Screen;
    Rate = 30;
    Quality = 66;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, KF_FLAG_CREATE, NULL, &videos)))
        StringCchPrintfW(Folder, ARRAYSIZE(Folder), L"%s\\Captures", videos);
    CoTaskMemFree(videos);
}

void Settings::Save() const
{
    RegSetKeyValueW(HKEY_CURRENT_USER, SettingsKey, L"Settings", REG_BINARY, this, sizeof(*this));
}

UINT32 Settings::BitRate(int width, int height) const
{
    double pixels = (double)width * height * Rate / (1920.0 * 1080 * 60);

    return (UINT32)(Max(0.12, pixels) * (2 + 16.0 * Quality / 100) * 1000000);
}

bool Settings::NewPath(const wchar_t *kind, const wchar_t *extension, wchar_t *path) const
{
    SYSTEMTIME now;

    if (!Folder[0] || (SHCreateDirectoryExW(NULL, Folder, NULL) != ERROR_SUCCESS &&
                       GetFileAttributesW(Folder) == INVALID_FILE_ATTRIBUTES))
        return false;
    GetLocalTime(&now);
    for (int i = 1; i < 1000; i++)
    {
        wchar_t more[16] = L"";
        if (i > 1)
            StringCchPrintfW(more, ARRAYSIZE(more), L" (%d)", i);
        if (FAILED(StringCchPrintfW(path, MAX_PATH, L"%s\\%s %04u-%02u-%02u %02u-%02u-%02u%s.%s", Folder, kind, now.wYear,
                                    now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, more, extension)))
            return false;
        if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
            return true;
    }
    return false;
}

LONGLONG Clock()
{
    static LARGE_INTEGER rate;
    LARGE_INTEGER now;

    if (!rate.QuadPart)
        QueryPerformanceFrequency(&rate);
    QueryPerformanceCounter(&now);
    return now.QuadPart / rate.QuadPart * Second + now.QuadPart % rate.QuadPart * Second / rate.QuadPart;
}

RECT ScreenArea()
{
    MONITORINFO info = { sizeof(info) };
    POINT at;

    GetCursorPos(&at);
    GetMonitorInfoW(MonitorFromPoint(at, MONITOR_DEFAULTTOPRIMARY), &info);
    return info.rcMonitor;
}

RECT FrameOf(HWND window)
{
    RECT area = { 0, 0, 0, 0 };

    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &area, sizeof(area))) || IsRectEmpty(&area))
        GetWindowRect(window, &area);
    return area;
}

static bool Listed(HWND window)
{
    DWORD process, cloaked = 0, affinity = 0;
    LONG_PTR extended = GetWindowLongPtrW(window, GWL_EXSTYLE);

    GetWindowThreadProcessId(window, &process);
    if (!IsWindowVisible(window) || IsIconic(window) || process == GetCurrentProcessId() ||
        (extended & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) || !GetWindowTextLengthW(window))
        return false;
    DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    GetWindowDisplayAffinity(window, &affinity);
    return !cloaked && affinity == WDA_NONE && window != GetShellWindow();
}

static BOOL CALLBACK AddWindow(HWND window, LPARAM context)
{
    std::vector<TopWindow> *list = (std::vector<TopWindow> *)context;
    wchar_t path[MAX_PATH];
    DWORD process, size = ARRAYSIZE(path);
    HANDLE handle;
    TopWindow one;

    if (!Listed(window))
        return TRUE;
    ZeroMemory(&one, sizeof(one));
    one.Handle = window;
    one.Area = FrameOf(window);
    GetWindowTextW(window, one.Title, ARRAYSIZE(one.Title));
    GetWindowThreadProcessId(window, &process);
    handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process);
    if (handle)
    {
        if (QueryFullProcessImageNameW(handle, 0, path, &size))
        {
            const wchar_t *name = wcsrchr(path, L'\\');
            StringCchCopyW(one.Program, ARRAYSIZE(one.Program), name ? name + 1 : path);
        }
        CloseHandle(handle);
    }
    if (!IsRectEmpty(&one.Area))
        list->push_back(one);
    return TRUE;
}

std::vector<TopWindow> ListWindows()
{
    std::vector<TopWindow> list;

    EnumWindows(AddWindow, (LPARAM)&list);
    return list;
}

static bool Covered(HWND window, const RECT &area)
{
    for (HWND above = GetWindow(window, GW_HWNDPREV); above; above = GetWindow(above, GW_HWNDPREV))
    {
        DWORD affinity = 0, cloaked = 0;
        RECT other, common;
        if (!IsWindowVisible(above) || IsIconic(above) || (GetWindowLongPtrW(above, GWL_EXSTYLE) & WS_EX_TRANSPARENT))
            continue;
        GetWindowDisplayAffinity(above, &affinity);
        DwmGetWindowAttribute(above, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        other = FrameOf(above);
        if (!cloaked && affinity != WDA_EXCLUDEFROMCAPTURE && IntersectRect(&common, &other, &area))
            return true;
    }
    return false;
}

bool Grab(const Target &target, Bitmap &out)
{
    RECT area = target.Area;
    HDC screen;
    bool good;

    if (target.From == Source::Window)
    {
        RECT whole;
        if (!IsWindow(target.Window))
            return false;
        if (IsIconic(target.Window))
            return true;
        area = FrameOf(target.Window);
        if (Covered(target.Window, area))
        {
            Bitmap full;
            GetWindowRect(target.Window, &whole);
            if (full.Resize(whole.right - whole.left, whole.bottom - whole.top) &&
                PrintWindow(target.Window, full.Dc, PW_RENDERFULLCONTENT))
            {
                out.Clear(Rgb(0, 0, 0));
                return BitBlt(out.Dc, 0, 0, area.right - area.left, area.bottom - area.top, full.Dc,
                              area.left - whole.left, area.top - whole.top, SRCCOPY) != FALSE;
            }
        }
        if (area.right - area.left < out.Width || area.bottom - area.top < out.Height)
            out.Clear(Rgb(0, 0, 0));
    }
    screen = GetDC(NULL);
    good = BitBlt(out.Dc, 0, 0, Min<int>(out.Width, area.right - area.left), Min<int>(out.Height, area.bottom - area.top),
                  screen, area.left, area.top, SRCCOPY | CAPTUREBLT) != FALSE;
    ReleaseDC(NULL, screen);
    GdiFlush();
    return good;
}

bool Shoot(const Target &target, Bitmap &out)
{
    RECT area = target.From == Source::Window ? FrameOf(target.Window) : target.Area;

    return out.Resize(area.right - area.left, area.bottom - area.top) && out.Data && Grab(target, out);
}

SoundInput::SoundInput() : m_Channels(0), m_Bytes(0), m_Float(false), m_Rate(0), m_Phase(0), m_At(0), m_Peak(0)
{
    m_Last[0] = m_Last[1] = 0;
}

void SoundInput::Close()
{
    if (m_Client)
        m_Client->Stop();
    m_Capture.Clear();
    m_Client.Clear();
    m_Queue.clear();
    m_Peak = 0;
}

bool SoundInput::Open(bool loopback)
{
    Ref<IMMDeviceEnumerator> devices;
    Ref<IMMDevice> device;
    WAVEFORMATEX *format = NULL;
    bool good;

    Close();
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), NULL, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                (void **)devices.Out())) ||
        FAILED(devices->GetDefaultAudioEndpoint(loopback ? eRender : eCapture, eConsole, device.Out())) ||
        FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, NULL, (void **)m_Client.Out())))
        return false;
    if (SUCCEEDED(m_Client->GetMixFormat(&format)))
    {
        const WAVEFORMATEXTENSIBLE *more = (const WAVEFORMATEXTENSIBLE *)format;
        m_Channels = format->nChannels;
        m_Bytes = format->wBitsPerSample / 8;
        m_Rate = format->nSamplesPerSec;
        m_Float = format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
                  (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
                   IsEqualGUID(more->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT));
    }
    good = format && m_Channels && m_Rate >= 8000 && (m_Float ? m_Bytes == 4 : m_Bytes >= 2 && m_Bytes <= 4) &&
           SUCCEEDED(m_Client->Initialize(AUDCLNT_SHAREMODE_SHARED, loopback ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0, Second, 0,
                                          format, NULL)) &&
           SUCCEEDED(m_Client->GetService(__uuidof(IAudioCaptureClient), (void **)m_Capture.Out())) &&
           SUCCEEDED(m_Client->Start());
    CoTaskMemFree(format);
    if (!good)
        Close();
    Restart();
    return good;
}

void SoundInput::Restart()
{
    m_Queue.clear();
    m_At = 0;
    m_Phase = 0;
    m_Last[0] = m_Last[1] = 0;
}

static int OneSample(const BYTE *data, int bytes, bool real)
{
    if (real)
        return (int)(Clamp(*(const float *)data, -1.0f, 1.0f) * 32767);
    return *(const short *)(data + bytes - 2);
}

void SoundInput::Convert(const BYTE *data, UINT32 count, bool silent)
{
    double step = (double)m_Rate / SoundRate;
    int peak = 0;

    m_Part.clear();
    for (UINT32 i = 0; i < count; i++, data += m_Channels * m_Bytes)
    {
        short now[2] = { 0, 0 };
        if (!silent)
        {
            now[0] = (short)OneSample(data, m_Bytes, m_Float);
            now[1] = m_Channels > 1 ? (short)OneSample(data + m_Bytes, m_Bytes, m_Float) : now[0];
        }
        for (; m_Phase < 1; m_Phase += step)
        {
            for (int c = 0; c < 2; c++)
            {
                int value = m_Rate == (DWORD)SoundRate ? now[c] : (int)(m_Last[c] + (now[c] - m_Last[c]) * m_Phase);
                m_Part.push_back((short)value);
                peak = Max(peak, value < 0 ? -value : value);
            }
        }
        m_Phase -= 1;
        m_Last[0] = now[0];
        m_Last[1] = now[1];
    }
    if (peak > m_Peak)
        InterlockedExchange(&m_Peak, peak);
}

void SoundInput::Pump(LONGLONG origin, bool keep)
{
    UINT32 packet, count;
    DWORD flags;
    UINT64 position, time;
    BYTE *data;

    while (m_Capture && SUCCEEDED(m_Capture->GetNextPacketSize(&packet)) && packet &&
           m_Capture->GetBuffer(&data, &count, &flags, &position, &time) == S_OK)
    {
        Convert(data, count, (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0);
        m_Capture->ReleaseBuffer(count);
        if (!keep || m_Part.empty())
            continue;
        LONGLONG size = (LONGLONG)m_Part.size() / 2, end = m_At + (LONGLONG)m_Queue.size() / 2, at, skip = 0;
        if (!time || (flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR))
            time = (UINT64)(Clock() - size * Second / SoundRate);
        at = ((LONGLONG)time - origin) * SoundRate / Second;
        if (at > end + SoundRate / 20 || (m_Queue.empty() && at > end))
            m_Queue.resize((size_t)Min<LONGLONG>(at - m_At, 60 * SoundRate) * 2);
        else if (at < end - SoundRate / 20 || (m_Queue.empty() && at < end))
            skip = Min(size, end - at);
        m_Queue.insert(m_Queue.end(), m_Part.begin() + (size_t)skip * 2, m_Part.end());
    }
}

void SoundInput::Read(short *out, int count)
{
    int have = Min(count, (int)(m_Queue.size() / 2));

    if (have)
    {
        CopyMemory(out, &m_Queue[0], (size_t)have * 4);
        m_Queue.erase(m_Queue.begin(), m_Queue.begin() + have * 2);
    }
    ZeroMemory(out + have * 2, (size_t)(count - have) * 4);
    m_At += count;
}

float SoundInput::Level()
{
    LONG peak = InterlockedExchange(&m_Peak, 0);
    float level = 0;

    for (int value = 32767; value > 60 && peak < value; value = value * 7 / 10)
        level += 1 / 18.0f;
    return peak > 60 ? 1 - level : 0;
}

Recorder::Recorder() : m_Notify(NULL), m_Message(0), m_Thread(NULL), m_State((LONG)State::Idle), m_Elapsed(0),
    m_Result(S_OK), m_Frame(-1), m_Written(0), m_ClickEnd(0), m_ClickButtons(0), m_InputWindow(NULL), m_Held(0), m_Clicked(0)
{
    ULONG size = 0, fragment = 0;

    m_Path[0] = 0;
    m_Keys.Text[0] = 0;
    RtlGetCompressionWorkSpaceSize(COMPRESSION_FORMAT_LZNT1, &size, &fragment);
    m_Workspace.resize(Max<ULONG>(size, 1));
}

Recorder::~Recorder()
{
    Stop();
    Wait();
}

void Recorder::Wait()
{
    if (m_Thread)
    {
        WaitForSingleObject(m_Thread, INFINITE);
        CloseHandle(m_Thread);
        m_Thread = NULL;
    }
}

bool Recorder::Start(const Target &target, const Settings &settings, HWND notify, UINT message, const wchar_t *path)
{
    if (Now() != State::Idle)
        return false;
    Wait();
    m_Target = target;
    m_Settings = settings;
    m_Notify = notify;
    m_Message = message;
    m_Result = S_OK;
    m_Elapsed = 0;
    m_Frame = -1;
    if (m_Target.From == Source::Window)
        m_Target.Area = FrameOf(m_Target.Window);
    if (path && path[0] ? FAILED(StringCchCopyW(m_Path, ARRAYSIZE(m_Path), path)) :
                          !m_Settings.NewPath(Str(IDS_RECORDING), L"mp4", m_Path))
        return false;
    if (!m_Picture.Resize(Clamp((int)(m_Target.Area.right - m_Target.Area.left), SmallestFilm, LargestFilm) & ~1,
                          Clamp((int)(m_Target.Area.bottom - m_Target.Area.top), SmallestFilm, LargestFilm) & ~1))
        return false;
    m_Picture.Clear(Rgb(0, 0, 0));
    InterlockedExchange(&m_State, (LONG)State::Running);
    m_Thread = CreateThread(NULL, 0, Thread, this, 0, NULL);
    if (!m_Thread)
        InterlockedExchange(&m_State, (LONG)State::Idle);
    return m_Thread != NULL;
}

void Recorder::Pause(bool pause)
{
    InterlockedCompareExchange(&m_State, (LONG)(pause ? State::Paused : State::Running),
                               (LONG)(pause ? State::Running : State::Paused));
}

void Recorder::Stop()
{
    if (InterlockedCompareExchange(&m_State, (LONG)State::Closing, (LONG)State::Running) != (LONG)State::Running)
        InterlockedCompareExchange(&m_State, (LONG)State::Closing, (LONG)State::Paused);
}

void Recorder::WaitFor(HANDLE stop, DWORD milliseconds)
{
    HANDLE either[2] = { m_Thread, stop };

    WaitForMultipleObjects(2, either, FALSE, milliseconds);
}

DWORD WINAPI Recorder::Thread(void *context)
{
    Recorder *self = (Recorder *)context;
    HWND notify = self->m_Notify;
    UINT message = self->m_Message;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    timeBeginPeriod(1);
    self->Run();
    timeEndPeriod(1);
    CoUninitialize();
    InterlockedExchange(&self->m_State, (LONG)State::Idle);
    if (notify)
        PostMessageW(notify, message, 0, 0);
    return 0;
}

HRESULT Recorder::WriteSound(LONGLONG until)
{
    static const int Block = 1024;
    short parts[2][Block * 2];
    BYTE packed[Block];
    HRESULT hr = S_OK;

    while (SUCCEEDED(hr) && (m_Sound[0].IsOpen() || m_Sound[1].IsOpen()) && m_Written + Block <= until)
    {
        for (int i = 0; i < 2; i++)
        {
            m_Sound[i].Read(parts[i], Block);
            if (m_Sound[0].IsOpen() && m_Sound[1].IsOpen())
                m_Side.Add(i ? ChunkType::Microphone : ChunkType::System, NULL, 0, packed,
                           PackSound(&m_Adpcm[i], parts[i], Block, packed));
        }
        for (int i = 0; i < Block * 2; i++)
            parts[0][i] = (short)Clamp(parts[0][i] + parts[1][i], -32768, 32767);
        hr = m_Writer.Sound(parts[0], Block);
        m_Written += Block;
    }
    return hr;
}

int Recorder::ShapeFor(HCURSOR cursor)
{
    ICONINFO info;
    BITMAP shape;
    Bitmap dark, light;
    Shape one;

    for (size_t i = 0; i < m_Cursors.size(); i++)
    {
        if (m_Cursors[i] == cursor)
            return (int)i;
    }
    if (m_Cursors.size() >= 256 || !GetIconInfo(cursor, &info))
        return -1;
    ZeroMemory(&shape, sizeof(shape));
    GetObjectW(info.hbmColor ? info.hbmColor : info.hbmMask, sizeof(shape), &shape);
    one.Head.Width = shape.bmWidth;
    one.Head.Height = info.hbmColor ? shape.bmHeight : shape.bmHeight / 2;
    one.Head.HotX = (int)info.xHotspot;
    one.Head.HotY = (int)info.yHotspot;
    DeleteObject(info.hbmMask);
    if (info.hbmColor)
        DeleteObject(info.hbmColor);
    if (one.Head.Width < 1 || one.Head.Width > 256 || one.Head.Height < 1 || one.Head.Height > 256 ||
        !dark.Resize(one.Head.Width, one.Head.Height) || !light.Resize(one.Head.Width, one.Head.Height))
        return -1;
    dark.Clear(Rgb(0, 0, 0));
    light.Clear(Rgb(255, 255, 255));
    DrawIconEx(dark.Dc, 0, 0, cursor, 0, 0, 0, NULL, DI_NORMAL);
    DrawIconEx(light.Dc, 0, 0, cursor, 0, 0, 0, NULL, DI_NORMAL);
    GdiFlush();
    one.Pixels.resize((size_t)one.Head.Width * (size_t)one.Head.Height);
    for (size_t i = 0; i < one.Pixels.size(); i++)
    {
        int cover = Clamp(255 - (GreenOf(light.Data[i]) - GreenOf(dark.Data[i])), 0, 255);
        one.Pixels[i] = (Pixel)cover << 24 | (Pixel)Min(RedOf(dark.Data[i]), cover) << 16 |
                        (Pixel)Min(GreenOf(dark.Data[i]), cover) << 8 | (Pixel)Min(BlueOf(dark.Data[i]), cover);
    }
    m_Cursors.push_back(cursor);
    m_Shapes.push_back(one);
    m_Side.Add(ChunkType::Shape, &one.Head, sizeof(one.Head), &one.Pixels[0], (DWORD)(one.Pixels.size() * sizeof(Pixel)));
    return (int)m_Shapes.size() - 1;
}

void Recorder::KeepUnder(int layer, int frame, const Box &under)
{
    Box area = { under.Left & ~1, under.Top & ~1, (under.Right + 1) & ~1, (under.Bottom + 1) & ~1 };
    ChunkType type = layer ? ChunkType::KeyPatch : ChunkType::Patch;
    PatchHead &patch = m_Patch[layer];
    ULONGLONG hash = 14695981039346656037ULL;
    ULONG packed;

    assert(!area.Empty());
    assert(area.Width() <= 1024 && area.Height() <= 1024);
    m_Clean.clear();
    for (int y = area.Top; y < area.Bottom; y++)
        m_Clean.insert(m_Clean.end(), m_Picture.Row(y) + area.Left, m_Picture.Row(y) + area.Right);
    for (size_t i = 0; i < m_Clean.size(); i++)
    {
        m_Clean[i] |= 0xFF000000u;
        hash = (hash ^ m_Clean[i]) * 1099511628211ULL;
    }
    if (patch.Frame < 0 || hash != m_PatchHash[layer] || area.Left != patch.X || area.Top != patch.Y ||
        area.Width() != patch.Width || area.Height() != patch.Height)
    {
        ULONG size = (ULONG)(m_Clean.size() * sizeof(Pixel));
        patch.Frame = frame;
        patch.X = area.Left;
        patch.Y = area.Top;
        patch.Width = area.Width();
        patch.Height = area.Height();
        m_PatchHash[layer] = hash;
        m_Packed.resize(size);
        if (RtlCompressBuffer(COMPRESSION_FORMAT_LZNT1, (PUCHAR)&m_Clean[0], size, &m_Packed[0], size - 1, 4096, &packed,
                              &m_Workspace[0]) == 0 && packed && packed < size)
            m_Side.Add(type, &patch, sizeof(patch), &m_Packed[0], packed);
        else
            m_Side.Add(type, &patch, sizeof(patch), &m_Clean[0], size);
    }
}

void Recorder::DrawPointer(int frame)
{
    CURSORINFO info = { sizeof(info) };
    PointerState state = { frame, 0, 0, -1, 0 };
    Box area;

    if (GetCursorInfo(&info) && (info.flags & CURSOR_SHOWING) && info.hCursor)
    {
        RECT place = m_Target.From == Source::Window ? FrameOf(m_Target.Window) : m_Target.Area;
        state.X = info.ptScreenPos.x - place.left;
        state.Y = info.ptScreenPos.y - place.top;
        if (state.X > -64 && state.Y > -64 && state.X < m_Picture.Width + 64 && state.Y < m_Picture.Height + 64)
            state.Shape = ShapeFor(info.hCursor);
    }
    if (m_Clicked)
    {
        m_ClickEnd = frame + (int)m_Settings.Rate / 4;
        m_ClickButtons = m_Clicked;
    }
    if (state.Shape >= 0 && frame <= m_ClickEnd)
        state.Buttons = m_ClickButtons;
    if (m_Pointer.Frame < 0 || state.X != m_Pointer.X || state.Y != m_Pointer.Y || state.Shape != m_Pointer.Shape ||
        state.Buttons != m_Pointer.Buttons)
    {
        m_Side.Add(ChunkType::Pointer, &state, sizeof(state), NULL, 0);
        m_Pointer = state;
    }
    if (state.Shape < 0 || !m_Settings.Pointer)
        return;
    const ShapeHead &head = m_Shapes[(size_t)state.Shape].Head;
    area = MakeBox(state.X - head.HotX, state.Y - head.HotY, head.Width, head.Height);
    if (state.Buttons && m_Settings.Clicks)
    {
        int reach = ClickRadius(1) + 1;
        area.Left = Min(area.Left, state.X - reach);
        area.Top = Min(area.Top, state.Y - reach);
        area.Right = Max(area.Right, state.X + reach);
        area.Bottom = Max(area.Bottom, state.Y + reach);
    }
    area = Intersect(area, m_Picture.Bounds());
    if (area.Empty())
        return;
    KeepUnder(0, frame, area);
    if (state.Buttons && m_Settings.Clicks)
        DrawClick(m_Picture, state.X, state.Y, state.Buttons, 1);
    DrawShape(m_Picture, m_Shapes[(size_t)state.Shape], state.X, state.Y, 1);
}

void Recorder::Watch(bool watch)
{
    RAWINPUTDEVICE devices[] =
    {
        { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_MOUSE, watch ? RIDEV_INPUTSINK : RIDEV_REMOVE, NULL },
        { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_KEYBOARD, watch ? RIDEV_INPUTSINK : RIDEV_REMOVE, NULL }
    };

    if (watch)
    {
        ZeroMemory(m_KeyDown, sizeof(m_KeyDown));
        m_Held = m_Clicked = 0;
        m_InputWindow = CreateWindowExW(0, L"Static", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
        devices[0].hwndTarget = devices[1].hwndTarget = m_InputWindow;
    }
    if (m_InputWindow)
        RegisterRawInputDevices(devices, m_Settings.Keys ? 2 : 1, sizeof(devices[0]));
    if (!watch && m_InputWindow)
    {
        DestroyWindow(m_InputWindow);
        m_InputWindow = NULL;
    }
}

bool Recorder::ReadInput(wchar_t *text, size_t length)
{
    static const struct { int Key; const wchar_t *Name; } Modifiers[] =
    {
        { VK_LWIN, L"Win + " }, { VK_CONTROL, L"Ctrl + " }, { VK_MENU, L"Alt + " }, { VK_SHIFT, L"Shift + " }
    };
    bool pressed = false;
    MSG message;

    m_Clicked = m_Held;
    while (m_InputWindow && PeekMessageW(&message, m_InputWindow, WM_INPUT, WM_INPUT, PM_REMOVE))
    {
        RAWINPUT raw = { { 0 } };
        UINT size = sizeof(raw);
        bool good = GetRawInputData((HRAWINPUT)message.lParam, RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) != (UINT)-1;
        int key = raw.data.keyboard.VKey == VK_RWIN ? VK_LWIN : raw.data.keyboard.VKey;
        bool plain = (key >= '0' && key <= 'Z') || (key >= VK_NUMPAD0 && key <= VK_DIVIDE) || key == VK_SPACE;
        wchar_t name[32] = { (wchar_t)key };
        DefWindowProcW(message.hwnd, message.message, message.wParam, message.lParam);
        if (good && raw.header.dwType == RIM_TYPEMOUSE)
        {
            for (int i = 0; i < 3; i++)
            {
                if (raw.data.mouse.usButtonFlags & (RI_MOUSE_LEFT_BUTTON_DOWN << 2 * i))
                {
                    m_Held |= 1 << i;
                    m_Clicked |= 1 << i;
                }
                if (raw.data.mouse.usButtonFlags & (RI_MOUSE_LEFT_BUTTON_UP << 2 * i))
                    m_Held &= ~(1 << i);
            }
        }
        if (!good || raw.header.dwType != RIM_TYPEKEYBOARD || key >= (int)ARRAYSIZE(m_KeyDown))
            continue;
        bool down = !(raw.data.keyboard.Flags & RI_KEY_BREAK), fresh = down && !m_KeyDown[key];
        m_KeyDown[key] = down;
        if (!fresh || key == VK_SHIFT || key == VK_CONTROL || key == VK_MENU || key == VK_LWIN ||
            (plain && !m_KeyDown[VK_LWIN] && !m_KeyDown[VK_CONTROL] && !m_KeyDown[VK_MENU]))
            continue;
        if (!(key >= '0' && key <= 'Z') &&
            !GetKeyNameTextW(raw.data.keyboard.MakeCode << 16 | (raw.data.keyboard.Flags & RI_KEY_E0 ? 1 << 24 : 0), name,
                             ARRAYSIZE(name)))
            continue;
        text[0] = 0;
        for (size_t i = 0; i < ARRAYSIZE(Modifiers); i++)
        {
            if (m_KeyDown[Modifiers[i].Key])
                StringCchCatW(text, length, Modifiers[i].Name);
        }
        StringCchCatW(text, length, name);
        pressed = true;
    }
    return pressed;
}

void Recorder::DrawKeys(int frame)
{
    if (!m_Keys.Text[0] || frame > m_Keys.Frame + KeyFrames((int)m_Settings.Rate))
        return;
    KeepUnder(1, frame, Intersect(KeyBox(m_Canvas, m_Picture.Width, m_Picture.Height, m_Keys.Text), m_Picture.Bounds()));
    DrawKeyText(m_Canvas, m_Picture, m_Keys.Text);
}

void Recorder::NoteTitle(int frame)
{
    HWND front = m_Target.From == Source::Window ? m_Target.Window : GetForegroundWindow();
    TitleMark mark;

    ZeroMemory(&mark, sizeof(mark));
    mark.Frame = frame;
    if (!front || !InternalGetWindowText(front, mark.Text, ARRAYSIZE(mark.Text)) || !lstrcmpW(mark.Text, m_Title.Text))
        return;
    m_Title = mark;
    m_Side.Add(ChunkType::Title, &mark, sizeof(mark), NULL, 0);
}

void Recorder::Run()
{
    LONGLONG origin, now, pausedAt = 0;
    wchar_t side[MAX_PATH];
    TitleMark keys;
    HRESULT hr;

    ZeroMemory(m_Adpcm, sizeof(m_Adpcm));
    m_Cursors.clear();
    m_Shapes.clear();
    m_Pointer.Frame = m_Patch[0].Frame = m_Patch[1].Frame = -1;
    m_ClickEnd = -1;
    m_Keys.Text[0] = m_Title.Text[0] = 0;
    m_Written = 0;
    StringCchPrintfW(side, ARRAYSIZE(side), L"%s.tmp", m_Path);
    m_Side.Open(side);
    if (m_Settings.System)
        m_Sound[0].Open(true);
    if (m_Settings.Microphone)
        m_Sound[1].Open(false);
    hr = m_Writer.Open(m_Path, m_Picture.Width, m_Picture.Height, m_Settings.Rate,
                       m_Settings.BitRate(m_Picture.Width, m_Picture.Height), m_Sound[0].IsOpen() || m_Sound[1].IsOpen());
    Watch(true);
    origin = Clock();
    m_Sound[0].Restart();
    m_Sound[1].Restart();
    while (SUCCEEDED(hr))
    {
        State state = Now();
        int frame;
        now = Clock();
        if (state == State::Closing && m_Frame >= 0)
            break;
        if (state == State::Paused)
        {
            if (!pausedAt)
                pausedAt = now;
            m_Sound[0].Pump(origin, false);
            m_Sound[1].Pump(origin, false);
            ReadInput(keys.Text, ARRAYSIZE(keys.Text));
            Sleep(10);
            continue;
        }
        if (pausedAt)
        {
            origin += now - pausedAt;
            pausedAt = 0;
        }
        now -= origin;
        InterlockedExchange64(&m_Elapsed, now);
        frame = (int)(now * m_Settings.Rate / Second);
        if (frame <= m_Frame)
        {
            Sleep((DWORD)Clamp<LONGLONG>(((m_Frame + 1) * Second / m_Settings.Rate - now) / 10000, 1, 20));
            continue;
        }
        if (!Grab(m_Target, m_Picture))
        {
            if (m_Frame < 0)
                hr = E_FAIL;
            break;
        }
        NoteTitle(frame);
        ZeroMemory(&keys, sizeof(keys));
        keys.Frame = frame;
        if (ReadInput(keys.Text, ARRAYSIZE(keys.Text)))
        {
            m_Keys = keys;
            m_Side.Add(ChunkType::Keys, &keys, sizeof(keys), NULL, 0);
        }
        DrawPointer(frame);
        DrawKeys(frame);
        hr = m_Writer.Picture(m_Picture, frame);
        m_Frame = frame;
        m_Sound[0].Pump(origin, true);
        m_Sound[1].Pump(origin, true);
        if (SUCCEEDED(hr))
            hr = WriteSound((now - Second / 5) * SoundRate / Second);
    }
    if (SUCCEEDED(hr))
    {
        m_Sound[0].Pump(origin, true);
        m_Sound[1].Pump(origin, true);
        hr = WriteSound((LONGLONG)(m_Frame + 1) * SoundRate / m_Settings.Rate);
    }
    if (SUCCEEDED(hr))
    {
        FilmHead head = { 1, (DWORD)m_Picture.Width, (DWORD)m_Picture.Height, m_Settings.Rate, (DWORD)(m_Frame + 1), 0 };
        head.Sources = (m_Sound[0].IsOpen() ? 1 : 0) | (m_Sound[1].IsOpen() ? 2 : 0) | (m_Settings.Pointer ? 4 : 0) |
                       (m_Settings.Pointer && m_Settings.Clicks ? 8 : 0);
        m_Side.Add(ChunkType::Head, &head, sizeof(head), NULL, 0);
    }
    Watch(false);
    hr = m_Writer.Close(hr, m_Frame + 1);
    m_Sound[0].Close();
    m_Sound[1].Close();
    if (SUCCEEDED(hr))
        m_Side.Append(m_Path);
    else
        DeleteFileW(m_Path);
    m_Side.Close();
    m_Result = hr;
}

}
