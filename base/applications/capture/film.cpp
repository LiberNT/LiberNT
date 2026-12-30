/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Reading films and the extra data a recording carries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "film.h"

#include <assert.h>
#include <initguid.h>
#include <mferror.h>
#include <strsafe.h>

extern "C"
{
NTSYSAPI LONG NTAPI RtlDecompressBuffer(USHORT format, PUCHAR out, ULONG outSize, PUCHAR data, ULONG size, PULONG done);
}

namespace Capture
{

static const GUID SideGuid = { 0x6c6e7463, 0x4e54, 0x4c42, { 0x83, 0x51, 0x3b, 0x6d, 0x0e, 0x92, 0x5a, 0x17 } };

static const short Steps[89] =
{
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
    118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
    1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
    6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767
};
static const signed char StepMoves[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

static int UnpackOne(AdpcmState *state, int channel, int code)
{
    int step = Steps[state->Index[channel]], change = step >> 3;

    if (code & 4)
        change += step;
    if (code & 2)
        change += step >> 1;
    if (code & 1)
        change += step >> 2;
    state->Value[channel] = Clamp(state->Value[channel] + (code & 8 ? -change : change), -32768, 32767);
    state->Index[channel] = Clamp(state->Index[channel] + StepMoves[code & 7], 0, 88);
    return state->Value[channel];
}

DWORD PackSound(AdpcmState *state, const short *samples, int count, BYTE *out)
{
    for (int i = 0; i < count; i++)
    {
        int codes[2];
        for (int c = 0; c < 2; c++)
        {
            int step = Steps[state->Index[c]], away = samples[2 * i + c] - state->Value[c];
            int code = away < 0 ? 8 : 0;
            away = Min((away < 0 ? -away : away) * 4 / step, 7);
            codes[c] = code | away;
            UnpackOne(state, c, codes[c]);
        }
        out[i] = (BYTE)(codes[0] | codes[1] << 4);
    }
    return (DWORD)count;
}

void UnpackSound(AdpcmState *state, const BYTE *data, int count, short *samples)
{
    for (int i = 0; i < count; i++)
    {
        samples[2 * i] = (short)UnpackOne(state, 0, data[i] & 15);
        samples[2 * i + 1] = (short)UnpackOne(state, 1, data[i] >> 4);
    }
}

SideWriter::SideWriter() : m_File(INVALID_HANDLE_VALUE), m_Size(0), m_Good(false)
{
}

SideWriter::~SideWriter()
{
    Close();
}

void SideWriter::Close()
{
    if (m_File != INVALID_HANDLE_VALUE)
        CloseHandle(m_File);
    m_File = INVALID_HANDLE_VALUE;
    m_Good = false;
}

bool SideWriter::Open(const wchar_t *path)
{
    m_File = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    m_Size = 0;
    m_Good = m_File != INVALID_HANDLE_VALUE;
    return m_Good;
}

void SideWriter::Put(const void *data, DWORD size)
{
    DWORD done;

    if (m_Good && size)
        m_Good = WriteFile(m_File, data, size, &done, NULL) && done == size;
    m_Size += size;
}

void SideWriter::Add(ChunkType type, const void *head, DWORD headSize, const void *data, DWORD size)
{
    ChunkHead chunk = { type, headSize + size };

    Put(&chunk, sizeof(chunk));
    Put(head, headSize);
    Put(data, size);
}

struct SideFoot
{
    ULONGLONG Size;
    GUID Id;
};

bool SideWriter::Append(const wchar_t *film)
{
    static BYTE buffer[65536];
    SideFoot foot = { (ULONGLONG)m_Size, SideGuid };
    ULONGLONG total = 32 + (ULONGLONG)m_Size + sizeof(foot);
    BYTE box[32] = { 0, 0, 0, 1, 'u', 'u', 'i', 'd' };
    HANDLE file;
    DWORD got, done;
    LARGE_INTEGER end, start = { { 0, 0 } };
    bool good = m_Good;

    if (!good)
        return false;
    for (int i = 0; i < 8; i++)
        box[8 + i] = (BYTE)(total >> (56 - 8 * i));
    CopyMemory(box + 16, &SideGuid, sizeof(SideGuid));
    file = CreateFileW(film, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    good = GetFileSizeEx(file, &end) && SetFilePointerEx(file, end, NULL, FILE_BEGIN) &&
           SetFilePointerEx(m_File, start, NULL, FILE_BEGIN) && WriteFile(file, box, sizeof(box), &done, NULL);
    while (good && ReadFile(m_File, buffer, sizeof(buffer), &got, NULL) && got)
        good = WriteFile(file, buffer, got, &done, NULL) && done == got;
    good = good && WriteFile(file, &foot, sizeof(foot), &done, NULL) && done == sizeof(foot);
    if (!good && SetFilePointerEx(file, end, NULL, FILE_BEGIN))
        SetEndOfFile(file);
    CloseHandle(file);
    return good;
}

void DrawShape(Bitmap &target, const Shape &shape, int x, int y, float size)
{
    int width = (int)(shape.Head.Width * size + 0.5f), height = (int)(shape.Head.Height * size + 0.5f);

    x -= (int)(shape.Head.HotX * size + 0.5f);
    y -= (int)(shape.Head.HotY * size + 0.5f);
    for (int j = Max(0, -y); j < height && y + j < target.Height; j++)
    {
        for (int i = Max(0, -x); i < width && x + i < target.Width; i++)
        {
            float u = Clamp((i + 0.5f) / size - 0.5f, 0.0f, shape.Head.Width - 1.0f);
            float v = Clamp((j + 0.5f) / size - 0.5f, 0.0f, shape.Head.Height - 1.0f);
            int left = (int)u, top = (int)v, right = Min(left + 1, shape.Head.Width - 1);
            const Pixel *up = &shape.Pixels[(size_t)top * (size_t)shape.Head.Width];
            const Pixel *down = &shape.Pixels[(size_t)Min(top + 1, shape.Head.Height - 1) * (size_t)shape.Head.Width];
            Pixel *to = target.Row(y + j) + x + i, result = 0xFF000000u;
            float part[4];
            int cover;
            u -= left;
            v -= top;
            part[0] = (1 - u) * (1 - v);
            part[1] = u * (1 - v);
            part[2] = (1 - u) * v;
            part[3] = u * v;
#define SAMPLE(shift) ((up[left] >> (shift) & 255) * part[0] + (up[right] >> (shift) & 255) * part[1] + \
                       (down[left] >> (shift) & 255) * part[2] + (down[right] >> (shift) & 255) * part[3])
            cover = 255 - (int)(SAMPLE(24) + 0.5f);
            for (int shift = 0; shift < 24; shift += 8)
                result |= (Pixel)Min(255, (int)(SAMPLE(shift) + 0.5f) + (int)(*to >> shift & 255) * cover / 255) << shift;
#undef SAMPLE
            *to = result;
        }
    }
}

int ClickRadius(float size)
{
    return (int)(22 * size + 0.5f);
}

static float KeySize(int height) { return Clamp(height / 32.0f, 14.0f, 40.0f); }

Box KeyBox(Canvas &canvas, int width, int height, const wchar_t *text)
{
    float size = KeySize(height);
    int across = Min(1020, canvas.TextWidth(text, size, true) + (int)(size * 1.6f)), down = (int)(size * 2);

    return MakeBox((width - across) / 2, height - down - (int)size, across, down);
}

void DrawKeyText(Canvas &canvas, Bitmap &target, const wchar_t *text)
{
    float size = KeySize(target.Height);
    Box box = KeyBox(canvas, target.Width, target.Height, text);

    canvas.Begin(target);
    canvas.Round(box, size * 0.4f, Rgb(16, 20, 28), 0.85f);
    canvas.Text(text, box, size, true, Align::Center, Rgb(255, 255, 255));
    canvas.End();
}

void DrawClick(Bitmap &target, int x, int y, int buttons, float size)
{
    int radius = ClickRadius(size);
    int red = buttons & 1 ? 255 : 90, green = buttons & 1 ? 196 : 180, blue = buttons & 1 ? 40 : 255;

    for (int j = Max(-radius, -y); j <= radius && y + j < target.Height; j++)
    {
        for (int i = Max(-radius, -x); i <= radius && x + i < target.Width; i++)
        {
            int away = i * i + j * j, inner = (radius - 3) * (radius - 3);
            Pixel *to = target.Row(y + j) + x + i;
            if (away <= radius * radius)
                *to = Mix(*to, Rgb(red, green, blue), away >= inner ? 0.85f : 0.3f);
        }
    }
}

void ToNv12(const Bitmap &source, BYTE *out, int stride)
{
    BYTE *chroma = out + (size_t)stride * (size_t)source.Height;

    for (int y = 0; y < source.Height; y++)
    {
        const Pixel *row = source.Row(y);
        BYTE *luma = out + (size_t)y * (size_t)stride;
        for (int x = 0; x < source.Width; x++)
        {
            Pixel p = row[x];
            luma[x] = (BYTE)(((p >> 16 & 255) * 47 + (p >> 8 & 255) * 157 + (p & 255) * 16 + 4224) >> 8);
        }
    }
    for (int y = 0; y + 1 < source.Height; y += 2, chroma += stride)
    {
        const Pixel *up = source.Row(y), *down = source.Row(y + 1);
        for (int x = 0; x + 1 < source.Width; x += 2)
        {
            Pixel a = up[x], b = up[x + 1], c = down[x], d = down[x + 1];
            unsigned int even = (a & 0xFF00FF) + (b & 0xFF00FF) + (c & 0xFF00FF) + (d & 0xFF00FF);
            int red = (int)(even >> 16), blue = (int)(even & 0xFFFF);
            int green = (int)((a >> 8 & 255) + (b >> 8 & 255) + (c >> 8 & 255) + (d >> 8 & 255));
            chroma[x] = (BYTE)((-26 * red - 86 * green + 112 * blue + 131584) >> 10);
            chroma[x + 1] = (BYTE)((112 * red - 102 * green - 10 * blue + 131584) >> 10);
        }
    }
}

static inline int Byte(int value)
{
    return value < 0 ? 0 : value > 255 ? 255 : value;
}

void FromNv12(const BYTE *luma, const BYTE *chroma, int stride, Bitmap &target)
{
    for (int y = 0; y < target.Height; y++)
    {
        const BYTE *one = luma + (size_t)y * (size_t)stride, *two = chroma + (size_t)(y / 2) * (size_t)stride;
        Pixel *row = target.Row(y);
        for (int x = 0; x < target.Width; x++)
        {
            int c = (one[x] - 16) * 298 + 128, d = two[x & ~1] - 128, e = two[x | 1] - 128;
            row[x] = 0xFF000000u | (Pixel)Byte((c + 459 * e) >> 8) << 16 |
                     (Pixel)Byte((c - 55 * d - 136 * e) >> 8) << 8 | (Pixel)Byte((c + 541 * d) >> 8);
        }
    }
}

Sound::Sound() : m_File(INVALID_HANDLE_VALUE), m_Map(NULL), m_Data(NULL), m_Capacity(0), m_Count(0), m_Peak(0), m_Seen(0)
{
}

Sound::~Sound()
{
    Close();
}

void Sound::Close()
{
    if (m_Data)
        UnmapViewOfFile(m_Data);
    if (m_Map)
        CloseHandle(m_Map);
    if (m_File != INVALID_HANDLE_VALUE)
        CloseHandle(m_File);
    m_File = INVALID_HANDLE_VALUE;
    m_Map = NULL;
    m_Data = NULL;
    m_Capacity = m_Count = 0;
    m_Peak = m_Seen = 0;
    Peaks.clear();
}

bool Sound::Open(LONGLONG capacity)
{
    wchar_t folder[MAX_PATH], path[MAX_PATH];
    LARGE_INTEGER size;

    Close();
    if (capacity < 1 || !GetTempPathW(ARRAYSIZE(folder), folder) || !GetTempFileNameW(folder, L"snd", 0, path))
        return false;
    m_File = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    size.QuadPart = capacity * 4;
    if (m_File != INVALID_HANDLE_VALUE)
        m_Map = CreateFileMappingW(m_File, NULL, PAGE_READWRITE, (DWORD)size.HighPart, size.LowPart, NULL);
    if (m_Map)
        m_Data = (short *)MapViewOfFile(m_Map, FILE_MAP_WRITE, 0, 0, 0);
    if (!m_Data)
    {
        Close();
        return false;
    }
    m_Capacity = capacity;
    Peaks.reserve((size_t)(capacity * PeakRate / SoundRate) + 2);
    return true;
}

bool Sound::Add(const short *samples, int count)
{
    count = (int)Min<LONGLONG>(count, m_Capacity - m_Count);
    if (count < 1)
        return false;
    CopyMemory(m_Data + m_Count * 2, samples, (size_t)count * 4);
    for (int i = 0; i < count; i++)
    {
        int left = samples[2 * i], right = samples[2 * i + 1];
        m_Peak = Max(m_Peak, Max(left < 0 ? -left : left, right < 0 ? -right : right));
        if (++m_Seen == SoundRate / PeakRate)
        {
            Peaks.push_back((uint8_t)Min(255, m_Peak >> 7));
            m_Peak = m_Seen = 0;
        }
    }
    InterlockedExchange64(&m_Count, m_Count + count);
    return true;
}

Film::Film() : Picture(false), Width(0), Height(0), Frames(0), Rate(30), Sources(0), SoundDone(0),
    m_File(INVALID_HANDLE_VALUE), m_Thread(NULL), m_SideStart(0), m_SideEnd(0), m_Stop(0)
{
    Path[0] = 0;
    InitializeCriticalSection(&m_Lock);
}

Film::~Film()
{
    Close();
    DeleteCriticalSection(&m_Lock);
}

void Film::Close()
{
    if (m_Thread)
    {
        InterlockedExchange(&m_Stop, 1);
        WaitForSingleObject(m_Thread, INFINITE);
        CloseHandle(m_Thread);
    }
    if (m_File != INVALID_HANDLE_VALUE)
        CloseHandle(m_File);
    m_Thread = NULL;
    m_File = INVALID_HANDLE_VALUE;
    m_Stop = 0;
    SoundDone = 0;
    Tracks[0].Close();
    Tracks[1].Close();
    Shapes.clear();
    Pointers.clear();
    Patches[0].clear();
    Patches[1].clear();
    Keys.clear();
    Titles.clear();
    Sources = 0;
    Frames = 0;
    Path[0] = 0;
}

bool Film::WaitSound()
{
    if (m_Thread)
        WaitForSingleObject(m_Thread, INFINITE);
    return SoundDone != 0;
}

static bool ReadAt(HANDLE file, LONGLONG offset, void *data, DWORD size)
{
    LARGE_INTEGER at;
    DWORD done;

    at.QuadPart = offset;
    return SetFilePointerEx(file, at, NULL, FILE_BEGIN) && ReadFile(file, data, size, &done, NULL) && done == size;
}

bool Film::ReadSide()
{
    LARGE_INTEGER size;
    SideFoot foot;
    ChunkHead chunk;
    FilmHead head;
    LONGLONG at;

    if (!GetFileSizeEx(m_File, &size) || size.QuadPart < (LONGLONG)sizeof(foot) ||
        !ReadAt(m_File, size.QuadPart - (LONGLONG)sizeof(foot), &foot, sizeof(foot)) || !IsEqualGUID(foot.Id, SideGuid) ||
        foot.Size > (ULONGLONG)size.QuadPart - sizeof(foot))
        return false;
    m_SideEnd = size.QuadPart - (LONGLONG)sizeof(foot);
    m_SideStart = m_SideEnd - (LONGLONG)foot.Size;
    for (at = m_SideStart; at + (LONGLONG)sizeof(chunk) <= m_SideEnd && ReadAt(m_File, at, &chunk, sizeof(chunk));
         at += chunk.Size)
    {
        at += sizeof(chunk);
        if (chunk.Size > m_SideEnd - at)
            break;
        if (chunk.Type == ChunkType::Head && chunk.Size == sizeof(head) && ReadAt(m_File, at, &head, sizeof(head)) &&
            head.Version == 1 && head.Rate >= 1 && head.Rate <= 240 && head.Frames >= 1 && head.Frames < 0x1000000)
        {
            Rate = (float)head.Rate;
            Frames = (int)head.Frames;
            Sources = head.Sources;
        }
        else if (chunk.Type == ChunkType::Shape && chunk.Size >= sizeof(ShapeHead))
        {
            Shape shape;
            if (!ReadAt(m_File, at, &shape.Head, sizeof(shape.Head)) || shape.Head.Width < 1 || shape.Head.Width > 512 ||
                shape.Head.Height < 1 || shape.Head.Height > 512 ||
                chunk.Size != sizeof(ShapeHead) + (DWORD)(shape.Head.Width * shape.Head.Height) * sizeof(Pixel))
                break;
            shape.Pixels.resize((size_t)shape.Head.Width * (size_t)shape.Head.Height);
            if (!ReadAt(m_File, at + (LONGLONG)sizeof(ShapeHead), &shape.Pixels[0], chunk.Size - sizeof(ShapeHead)))
                break;
            Shapes.push_back(shape);
        }
        else if (chunk.Type == ChunkType::Pointer && chunk.Size == sizeof(PointerState))
        {
            PointerState state;
            if (!ReadAt(m_File, at, &state, sizeof(state)) || state.Shape >= (int)Shapes.size() ||
                (!Pointers.empty() && state.Frame <= Pointers.back().Frame))
                break;
            Pointers.push_back(state);
        }
        else if ((chunk.Type == ChunkType::Title || chunk.Type == ChunkType::Keys) && chunk.Size == sizeof(TitleMark))
        {
            std::vector<TitleMark> &marks = chunk.Type == ChunkType::Keys ? Keys : Titles;
            TitleMark mark;
            if (!ReadAt(m_File, at, &mark, sizeof(mark)) || (!marks.empty() && mark.Frame <= marks.back().Frame))
                break;
            mark.Text[ARRAYSIZE(mark.Text) - 1] = 0;
            marks.push_back(mark);
        }
        else if ((chunk.Type == ChunkType::Patch || chunk.Type == ChunkType::KeyPatch) && chunk.Size > sizeof(PatchHead))
        {
            std::vector<Patch> &patches = Patches[chunk.Type == ChunkType::KeyPatch];
            Patch patch;
            if (!ReadAt(m_File, at, &patch.Head, sizeof(patch.Head)) || patch.Head.Width < 1 ||
                patch.Head.Width > 1024 || patch.Head.Height < 1 || patch.Head.Height > 1024 || patch.Head.X < 0 ||
                patch.Head.Y < 0 || (!patches.empty() && patch.Head.Frame <= patches.back().Head.Frame))
                break;
            patch.Offset = at + (LONGLONG)sizeof(PatchHead);
            patch.Size = chunk.Size - sizeof(PatchHead);
            patches.push_back(patch);
        }
    }
    return Frames > 0;
}

bool OpenReader(const wchar_t *path, IMFSourceReader **reader)
{
    return SUCCEEDED(MFCreateSourceReaderFromURL(path, NULL, reader));
}

HRESULT MakeSoundType(const GUID &format, IMFMediaType **type)
{
    HRESULT hr = MFCreateMediaType(type);

    if (FAILED(hr))
        return hr;
    (*type)->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    (*type)->SetGUID(MF_MT_SUBTYPE, format);
    (*type)->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    (*type)->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, SoundRate);
    (*type)->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    if (IsEqualGUID(format, MFAudioFormat_PCM))
    {
        (*type)->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        return (*type)->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, SoundRate * 4);
    }
    return (*type)->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
}

bool Film::Open(const wchar_t *path, bool sound)
{
    Ref<IMFSourceReader> reader;
    Ref<IMFMediaType> type;
    const wchar_t *dot = wcsrchr(path, L'.');
    PROPVARIANT length;
    UINT64 size = 0, rate = 0;

    Close();
    Picture = dot && (!lstrcmpiW(dot, L".png") || !lstrcmpiW(dot, L".jpg") || !lstrcmpiW(dot, L".jpeg") ||
                      !lstrcmpiW(dot, L".bmp"));
    if (Picture)
    {
        Bitmap picture;
        if (!LoadPicture(path, picture))
            return false;
        Width = picture.Width;
        Height = picture.Height;
        Frames = 1;
        Rate = 30;
        StringCchCopyW(Path, ARRAYSIZE(Path), path);
        InterlockedExchange(&SoundDone, 1);
        return true;
    }
    if (!OpenReader(path, reader.Out()) ||
        FAILED(reader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, type.Out())) ||
        FAILED(type->GetUINT64(MF_MT_FRAME_SIZE, &size)) || !(size >> 32) || !(UINT32)size)
        return false;
    Width = (int)(size >> 32);
    Height = (int)(UINT32)size;
    Rate = 30;
    if (SUCCEEDED(type->GetUINT64(MF_MT_FRAME_RATE, &rate)) && (UINT32)rate && rate >> 32)
        Rate = Clamp((float)(rate >> 32) / (UINT32)rate, 1.0f, 240.0f);
    m_File = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                         0, NULL);
    if (m_File == INVALID_HANDLE_VALUE)
        return false;
    if (!ReadSide())
    {
        PropVariantInit(&length);
        if (FAILED(reader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &length)))
            return false;
        Frames = Max(1, (int)((double)length.uhVal.QuadPart * Rate / Second + 0.5));
    }
    StringCchCopyW(Path, ARRAYSIZE(Path), path);
    if (sound)
        m_Thread = CreateThread(NULL, 0, SoundThread, this, 0, NULL);
    return true;
}

DWORD WINAPI Film::SoundThread(void *context)
{
    Film *self = (Film *)context;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    self->LoadSound();
    InterlockedExchange(&self->SoundDone, 1);
    CoUninitialize();
    return 0;
}

void Film::LoadSound()
{
    LONGLONG capacity = (LONGLONG)(Frames / (double)Rate * SoundRate) + 2 * SoundRate;
    Ref<IMFSourceReader> reader;
    Ref<IMFMediaType> type;

    if (Split())
    {
        AdpcmState states[2];
        std::vector<BYTE> packed;
        std::vector<short> samples;
        ChunkHead chunk = { ChunkType::Head, 0 };
        bool good = true;

        ZeroMemory(states, sizeof(states));
        if (!Tracks[0].Open(capacity) || !Tracks[1].Open(capacity))
            return;
        for (LONGLONG at = m_SideStart; good && !m_Stop && at + (LONGLONG)sizeof(chunk) <= m_SideEnd; at += chunk.Size)
        {
            EnterCriticalSection(&m_Lock);
            good = ReadAt(m_File, at, &chunk, sizeof(chunk));
            at += sizeof(chunk);
            good = good && chunk.Size <= m_SideEnd - at;
            if (good && chunk.Size && (chunk.Type == ChunkType::System || chunk.Type == ChunkType::Microphone))
            {
                packed.resize(chunk.Size);
                good = ReadAt(m_File, at, &packed[0], chunk.Size);
            }
            else
                packed.clear();
            LeaveCriticalSection(&m_Lock);
            if (!good || packed.empty())
                continue;
            int track = chunk.Type == ChunkType::Microphone;
            samples.resize(packed.size() * 2);
            UnpackSound(&states[track], &packed[0], (int)packed.size(), &samples[0]);
            Tracks[track].Add(&samples[0], (int)packed.size());
        }
        return;
    }
    if (!OpenReader(Path, reader.Out()) || FAILED(MakeSoundType(MFAudioFormat_PCM, type.Out())))
        return;
    reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
    if (FAILED(reader->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE)) ||
        FAILED(reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, type.Get())) ||
        !Tracks[0].Open(capacity))
        return;
    while (!m_Stop)
    {
        Ref<IMFSample> sample;
        Ref<IMFMediaBuffer> buffer;
        BYTE *data;
        DWORD flags = 0, size;
        if (FAILED(reader->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &flags, NULL, sample.Out())) ||
            flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR))
            break;
        if (!sample || FAILED(sample->ConvertToContiguousBuffer(buffer.Out())) ||
            FAILED(buffer->Lock(&data, NULL, &size)))
            continue;
        Tracks[0].Add((const short *)data, (int)(size / 4));
        buffer->Unlock();
    }
}

bool Film::LoadPatch(const Patch &patch, std::vector<Pixel> *pixels)
{
    std::vector<BYTE> packed(patch.Size);
    size_t count = (size_t)patch.Head.Width * (size_t)patch.Head.Height;
    ULONG done = 0;
    bool good;

    pixels->resize(count);
    EnterCriticalSection(&m_Lock);
    good = ReadAt(m_File, patch.Offset, &packed[0], patch.Size);
    LeaveCriticalSection(&m_Lock);
    if (good && patch.Size == count * sizeof(Pixel))
        CopyMemory(&(*pixels)[0], &packed[0], patch.Size);
    else if (good)
        good = RtlDecompressBuffer(COMPRESSION_FORMAT_LZNT1, (PUCHAR)&(*pixels)[0], (ULONG)(count * sizeof(Pixel)),
                                   &packed[0], patch.Size, &done) >= 0 && done == count * sizeof(Pixel);
    return good;
}

template <class T> static const T *LastBefore(const std::vector<T> &list, int frame, int (*frameOf)(const T &))
{
    size_t low = 0, high = list.size();

    while (low < high)
    {
        size_t middle = (low + high) / 2;
        if (frameOf(list[middle]) <= frame)
            low = middle + 1;
        else
            high = middle;
    }
    return low ? &list[low - 1] : NULL;
}

static int FrameOfPointer(const PointerState &state) { return state.Frame; }
static int FrameOfPatch(const Patch &patch) { return patch.Head.Frame; }
static int FrameOfTitle(const TitleMark &mark) { return mark.Frame; }

const PointerState *Film::PointerAt(int frame) const
{
    return LastBefore(Pointers, frame, FrameOfPointer);
}

const Patch *Film::PatchAt(int frame, int layer) const
{
    return LastBefore(Patches[layer], frame, FrameOfPatch);
}

const wchar_t *Film::KeysAt(int frame) const
{
    const TitleMark *mark = LastBefore(Keys, frame, FrameOfTitle);

    return mark && frame <= mark->Frame + KeyFrames((int)Rate) ? mark->Text : NULL;
}

const wchar_t *Film::TitleAt(int frame) const
{
    const TitleMark *mark = LastBefore(Titles, frame, FrameOfTitle);

    return mark ? mark->Text : L"";
}

Decoder::Decoder() : m_Film(NULL), m_Held(-1), m_Next(-1), m_Stride(0), m_Rows(0), m_End(false)
{
}

void Decoder::ReadLayout()
{
    Ref<IMFMediaType> type;
    UINT64 size;

    if (SUCCEEDED(m_Reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, type.Out())) &&
        SUCCEEDED(type->GetUINT64(MF_MT_FRAME_SIZE, &size)))
    {
        m_Stride = (int)(size >> 32);
        m_Rows = (int)(UINT32)size;
    }
}

bool Decoder::Open(const Film &film)
{
    Ref<IMFMediaType> type;

    m_Film = &film;
    m_Held = m_Next = -1;
    m_End = false;
    m_Sample.Clear();
    m_NextSample.Clear();
    m_Reader.Clear();
    if (film.Picture)
        return true;
    if (!OpenReader(film.Path, m_Reader.Out()) || FAILED(MFCreateMediaType(type.Out())))
        return false;
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    m_Reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
    if (FAILED(m_Reader->SetStreamSelection(MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE)) ||
        FAILED(m_Reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, type.Get())))
    {
        m_Reader.Clear();
        return false;
    }
    ReadLayout();
    return true;
}

bool Decoder::Next()
{
    LONGLONG time;
    DWORD flags;

    m_NextSample.Clear();
    while (!m_End)
    {
        flags = 0;
        if (FAILED(m_Reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, NULL, &flags, &time, m_NextSample.Out())) ||
            flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR))
            m_End = true;
        if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)
            ReadLayout();
        if (m_NextSample)
        {
            m_Next = Max(0, (int)((double)time * m_Film->Rate / Second + 0.5));
            return true;
        }
    }
    return false;
}

bool Decoder::Seek(int frame)
{
    PROPVARIANT position;

    m_Sample.Clear();
    m_NextSample.Clear();
    m_Held = m_Next = -1;
    m_End = false;
    PropVariantInit(&position);
    position.vt = VT_I8;
    position.hVal.QuadPart = m_Film->TimeOf(frame);
    return SUCCEEDED(m_Reader->SetCurrentPosition(GUID_NULL, position)) && Next();
}

bool Decoder::Copy(IMFSample *sample, Bitmap &out)
{
    Ref<IMFMediaBuffer> buffer;
    BYTE *data;
    DWORD size;
    bool good;

    if (!sample || !out.Resize(m_Film->Width, m_Film->Height) || FAILED(sample->ConvertToContiguousBuffer(buffer.Out())) ||
        FAILED(buffer->Lock(&data, NULL, &size)))
        return false;
    good = m_Stride >= ((out.Width + 1) & ~1) && m_Rows >= out.Height &&
           size >= (DWORD)m_Stride * (DWORD)m_Rows * 3 / 2;
    if (good)
        FromNv12(data, data + (size_t)m_Stride * (size_t)m_Rows, m_Stride, out);
    buffer->Unlock();
    return good;
}

bool Decoder::Get(int frame, Bitmap &out)
{
    if (!m_Film)
        return false;
    if (m_Film->Picture)
        return LoadPicture(m_Film->Path, out);
    if (!m_Reader)
        return false;
    frame = Clamp(frame, 0, m_Film->Frames - 1);
    if (!m_Sample || frame < m_Held || (m_NextSample && frame > m_Next + (int)(2 * m_Film->Rate)))
    {
        if (!Seek(frame) || (m_Next > frame && frame > 0 && !Seek(Max(0, frame - (int)(4 * m_Film->Rate)))))
            return false;
    }
    while (m_NextSample && (m_Next <= frame || !m_Sample))
    {
        IMFSample *held = m_NextSample.Get();
        held->AddRef();
        *m_Sample.Out() = held;
        m_Held = m_Next;
        Next();
    }
    return Copy(m_Sample.Get(), out);
}

bool Decoder::Near(int frame, Bitmap &out)
{
    if (!m_Film)
        return false;
    if (m_Film->Picture)
        return LoadPicture(m_Film->Path, out);
    return m_Reader && Seek(Clamp(frame, 0, m_Film->Frames - 1)) && Copy(m_NextSample.Get(), out);
}

FilmWriter::FilmWriter() : m_Rate(30), m_PictureStream(0), m_SoundStream(0), m_Frame(0), m_Samples(0)
{
}

HRESULT FilmWriter::Open(const wchar_t *path, int width, int height, DWORD rate, UINT32 bitRate, bool sound)
{
    Ref<IMFAttributes> attributes;
    Ref<IMFMediaType> encoded, raw, aac, pcm;
    HRESULT hr;

    m_Rate = rate;
    m_Frame = 0;
    m_Samples = 0;
    hr = MFCreateAttributes(attributes.Out(), 1);
    if (SUCCEEDED(hr))
        hr = attributes->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
    if (SUCCEEDED(hr))
        hr = MFCreateSinkWriterFromURL(path, NULL, attributes.Get(), m_Writer.Out());
    for (int i = 0; i < 2 && SUCCEEDED(hr); i++)
    {
        Ref<IMFMediaType> &type = i ? raw : encoded;
        hr = MFCreateMediaType(type.Out());
        if (FAILED(hr))
            break;
        type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        type->SetGUID(MF_MT_SUBTYPE, i ? MFVideoFormat_NV12 : MFVideoFormat_H264);
        type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        type->SetUINT64(MF_MT_FRAME_SIZE, (UINT64)width << 32 | (UINT32)height);
        type->SetUINT64(MF_MT_FRAME_RATE, (UINT64)rate << 32 | 1);
        type->SetUINT64(MF_MT_PIXEL_ASPECT_RATIO, (UINT64)1 << 32 | 1);
        type->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
        if (i)
            hr = m_Writer->SetInputMediaType(m_PictureStream, type.Get(), NULL);
        else
        {
            type->SetUINT32(MF_MT_AVG_BITRATE, bitRate);
            type->SetUINT32(MF_MT_MAX_KEYFRAME_SPACING, 2 * rate);
            hr = m_Writer->AddStream(type.Get(), &m_PictureStream);
        }
    }
    if (SUCCEEDED(hr) && sound)
    {
        hr = MakeSoundType(MFAudioFormat_AAC, aac.Out());
        if (SUCCEEDED(hr))
            hr = m_Writer->AddStream(aac.Get(), &m_SoundStream);
        if (SUCCEEDED(hr))
            hr = MakeSoundType(MFAudioFormat_PCM, pcm.Out());
        if (SUCCEEDED(hr))
            hr = m_Writer->SetInputMediaType(m_SoundStream, pcm.Get(), NULL);
    }
    return SUCCEEDED(hr) ? m_Writer->BeginWriting() : hr;
}

HRESULT FilmWriter::Flush(int next)
{
    LONGLONG from = m_Frame * Second / m_Rate, to = next * Second / m_Rate;
    HRESULT hr = S_OK;

    if (m_Pending)
    {
        assert(next > m_Frame);
        m_Pending->SetSampleTime(from);
        m_Pending->SetSampleDuration(to - from);
        hr = m_Writer->WriteSample(m_PictureStream, m_Pending.Get());
        m_Pending.Clear();
    }
    return hr;
}

static HRESULT MakeSample(DWORD size, IMFMediaBuffer **buffer, BYTE **data, IMFSample **sample)
{
    HRESULT hr = MFCreateSample(sample);

    if (SUCCEEDED(hr))
        hr = MFCreateMemoryBuffer(size, buffer);
    if (SUCCEEDED(hr))
        hr = (*sample)->AddBuffer(*buffer);
    if (SUCCEEDED(hr))
        hr = (*buffer)->SetCurrentLength(size);
    return SUCCEEDED(hr) ? (*buffer)->Lock(data, NULL, NULL) : hr;
}

HRESULT FilmWriter::Picture(const Bitmap &picture, int frame)
{
    Ref<IMFMediaBuffer> buffer;
    BYTE *data;
    HRESULT hr = Flush(frame);

    if (SUCCEEDED(hr))
        hr = MakeSample((DWORD)(picture.Width * picture.Height * 3 / 2), buffer.Out(), &data, m_Pending.Out());
    if (FAILED(hr))
    {
        m_Pending.Clear();
        return hr;
    }
    ToNv12(picture, data, picture.Width);
    m_Frame = frame;
    return buffer->Unlock();
}

HRESULT FilmWriter::Sound(const short *samples, int count)
{
    Ref<IMFMediaBuffer> buffer;
    Ref<IMFSample> sample;
    BYTE *data;
    HRESULT hr = MakeSample((DWORD)count * 4, buffer.Out(), &data, sample.Out());

    if (FAILED(hr))
        return hr;
    CopyMemory(data, samples, (size_t)count * 4);
    buffer->Unlock();
    sample->SetSampleTime(m_Samples * Second / SoundRate);
    sample->SetSampleDuration(count * Second / SoundRate);
    m_Samples += count;
    return m_Writer->WriteSample(m_SoundStream, sample.Get());
}

HRESULT FilmWriter::Close(HRESULT status, int frames)
{
    HRESULT closed;

    if (!m_Writer)
        return FAILED(status) ? status : E_UNEXPECTED;
    if (SUCCEEDED(status))
        status = Flush(frames);
    m_Pending.Clear();
    closed = m_Writer->Finalize();
    m_Writer.Clear();
    return FAILED(status) ? status : closed;
}

}
