/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Reading films and the extra data a recording carries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "gfx.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <vector>

namespace Capture
{

static const int SoundRate = 48000, PeakRate = 100;
static const LONGLONG Second = 10000000;

template <class T> class Ref
{
public:
    Ref() : m_Pointer(NULL) {}
    ~Ref() { Clear(); }
    void Clear()
    {
        T *held = m_Pointer;
        m_Pointer = NULL;
        if (held)
            held->Release();
    }
    T **Out()
    {
        Clear();
        return &m_Pointer;
    }
    T *Get() const { return m_Pointer; }
    T *operator->() const { return m_Pointer; }
    operator bool() const { return m_Pointer != NULL; }

private:
    Ref(const Ref &);
    Ref &operator=(const Ref &);
    T *m_Pointer;
};

/* A recording ends with a uuid box of chunks, so that the pointer and the two sound sources stay editable. */
enum class ChunkType : DWORD
{
    Head = 'daeH',
    Shape = 'pahS',
    Pointer = 'tniP',
    Patch = 'hctP',
    Keys = 'syeK',
    KeyPatch = 'hctK',
    System = 'mtsS',
    Microphone = 'ciMS',
    Title = 'ltiT'
};

struct ChunkHead
{
    ChunkType Type;
    DWORD Size;
};

struct FilmHead
{
    DWORD Version, Width, Height, Rate, Frames, Sources;
};

struct ShapeHead
{
    int Width, Height, HotX, HotY;
};

struct PointerState
{
    int Frame, X, Y, Shape, Buttons;
};

struct PatchHead
{
    int Frame, X, Y, Width, Height;
};

struct TitleMark
{
    int Frame;
    wchar_t Text[64];
};

inline int KeyFrames(int rate) { return rate * 3 / 2; }

struct Shape
{
    ShapeHead Head;
    std::vector<Pixel> Pixels;
};

struct Patch
{
    PatchHead Head;
    LONGLONG Offset;
    DWORD Size;
};

struct AdpcmState
{
    int Value[2], Index[2];
};

DWORD PackSound(AdpcmState *state, const short *samples, int count, BYTE *out);
void UnpackSound(AdpcmState *state, const BYTE *data, int count, short *samples);

class SideWriter
{
public:
    SideWriter();
    ~SideWriter();
    bool Open(const wchar_t *path);
    void Add(ChunkType type, const void *head, DWORD headSize, const void *data, DWORD size);
    bool Append(const wchar_t *film);
    void Close();

private:
    void Put(const void *data, DWORD size);
    HANDLE m_File;
    LONGLONG m_Size;
    bool m_Good;
};

void DrawShape(Bitmap &target, const Shape &shape, int x, int y, float size);
void DrawClick(Bitmap &target, int x, int y, int buttons, float size);
int ClickRadius(float size);
Box KeyBox(Canvas &canvas, int width, int height, const wchar_t *text);
void DrawKeyText(Canvas &canvas, Bitmap &target, const wchar_t *text);

void ToNv12(const Bitmap &source, BYTE *out, int stride);
void FromNv12(const BYTE *luma, const BYTE *chroma, int stride, Bitmap &target);

class Sound
{
public:
    Sound();
    ~Sound();
    bool Open(LONGLONG capacity);
    void Close();
    bool Add(const short *samples, int count);
    LONGLONG Count() const { return m_Count; }
    int PeakCount() const { return (int)(Count() * PeakRate / SoundRate); }
    const short *Data() const { return m_Data; }

    std::vector<uint8_t> Peaks;

private:
    Sound(const Sound &);
    Sound &operator=(const Sound &);
    HANDLE m_File, m_Map;
    short *m_Data;
    LONGLONG m_Capacity;
    volatile LONGLONG m_Count;
    int m_Peak, m_Seen;
};

class Film
{
public:
    Film();
    ~Film();

    bool Open(const wchar_t *path, bool sound = true);
    void Close();
    bool WaitSound();
    LONGLONG TimeOf(int frame) const { return (LONGLONG)(frame * (double)Second / Rate + 0.5); }
    bool LoadPatch(const Patch &patch, std::vector<Pixel> *pixels);
    const PointerState *PointerAt(int frame) const;
    const Patch *PatchAt(int frame, int layer) const;
    const wchar_t *KeysAt(int frame) const;
    const wchar_t *TitleAt(int frame) const;
    bool Split() const { return (Sources & 3) == 3; }
    bool PointerBurned() const { return (Sources & 4) != 0; }
    bool MarksBurned() const { return (Sources & 8) != 0; }

    wchar_t Path[MAX_PATH];
    bool Picture;
    int Width, Height, Frames;
    float Rate;
    DWORD Sources;
    std::vector<Shape> Shapes;
    std::vector<PointerState> Pointers;
    std::vector<Patch> Patches[2];
    std::vector<TitleMark> Titles, Keys;
    Sound Tracks[2];
    volatile LONG SoundDone;

private:
    bool ReadSide();
    void LoadSound();
    static DWORD WINAPI SoundThread(void *context);

    HANDLE m_File, m_Thread;
    LONGLONG m_SideStart, m_SideEnd;
    volatile LONG m_Stop;
    CRITICAL_SECTION m_Lock;
};

class Decoder
{
public:
    Decoder();
    bool Open(const Film &film);
    bool Get(int frame, Bitmap &out);
    bool Near(int frame, Bitmap &out);
    int Shown() const { return m_Held; }

private:
    bool Seek(int frame);
    bool Next();
    bool Copy(IMFSample *sample, Bitmap &out);
    void ReadLayout();

    const Film *m_Film;
    Ref<IMFSourceReader> m_Reader;
    Ref<IMFSample> m_Sample, m_NextSample;
    int m_Held, m_Next, m_Stride, m_Rows;
    bool m_End;
};

static const int SmallestFilm = 64, LargestFilm = 4096;

class FilmWriter
{
public:
    FilmWriter();
    HRESULT Open(const wchar_t *path, int width, int height, DWORD rate, UINT32 bitRate, bool sound);
    HRESULT Picture(const Bitmap &picture, int frame);
    HRESULT Sound(const short *samples, int count);
    HRESULT Close(HRESULT status, int frames);

private:
    HRESULT Flush(int next);
    Ref<IMFSinkWriter> m_Writer;
    Ref<IMFSample> m_Pending;
    DWORD m_Rate, m_PictureStream, m_SoundStream;
    int m_Frame;
    LONGLONG m_Samples;
};

bool OpenReader(const wchar_t *path, IMFSourceReader **reader);
HRESULT MakeSoundType(const GUID &format, IMFMediaType **type);

}
