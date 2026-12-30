/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Drawing, playing and exporting an edited film
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "render.h"

#include <assert.h>
#include <mferror.h>
#include <strsafe.h>

namespace Capture
{

void OutputSize(const Film &film, const Cut &cut, int *width, int *height)
{
    float part = cut.Saved.Size / 100.0f, wide = Max(1.0f, (cut.Crop[2] - cut.Crop[0]) * film.Width * part);
    float high = Max(1.0f, (cut.Crop[3] - cut.Crop[1]) * film.Height * part);
    float scale = Max(1.0f, SmallestFilm / Min(wide, high));

    *width = (int)(wide + 0.5f);
    *height = (int)(high + 0.5f);
    if (!film.Picture)
    {
        *width = Clamp((int)(wide * scale + 0.5f) & ~1, SmallestFilm, LargestFilm);
        *height = Clamp((int)(high * scale + 0.5f) & ~1, SmallestFilm, LargestFilm);
    }
}

float OutputRate(const Film &film, const Cut &cut)
{
    return cut.Saved.Rate && cut.Saved.Rate < film.Rate ? (float)cut.Saved.Rate : film.Rate;
}

static float JoinVolume(const Edit &edit, int index, double into)
{
    const std::vector<Clip> &clips = edit.Now.Clips;
    float volume = 1, left = (float)(clips[index].Length() - into);

    if (index && clips[index - 1].Next != Join::Cut && into < Edit::JoinFrames)
        volume = (float)into / Edit::JoinFrames;
    if (clips[index].Next != Join::Cut && index + 1 < (int)clips.size() && left < Edit::JoinFrames)
        volume = Min(volume, left / Edit::JoinFrames);
    return volume;
}

void MixSound(const Film &film, const Edit &edit, const VoiceList &voices, LONGLONG at, short *out, int count)
{
    double perFrame = SoundRate / (double)edit.Rate(), start = 0;
    const std::vector<Clip> &clips = edit.Now.Clips;
    int done = 0;

    ZeroMemory(out, (size_t)count * 4);
    for (int index = 0; index < (int)clips.size() && done < count; index++)
    {
        const Clip &clip = clips[index];
        double end = start + clip.Length() * perFrame;
        for (; done < count && at + done < end; done++)
        {
            double into = at + done - start, from = clip.Start * perFrame + into * clip.Speed;
            LONGLONG one = (LONGLONG)from;
            float part = (float)(from - one), sum[2] = { 0, 0 }, volume;
            if (clip.Gap || clip.Muted)
                continue;
            for (int t = 0; t < 2; t++)
            {
                const Sound &track = film.Tracks[t];
                const short *data = track.Data() + 2 * one;
                if (one + 1 >= track.Count() || edit.Now.Quiet[t])
                    continue;
                for (int c = 0; c < 2; c++)
                    sum[c] += data[c] + (data[c + 2] - data[c]) * part;
            }
            volume = clip.Volume * JoinVolume(edit, index, into / perFrame);
            out[2 * done] = (short)Clamp((int)(sum[0] * volume), -32768, 32767);
            out[2 * done + 1] = (short)Clamp((int)(sum[1] * volume), -32768, 32767);
        }
        start = end;
    }
    for (const Item &item : edit.Now.Items)
    {
        int from, to, skipped;
        if (item.What != Kind::Voice || item.Sound < 0 || item.Sound >= (int)voices.size() || edit.Now.Quiet[1] ||
            !edit.VoiceAt(item, &from, &to, &skipped))
            continue;
        const std::vector<short> &voice = voices[(size_t)item.Sound];
        LONGLONG first = (LONGLONG)(from * perFrame), last = Min((LONGLONG)(to * perFrame), at + count);
        LONGLONG shift = (LONGLONG)(skipped * perFrame + item.X0 * (double)SoundRate) - first;
        last = Min(last, (LONGLONG)voice.size() / 2 - shift);
        for (LONGLONG place = Max(first, at); place < last; place++)
        {
            for (int c = 0; c < 2; c++)
            {
                short *sample = &out[2 * (place - at) + c];
                *sample = (short)Clamp((int)(*sample + voice[(size_t)(2 * (place + shift) + c)] * item.Amount), -32768, 32767);
            }
        }
    }
    if (!edit.Now.Fade[0] && !edit.Now.Fade[1])
        return;
    for (int i = 0; i < count; i++)
    {
        float part = edit.FadeAt((at + i) / perFrame);
        out[2 * i] = (short)(out[2 * i] * part);
        out[2 * i + 1] = (short)(out[2 * i + 1] * part);
    }
}

Renderer::Renderer() : m_Film(NULL), m_SourceFrame(-1), m_BeforeFrame(-1), m_BeforeVersion(-1)
{
}

bool Renderer::Open(Film &film)
{
    m_Film = &film;
    m_SourceFrame = m_BeforeFrame = -1;
    return m_Decoder.Open(film);
}

void Renderer::Restore(int layer, int source)
{
    const Patch *patch = m_Film->PatchAt(source, layer);

    if (!patch || !m_Film->LoadPatch(*patch, &m_Pixels))
        return;
    for (int y = 0; y < patch->Head.Height && patch->Head.Y + y < m_Work.Height; y++)
    {
        int width = Min(patch->Head.Width, m_Work.Width - patch->Head.X);
        if (width > 0)
            CopyMemory(m_Work.Row(patch->Head.Y + y) + patch->Head.X, &m_Pixels[(size_t)y * (size_t)patch->Head.Width],
                       (size_t)width * sizeof(Pixel));
    }
}

void Renderer::RedrawPointer(const Clip &clip, int source)
{
    const PointerState *state = m_Film->PointerAt(source);

    if (!state || state->Shape < 0)
        return;
    if (m_Film->PointerBurned())
        Restore(0, source);
    if (clip.Marks && state->Buttons)
        DrawClick(m_Work, state->X, state->Y, state->Buttons, clip.PointerSize);
    if (clip.Pointer)
        DrawShape(m_Work, m_Film->Shapes[(size_t)state->Shape], state->X, state->Y, clip.PointerSize);
}

static void Mosaic(Bitmap &target, const Box &area, int size)
{
    Box box = Intersect(area, target.Bounds());

    for (int y = box.Top; y < box.Bottom; y += size)
    {
        for (int x = box.Left; x < box.Right; x += size)
        {
            Box one = Intersect(MakeBox(x, y, size, size), box);
            unsigned int red = 0, green = 0, blue = 0, count = (unsigned int)(one.Width() * one.Height());
            for (int j = one.Top; j < one.Bottom; j++)
            {
                for (int i = one.Left; i < one.Right; i++)
                {
                    Pixel p = target.Row(j)[i];
                    red += p >> 16 & 255;
                    green += p >> 8 & 255;
                    blue += p & 255;
                }
            }
            Pixel color = Rgb((int)(red / count), (int)(green / count), (int)(blue / count));
            for (int j = one.Top; j < one.Bottom; j++)
            {
                for (int i = one.Left; i < one.Right; i++)
                    target.Row(j)[i] = color;
            }
        }
    }
}

bool Renderer::DrawPlain(const Edit &edit, int frame, Bitmap &out)
{
    Place place = edit.At(frame);
    const Clip &clip = edit.Now.Clips[(size_t)place.Clip];
    const Bitmap *picture = &m_Source;
    float x, y, zoom, width, height;
    const wchar_t *keys;
    bool pointer, change;
    Area from;

    if (clip.Gap)
    {
        out.Clear(Rgb(0, 0, 0));
        return true;
    }
    if (m_SourceFrame != place.Source)
    {
        m_SourceFrame = -1;
        if (!m_Decoder.Get(place.Source, m_Source))
        {
            out.Clear(Rgb(0, 0, 0));
            return false;
        }
        m_SourceFrame = place.Source;
    }
    pointer = !m_Film->Pointers.empty() && (clip.Pointer != m_Film->PointerBurned() ||
              (clip.Pointer && (clip.PointerSize != 1 || clip.Marks != m_Film->MarksBurned())));
    keys = m_Film->KeysAt(place.Source);
    change = pointer || (keys && !clip.Keys);
    for (const Item &item : edit.Now.Items)
        change = change || ((item.What == Kind::Blur || item.What == Kind::Arrow) && place.Source >= item.Start &&
                            place.Source < item.End);
    if (change && m_Work.Resize(m_Source.Width, m_Source.Height))
    {
        CopyMemory(m_Work.Data, m_Source.Data, (size_t)m_Source.Width * (size_t)m_Source.Height * sizeof(Pixel));
        picture = &m_Work;
        if (keys && (pointer || !clip.Keys))
            Restore(1, place.Source);
        if (pointer)
            RedrawPointer(clip, place.Source);
        if (keys && pointer && clip.Keys)
            DrawKeyText(m_Canvas, m_Work, keys);
        for (const Item &item : edit.Now.Items)
        {
            if (place.Source < item.Start || place.Source >= item.End)
                continue;
            float x0 = item.X0 * m_Work.Width, y0 = item.Y0 * m_Work.Height;
            float x1 = item.X1 * m_Work.Width, y1 = item.Y1 * m_Work.Height;
            if (item.What == Kind::Blur)
            {
                Box area = { (int)Min(x0, x1), (int)Min(y0, y1), (int)Max(x0, x1), (int)Max(y0, y1) };
                Mosaic(m_Work, area, Max(4, (int)(item.Amount * m_Work.Height / 20)));
            }
            else if (item.What == Kind::Arrow)
            {
                m_Canvas.Begin(m_Work);
                float wide = Max(2.0f, item.Amount * m_Work.Height);
                Box area = { (int)Min(x0, x1), (int)Min(y0, y1), (int)Max(x0, x1), (int)Max(y0, y1) };
                if (item.Form == Figure::Arrow)
                    m_Canvas.Arrow(x0, y0, x1, y1, wide, item.Color);
                else if (item.Form == Figure::Line)
                    m_Canvas.Line(x0, y0, x1, y1, wide, item.Color);
                else if (item.Form == Figure::Box)
                    m_Canvas.Frame(area, wide, wide, item.Color);
                else
                    m_Canvas.Fill(area, item.Color, 0.35f);
                m_Canvas.End();
            }
        }
    }
    zoom = ZoomAt(edit.Now, place.Source, &x, &y);
    from.Left = edit.Now.Crop[0] * m_Source.Width;
    from.Top = edit.Now.Crop[1] * m_Source.Height;
    from.Right = edit.Now.Crop[2] * m_Source.Width;
    from.Bottom = edit.Now.Crop[3] * m_Source.Height;
    if (zoom > 1)
    {
        width = (from.Right - from.Left) / zoom;
        height = (from.Bottom - from.Top) / zoom;
        x = Clamp(x * m_Source.Width - width / 2, from.Left, from.Right - width);
        y = Clamp(y * m_Source.Height - height / 2, from.Top, from.Bottom - height);
        from.Left = x;
        from.Top = y;
        from.Right = x + width;
        from.Bottom = y + height;
    }
    Stretch(out, out.Bounds(), out.Bounds(), *picture, from);
    for (const Item &item : edit.Now.Items)
    {
        if (item.What != Kind::Text || !item.Text[0] || place.Source < item.Start || place.Source >= item.End)
            continue;
        float size = Max(6.0f, item.Amount * out.Height);
        int across = m_Canvas.TextWidth(item.Text, size, true) + (int)size, down = (int)(size * 1.7f);
        Box box = MakeBox((int)((item.X0 + item.X1) / 2 * out.Width) - across / 2,
                          (int)((item.Y0 + item.Y1) / 2 * out.Height) - down / 2, across, down);
        m_Canvas.Begin(out);
        m_Canvas.Round(box, size * 0.3f, Rgb(16, 20, 28), 0.8f);
        m_Canvas.Text(item.Text, box, size, true, Align::Center, item.Color);
        m_Canvas.End();
    }
    return true;
}

bool Renderer::Draw(const Edit &edit, int frame, Bitmap &out)
{
    float part = edit.FadeAt(frame);
    bool good = DrawJoined(edit, frame, out);

    if (good && part < 1)
    {
        m_Canvas.Begin(out);
        m_Canvas.Fill(out.Bounds(), Rgb(0, 0, 0), 1 - part);
        m_Canvas.End();
    }
    return good;
}

bool Renderer::DrawJoined(const Edit &edit, int frame, Bitmap &out)
{
    Place place = edit.At(frame);
    const std::vector<Clip> &clips = edit.Now.Clips;
    bool good;

    if (!m_Film || !out.Data)
        return false;
    if (place.Clip && clips[(size_t)place.Clip - 1].Next != Join::Cut && place.Offset < Edit::JoinFrames)
    {
        int before = frame - place.Offset - 1;
        float part = (place.Offset + 1.0f) / (Edit::JoinFrames + 1);
        if (m_BeforeFrame != before || m_BeforeVersion != edit.Version() || m_Before.Width != out.Width ||
            m_Before.Height != out.Height)
        {
            if (!m_Before.Resize(out.Width, out.Height) || !DrawPlain(edit, before, m_Before))
                return false;
            m_BeforeFrame = before;
            m_BeforeVersion = edit.Version();
        }
        good = DrawPlain(edit, frame, out);
        if (clips[(size_t)place.Clip - 1].Next == Join::Fade)
        {
            m_Canvas.Begin(out);
            m_Canvas.Image(m_Before, out.Bounds(), 1 - part);
            m_Canvas.End();
        }
        else
        {
            int moved = (int)(out.Width * part * (2 - part));
            for (int y = 0; y < out.Height; y++)
            {
                Pixel *row = out.Row(y);
                MoveMemory(row + out.Width - moved, row, (size_t)moved * sizeof(Pixel));
                CopyMemory(row, m_Before.Row(y) + moved, (size_t)(out.Width - moved) * sizeof(Pixel));
            }
        }
        return good;
    }
    good = DrawPlain(edit, frame, out);
    if (good && clips[(size_t)place.Clip].Next != Join::Cut && place.Offset == clips[(size_t)place.Clip].Length() - 1 &&
        m_Before.Resize(out.Width, out.Height))
    {
        CopyMemory(m_Before.Data, out.Data, (size_t)out.Width * (size_t)out.Height * sizeof(Pixel));
        m_BeforeFrame = frame;
        m_BeforeVersion = edit.Version();
    }
    return good;
}

bool SoundOutput::Open()
{
    WAVEFORMATEX format = { WAVE_FORMAT_PCM, 2, (DWORD)SoundRate, (DWORD)SoundRate * 4, 4, 16, 0 };
    Ref<IMMDeviceEnumerator> devices;
    Ref<IMMDevice> device;

    Close();
    m_Sent = 0;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), NULL, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                   (void **)devices.Out())) &&
        SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eConsole, device.Out())) &&
        SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, NULL, (void **)m_Client.Out())) &&
        SUCCEEDED(m_Client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                       AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, Second / 5, 0, &format, NULL)) &&
        SUCCEEDED(m_Client->GetBufferSize(&m_Size)) &&
        SUCCEEDED(m_Client->GetService(__uuidof(IAudioRenderClient), (void **)m_Render.Out())) &&
        SUCCEEDED(m_Client->Start()))
        return true;
    Close();
    return false;
}

void SoundOutput::Close()
{
    if (m_Client)
        m_Client->Stop();
    m_Render.Clear();
    m_Client.Clear();
}

int SoundOutput::Room()
{
    UINT32 filled;

    return m_Render && SUCCEEDED(m_Client->GetCurrentPadding(&filled)) ? (int)(m_Size - filled) : 0;
}

void SoundOutput::Write(const short *samples, int count)
{
    BYTE *data;

    if (m_Render && SUCCEEDED(m_Render->GetBuffer((UINT32)count, &data)))
    {
        CopyMemory(data, samples, (size_t)count * 4);
        m_Render->ReleaseBuffer((UINT32)count, 0);
        m_Sent += count;
    }
}

LONGLONG SoundOutput::Played()
{
    UINT32 filled = 0;

    return m_Render && SUCCEEDED(m_Client->GetCurrentPadding(&filled)) ? m_Sent - filled : -1;
}

Player::Player() : m_Film(NULL), m_Notify(NULL), m_Message(0), m_Thread(NULL),
    m_Wake(CreateEventW(NULL, FALSE, FALSE, NULL)), m_Asked(0), m_Width(0), m_Height(0), m_Dirty(false), m_Start(false),
    m_Playing(0), m_Frame(0), m_Quit(0)
{
    InitializeCriticalSection(&m_Lock);
}

Player::~Player()
{
    Close();
    CloseHandle(m_Wake);
    DeleteCriticalSection(&m_Lock);
}

bool Player::Open(Film &film, HWND notify, UINT message)
{
    Close();
    m_Film = &film;
    m_Notify = notify;
    m_Message = message;
    m_Quit = m_Playing = 0;
    m_Dirty = m_Start = false;
    m_Front.Resize(0, 0);
    m_Thread = CreateThread(NULL, 0, Thread, this, 0, NULL);
    return m_Thread != NULL;
}

void Player::Close()
{
    if (!m_Thread)
        return;
    InterlockedExchange(&m_Quit, 1);
    InterlockedExchange(&m_Playing, 0);
    SetEvent(m_Wake);
    WaitForSingleObject(m_Thread, INFINITE);
    CloseHandle(m_Thread);
    m_Thread = NULL;
}

void Player::Show(const Edit &edit, const VoiceList &voices, int frame, int width, int height)
{
    EnterCriticalSection(&m_Lock);
    if (m_Edit.Version() != edit.Version())
        m_Edit = edit;
    if (m_Voices.size() != voices.size())
        m_Voices = voices;
    m_Asked = frame;
    m_Width = Max(1, width);
    m_Height = Max(1, height);
    m_Dirty = true;
    LeaveCriticalSection(&m_Lock);
    SetEvent(m_Wake);
}

void Player::Play(const Edit &edit, const VoiceList &voices, int frame)
{
    EnterCriticalSection(&m_Lock);
    m_Edit = edit;
    m_Voices = voices;
    m_Asked = frame;
    m_Start = true;
    LeaveCriticalSection(&m_Lock);
    InterlockedExchange(&m_Frame, frame);
    InterlockedExchange(&m_Playing, 1);
    SetEvent(m_Wake);
}

void Player::Stop()
{
    InterlockedExchange(&m_Playing, 0);
    SetEvent(m_Wake);
}

void Player::Paint(Canvas &canvas, const Box &box)
{
    EnterCriticalSection(&m_Lock);
    if (m_Front.Data)
        canvas.Image(m_Front, box);
    LeaveCriticalSection(&m_Lock);
}

DWORD WINAPI Player::Thread(void *context)
{
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ((Player *)context)->Run();
    CoUninitialize();
    return 0;
}

void Player::Render(Renderer &renderer, const Edit &edit, int frame)
{
    int width, height;

    EnterCriticalSection(&m_Lock);
    width = m_Width;
    height = m_Height;
    LeaveCriticalSection(&m_Lock);
    if (!m_Back.Resize(width, height))
        return;
    renderer.Draw(edit, frame, m_Back);
    EnterCriticalSection(&m_Lock);
    m_Front.Swap(m_Back);
    LeaveCriticalSection(&m_Lock);
    InterlockedExchange(&m_Frame, frame);
    PostMessageW(m_Notify, m_Message, (WPARAM)frame, 0);
}

void Player::Run()
{
    short block[1024 * 2];
    SoundOutput output;
    Renderer renderer;
    VoiceList voices;
    Edit edit;
    LONGLONG start = 0, sent = 0, began = 0;
    int shown = -1, frame;
    bool sound = false, playing = false, dirty;

    renderer.Open(*m_Film);
    while (!m_Quit)
    {
        EnterCriticalSection(&m_Lock);
        dirty = m_Dirty;
        frame = m_Asked;
        if ((dirty || m_Start) && edit.Version() != m_Edit.Version())
            edit = m_Edit;
        if (m_Start)
        {
            voices = m_Voices;
            playing = true;
            start = sent = (LONGLONG)(frame * (double)SoundRate / edit.Rate());
            shown = -1;
        }
        bool fresh = m_Start;
        m_Dirty = m_Start = false;
        LeaveCriticalSection(&m_Lock);
        if (fresh)
        {
            sound = output.Open();
            began = Clock();
        }
        if (playing && !m_Playing)
        {
            output.Close();
            playing = false;
            PostMessageW(m_Notify, m_Message, (WPARAM)(LONG)m_Frame, 0);
        }
        if (!playing)
        {
            if (dirty)
                Render(renderer, edit, frame);
            else
                WaitForSingleObject(m_Wake, INFINITE);
            continue;
        }
        while (sound && output.Room() >= 1024)
        {
            MixSound(*m_Film, edit, voices, sent, block, 1024);
            output.Write(block, 1024);
            sent += 1024;
        }
        LONGLONG played = sound ? output.Played() : -1;
        if (played < 0)
            played = (Clock() - began) * SoundRate / Second;
        frame = (int)((start + played) * (double)edit.Rate() / SoundRate);
        if (frame >= edit.Length())
        {
            Render(renderer, edit, edit.Length() - 1);
            InterlockedExchange(&m_Playing, 0);
            continue;
        }
        if (frame != shown || dirty)
        {
            Render(renderer, edit, frame);
            shown = frame;
        }
        else
            Sleep(3);
    }
    output.Close();
}

static const int ThumbHeight = 90;
static const size_t ThumbLimit = 600;

Thumbs::Thumbs() : m_Film(NULL), m_Notify(NULL), m_Message(0), m_Thread(NULL),
    m_Wake(CreateEventW(NULL, FALSE, FALSE, NULL)), m_Quit(0)
{
    InitializeCriticalSection(&m_Lock);
}

Thumbs::~Thumbs()
{
    Close();
    CloseHandle(m_Wake);
    DeleteCriticalSection(&m_Lock);
}

bool Thumbs::Open(Film &film, HWND notify, UINT message)
{
    Close();
    m_Film = &film;
    m_Notify = notify;
    m_Message = message;
    m_Quit = 0;
    m_Thread = CreateThread(NULL, 0, Thread, this, 0, NULL);
    return m_Thread != NULL;
}

void Thumbs::Close()
{
    if (m_Thread)
    {
        InterlockedExchange(&m_Quit, 1);
        SetEvent(m_Wake);
        WaitForSingleObject(m_Thread, INFINITE);
        CloseHandle(m_Thread);
        m_Thread = NULL;
    }
    for (auto one = m_Held.begin(); one != m_Held.end(); ++one)
        delete one->second;
    m_Held.clear();
    m_Wanted.clear();
}

void Thumbs::Begin()
{
    EnterCriticalSection(&m_Lock);
    m_Wanted.clear();
    LeaveCriticalSection(&m_Lock);
}

bool Thumbs::Paint(Canvas &canvas, const Box &box, int frame, bool exact)
{
    int key = exact ? frame : -1 - frame;
    bool found = false;

    EnterCriticalSection(&m_Lock);
    auto one = m_Held.find(key);
    if (one != m_Held.end())
    {
        found = one->second->Data != NULL;
        if (found)
            canvas.Image(*one->second, box);
    }
    else
        m_Wanted.push_back(key);
    LeaveCriticalSection(&m_Lock);
    return found;
}

void Thumbs::End()
{
    SetEvent(m_Wake);
}

DWORD WINAPI Thumbs::Thread(void *context)
{
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    ((Thumbs *)context)->Run();
    CoUninitialize();
    return 0;
}

void Thumbs::Run()
{
    Decoder decoder;
    Bitmap whole;
    int key = 0;
    bool work;

    decoder.Open(*m_Film);
    while (!m_Quit)
    {
        EnterCriticalSection(&m_Lock);
        work = !m_Wanted.empty();
        if (work)
        {
            size_t best = 0;
            for (size_t i = 1; i < m_Wanted.size(); i++)
            {
                if (m_Wanted[i] >= 0 && (m_Wanted[best] < 0 || m_Wanted[i] < m_Wanted[best]))
                    best = i;
            }
            key = m_Wanted[best];
            m_Wanted.erase(m_Wanted.begin() + (ptrdiff_t)best);
        }
        LeaveCriticalSection(&m_Lock);
        if (!work)
        {
            WaitForSingleObject(m_Wake, INFINITE);
            continue;
        }
        Bitmap *thumb = new Bitmap;
        if (key >= 0 ? decoder.Get(key, whole) : decoder.Near(-1 - key, whole))
        {
            Area from = { 0, 0, (float)whole.Width, (float)whole.Height };
            if (thumb->Resize(Max(1, ThumbHeight * whole.Width / whole.Height), ThumbHeight))
                Stretch(*thumb, thumb->Bounds(), thumb->Bounds(), whole, from);
        }
        EnterCriticalSection(&m_Lock);
        if (m_Held.size() >= ThumbLimit)
        {
            auto spare = key >= 0 ? --m_Held.end() : m_Held.begin();
            if (key >= 0 && spare->first - key < key - m_Held.lower_bound(0)->first)
                spare = m_Held.lower_bound(0);
            delete spare->second;
            m_Held.erase(spare);
        }
        Bitmap *&held = m_Held[key];
        delete held;
        held = thumb;
        LeaveCriticalSection(&m_Lock);
        PostMessageW(m_Notify, m_Message, (WPARAM)-1, 0);
    }
}

Exporter::Exporter() : m_BitRate(0), m_Notify(NULL), m_Message(0), m_Thread(NULL), m_Result(S_OK), m_Running(0),
    m_Cancel(0), m_Done(0), m_Total(0)
{
    m_Film[0] = m_Path[0] = 0;
}

Exporter::~Exporter()
{
    Cancel();
    Wait();
}

void Exporter::Wait()
{
    if (!m_Thread)
        return;
    WaitForSingleObject(m_Thread, INFINITE);
    CloseHandle(m_Thread);
    m_Thread = NULL;
}

bool Exporter::Start(const wchar_t *film, const Edit &edit, const VoiceList &voices, const wchar_t *path, UINT32 bitRate,
                     HWND notify, UINT message, int still)
{
    if (m_Running)
        return false;
    Wait();
    StringCchCopyW(m_Film, ARRAYSIZE(m_Film), film);
    StringCchCopyW(m_Path, ARRAYSIZE(m_Path), path);
    m_Edit = edit;
    m_Voices = voices;
    m_BitRate = bitRate;
    m_Still = still;
    m_Notify = notify;
    m_Message = message;
    m_Cancel = m_Done = m_Total = 0;
    InterlockedExchange(&m_Running, 1);
    m_Thread = CreateThread(NULL, 0, Thread, this, 0, NULL);
    if (!m_Thread)
        InterlockedExchange(&m_Running, 0);
    return m_Thread != NULL;
}

DWORD WINAPI Exporter::Thread(void *context)
{
    Exporter *self = (Exporter *)context;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    self->m_Result = self->Run();
    CoUninitialize();
    InterlockedExchange(&self->m_Running, 0);
    PostMessageW(self->m_Notify, self->m_Message, 0, 0);
    return 0;
}

HRESULT Exporter::Run()
{
    short block[1024 * 2];
    Film film;
    Renderer renderer;
    FilmWriter writer;
    Bitmap picture;
    LONGLONG sent = 0;
    int width, height, length;
    float rate;
    bool sound;
    HRESULT hr;

    if (!film.Open(m_Film) || !renderer.Open(film))
        return E_FAIL;
    OutputSize(film, m_Edit.Now, &width, &height);
    rate = OutputRate(film, m_Edit.Now);
    length = Max(1, (int)(m_Edit.Length() * (double)rate / film.Rate + 0.5));
    InterlockedExchange(&m_Total, length);
    if (!picture.Resize(width, height))
        return E_OUTOFMEMORY;
    if (film.Picture || m_Still >= 0)
    {
        InterlockedExchange(&m_Done, 1);
        return renderer.Draw(m_Edit, Max(0, m_Still), picture) && SavePicture(m_Path, picture) ? S_OK : E_FAIL;
    }
    while (!film.SoundDone && !m_Cancel)
        Sleep(10);
    sound = film.Tracks[0].Count() || film.Tracks[1].Count() || !m_Voices.empty();
    hr = writer.Open(m_Path, width, height, (DWORD)(rate + 0.5f), m_BitRate, sound);
    for (int frame = 0; frame < length && SUCCEEDED(hr); frame++)
    {
        if (m_Cancel)
        {
            hr = HRESULT_FROM_WIN32(ERROR_CANCELLED);
            break;
        }
        renderer.Draw(m_Edit, Min(m_Edit.Length() - 1, (int)(frame * (double)film.Rate / rate)), picture);
        hr = writer.Picture(picture, frame);
        for (LONGLONG until = (LONGLONG)((frame + 1) * (double)SoundRate / rate);
             SUCCEEDED(hr) && sound && sent < until; sent += 1024)
        {
            MixSound(film, m_Edit, m_Voices, sent, block, 1024);
            hr = writer.Sound(block, 1024);
        }
        InterlockedExchange(&m_Done, frame + 1);
    }
    hr = writer.Close(hr, length);
    if (FAILED(hr))
        DeleteFileW(m_Path);
    return hr;
}

}
