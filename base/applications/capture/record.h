/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Grabbing the screen and recording it with its sound
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "film.h"

#include <audioclient.h>
#include <mmdeviceapi.h>

namespace Capture
{

enum class Source : DWORD
{
    Region,
    Window,
    Screen
};

struct Settings
{
    DWORD Size, Video;
    Source From;
    DWORD System, Microphone, Pointer, Clicks, Keys, Rate, Quality, Delay;
    RECT Region;
    wchar_t Folder[MAX_PATH];

    void Load();
    void Save() const;
    UINT32 BitRate(int width, int height) const;
    bool NewPath(const wchar_t *kind, const wchar_t *extension, wchar_t *path) const;
};

extern Settings Options;

struct Target
{
    Source From;
    RECT Area;
    HWND Window;
};

struct TopWindow
{
    HWND Handle;
    RECT Area;
    wchar_t Title[96], Program[64];
};

RECT ScreenArea();
RECT FrameOf(HWND window);
std::vector<TopWindow> ListWindows();
bool Grab(const Target &target, Bitmap &out);
bool Shoot(const Target &target, Bitmap &out);

class SoundInput
{
public:
    SoundInput();
    ~SoundInput() { Close(); }
    bool Open(bool loopback);
    void Close();
    bool IsOpen() const { return m_Client; }
    void Restart();
    void Pump(LONGLONG origin, bool keep);
    void Read(short *out, int count);
    float Level();

private:
    void Convert(const BYTE *data, UINT32 count, bool silent);

    Ref<IAudioClient> m_Client;
    Ref<IAudioCaptureClient> m_Capture;
    WORD m_Channels, m_Bytes;
    bool m_Float;
    DWORD m_Rate;
    double m_Phase;
    short m_Last[2];
    std::vector<short> m_Part, m_Queue;
    LONGLONG m_At;
    volatile LONG m_Peak;
};

enum class State : LONG
{
    Idle,
    Running,
    Paused,
    Closing
};

class Recorder
{
public:
    Recorder();
    ~Recorder();

    bool Start(const Target &target, const Settings &settings, HWND notify, UINT message, const wchar_t *path = NULL);
    void Pause(bool pause);
    void Stop();
    void Wait();
    void WaitFor(HANDLE stop, DWORD milliseconds);
    State Now() const { return (State)m_State; }
    LONGLONG Elapsed() const { return m_Elapsed; }
    int Seconds() const { return (int)(Elapsed() / Second); }
    float Level(int source) { return m_Sound[source].Level(); }
    const wchar_t *Path() const { return m_Path; }
    HRESULT Result() const { return m_Result; }
    int FramesWritten() const { return m_Frame + 1; }

private:
    static DWORD WINAPI Thread(void *context);
    void Run();
    HRESULT WriteSound(LONGLONG until);
    void KeepUnder(int layer, int frame, const Box &under);
    void DrawPointer(int frame);
    void Watch(bool watch);
    bool ReadInput(wchar_t *text, size_t length);
    void DrawKeys(int frame);
    void NoteTitle(int frame);
    int ShapeFor(HCURSOR cursor);

    Target m_Target;
    Settings m_Settings;
    HWND m_Notify;
    UINT m_Message;
    HANDLE m_Thread;
    volatile LONG m_State;
    volatile LONGLONG m_Elapsed;
    HRESULT m_Result;
    wchar_t m_Path[MAX_PATH];

    FilmWriter m_Writer;
    int m_Frame;
    Bitmap m_Picture;
    Canvas m_Canvas;
    SoundInput m_Sound[2];
    AdpcmState m_Adpcm[2];
    LONGLONG m_Written;
    SideWriter m_Side;

    std::vector<HCURSOR> m_Cursors;
    std::vector<Shape> m_Shapes;
    PointerState m_Pointer;
    PatchHead m_Patch[2];
    TitleMark m_Title, m_Keys;
    ULONGLONG m_PatchHash[2];
    int m_ClickEnd, m_ClickButtons;
    HWND m_InputWindow;
    int m_Held, m_Clicked;
    bool m_KeyDown[256];
    std::vector<Pixel> m_Clean;
    std::vector<BYTE> m_Packed, m_Workspace;
};

LONGLONG Clock();

}
