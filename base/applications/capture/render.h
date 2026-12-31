/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Drawing, playing and exporting an edited film
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "edit.h"
#include "record.h"

#include <map>

namespace Capture
{

typedef std::vector<std::vector<short> > VoiceList;

void OutputSize(const Film &film, const Cut &cut, int *width, int *height);
float OutputRate(const Film &film, const Cut &cut);
void MixSound(const Film &film, const Edit &edit, const VoiceList &voices, LONGLONG at, short *out, int count);

class Renderer
{
public:
    Renderer();
    bool Open(Film &film);
    bool Draw(const Edit &edit, int frame, Bitmap &out);

private:
    bool DrawJoined(const Edit &edit, int frame, Bitmap &out);
    bool DrawPlain(const Edit &edit, int frame, Bitmap &out);
    void Restore(int layer, int source);
    void RedrawPointer(const Clip &clip, int source);

    Film *m_Film;
    Decoder m_Decoder;
    Canvas m_Canvas;
    Bitmap m_Source, m_Work, m_Before;
    int m_SourceFrame, m_BeforeFrame, m_BeforeVersion;
    std::vector<Pixel> m_Pixels;
};

class SoundOutput
{
public:
    SoundOutput() : m_Size(0), m_Sent(0) {}
    bool Open();
    void Close();
    int Room();
    void Write(const short *samples, int count);
    LONGLONG Played();

private:
    Ref<IAudioClient> m_Client;
    Ref<IAudioRenderClient> m_Render;
    UINT32 m_Size;
    LONGLONG m_Sent;
};

class Player
{
public:
    Player();
    ~Player();

    bool Open(Film &film, HWND notify, UINT message);
    void Close();
    void Show(const Edit &edit, const VoiceList &voices, int frame, int width, int height);
    void Play(const Edit &edit, const VoiceList &voices, int frame);
    void Stop();
    bool Playing() const { return m_Playing != 0; }
    int Frame() const { return m_Frame; }
    void Paint(Canvas &canvas, const Box &box);

private:
    static DWORD WINAPI Thread(void *context);
    void Run();
    void Render(Renderer &renderer, const Edit &edit, int frame);

    Film *m_Film;
    HWND m_Notify;
    UINT m_Message;
    HANDLE m_Thread, m_Wake;
    CRITICAL_SECTION m_Lock;
    Edit m_Edit;
    VoiceList m_Voices;
    int m_Asked, m_Width, m_Height;
    bool m_Dirty, m_Start;
    volatile LONG m_Playing, m_Frame, m_Quit;
    Bitmap m_Front, m_Back;
};

class Thumbs
{
public:
    Thumbs();
    ~Thumbs();

    bool Open(Film &film, HWND notify, UINT message);
    void Close();
    void Begin();
    bool Paint(Canvas &canvas, const Box &box, int frame, bool exact);
    void End();

private:
    static DWORD WINAPI Thread(void *context);
    void Run();

    Film *m_Film;
    HWND m_Notify;
    UINT m_Message;
    HANDLE m_Thread, m_Wake;
    CRITICAL_SECTION m_Lock;
    std::map<int, Bitmap *> m_Held;
    std::vector<int> m_Wanted;
    volatile LONG m_Quit;
};

class Exporter
{
public:
    Exporter();
    ~Exporter();

    bool Start(const wchar_t *film, const Edit &edit, const VoiceList &voices, const wchar_t *path, UINT32 bitRate,
               HWND notify, UINT message, int still = -1);
    void Cancel() { InterlockedExchange(&m_Cancel, 1); }
    void Wait();
    bool Running() const { return m_Running != 0; }
    float Progress() const { return m_Total ? (float)m_Done / m_Total : 0; }
    HRESULT Result() const { return m_Result; }
    const wchar_t *Path() const { return m_Path; }

private:
    static DWORD WINAPI Thread(void *context);
    HRESULT Run();

    wchar_t m_Film[MAX_PATH], m_Path[MAX_PATH];
    Edit m_Edit;
    VoiceList m_Voices;
    UINT32 m_BitRate;
    int m_Still;
    HWND m_Notify;
    UINT m_Message;
    HANDLE m_Thread;
    HRESULT m_Result;
    volatile LONG m_Running, m_Cancel, m_Done, m_Total;
};

}
