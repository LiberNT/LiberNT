/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Byte stream in memory that records how it is used
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct
{
    IMFByteStream IMFByteStream_iface;
    CRITICAL_SECTION Lock;
    LONG References;
    LONG Closes;
    LONG Moves;
    BOOL FailClosed;
    DWORD Capabilities;
    ULONG Length;
    ULONG Position;
    BYTE Data[0x60000];
} RECORDER;

static RECORDER *FromStream(IMFByteStream *This)
{
    return CONTAINING_RECORD(This, RECORDER, IMFByteStream_iface);
}

static HRESULT WINAPI StreamQueryInterface(IMFByteStream *This, REFIID Iid, void **Object)
{
    *Object = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IMFByteStream))
        return E_NOINTERFACE;
    *Object = This;
    IMFByteStream_AddRef(This);
    return S_OK;
}

static ULONG WINAPI StreamAddRef(IMFByteStream *This)
{
    return InterlockedIncrement(&FromStream(This)->References);
}

static ULONG WINAPI StreamRelease(IMFByteStream *This)
{
    return InterlockedDecrement(&FromStream(This)->References);
}

static HRESULT WINAPI StreamGetCapabilities(IMFByteStream *This, DWORD *Capabilities)
{
    *Capabilities = FromStream(This)->Capabilities;
    return S_OK;
}

static HRESULT WINAPI StreamGetLength(IMFByteStream *This, QWORD *Length)
{
    *Length = FromStream(This)->Length;
    return S_OK;
}

static HRESULT WINAPI StreamSetLength(IMFByteStream *This, QWORD Length)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI StreamGetCurrentPosition(IMFByteStream *This, QWORD *Position)
{
    *Position = FromStream(This)->Position;
    return S_OK;
}

static HRESULT Move(RECORDER *Recorder, QWORD Position)
{
    HRESULT hr = S_OK;

    EnterCriticalSection(&Recorder->Lock);
    if (Position != Recorder->Position)
    {
        Recorder->Moves++;
        if (Recorder->Capabilities & MFBYTESTREAM_IS_SEEKABLE)
            Recorder->Position = (ULONG)min(Position, Recorder->Length);
        else
            hr = MF_E_BYTESTREAM_NOT_SEEKABLE;
    }
    LeaveCriticalSection(&Recorder->Lock);
    return hr;
}

static HRESULT WINAPI StreamSetCurrentPosition(IMFByteStream *This, QWORD Position)
{
    return Move(FromStream(This), Position);
}

static HRESULT WINAPI StreamIsEndOfStream(IMFByteStream *This, BOOL *End)
{
    *End = FromStream(This)->Position >= FromStream(This)->Length;
    return S_OK;
}

static HRESULT WINAPI StreamRead(IMFByteStream *This, BYTE *Buffer, ULONG Size, ULONG *Count)
{
    RECORDER *Recorder = FromStream(This);

    *Count = 0;
    if (Recorder->FailClosed && Recorder->Closes)
        return MF_E_INVALIDREQUEST;

    EnterCriticalSection(&Recorder->Lock);
    *Count = min(Size, Recorder->Length - Recorder->Position);
    memcpy(Buffer, Recorder->Data + Recorder->Position, *Count);
    Recorder->Position += *Count;
    LeaveCriticalSection(&Recorder->Lock);
    return S_OK;
}

static HRESULT Complete(HRESULT Status, ULONG Count, IMFAsyncCallback *AsyncCallback, IUnknown *State)
{
    IMFAsyncResult *AsyncResult;
    HRESULT hr = MFCreateAsyncResult(NULL, AsyncCallback, State, &AsyncResult);

    if (FAILED(hr))
        return hr;
    IMFAsyncResult_SetStatus(AsyncResult, Status);
    ((MFASYNCRESULT *)AsyncResult)->dwBytesTransferred = Count;
    hr = MFInvokeCallback(AsyncResult);
    IMFAsyncResult_Release(AsyncResult);
    return hr;
}

static HRESULT WINAPI StreamBeginRead(IMFByteStream *This, BYTE *Buffer, ULONG Size, IMFAsyncCallback *AsyncCallback,
                                      IUnknown *State)
{
    ULONG Count;
    HRESULT hr = IMFByteStream_Read(This, Buffer, Size, &Count);

    return Complete(hr, Count, AsyncCallback, State);
}

static HRESULT WINAPI StreamEnd(IMFByteStream *This, IMFAsyncResult *AsyncResult, ULONG *Count)
{
    *Count = ((MFASYNCRESULT *)AsyncResult)->dwBytesTransferred;
    return IMFAsyncResult_GetStatus(AsyncResult);
}

static HRESULT WINAPI StreamWrite(IMFByteStream *This, const BYTE *Buffer, ULONG Size, ULONG *Count)
{
    RECORDER *Recorder = FromStream(This);
    HRESULT hr = S_OK;

    EnterCriticalSection(&Recorder->Lock);
    *Count = 0;
    if (Size > sizeof(Recorder->Data) - Recorder->Position)
        hr = E_OUTOFMEMORY;
    else
    {
        memcpy(Recorder->Data + Recorder->Position, Buffer, Size);
        Recorder->Position += Size;
        Recorder->Length = max(Recorder->Length, Recorder->Position);
        *Count = Size;
    }
    LeaveCriticalSection(&Recorder->Lock);
    return hr;
}

static HRESULT WINAPI StreamBeginWrite(IMFByteStream *This, const BYTE *Buffer, ULONG Size,
                                       IMFAsyncCallback *AsyncCallback, IUnknown *State)
{
    ULONG Count;
    HRESULT hr = IMFByteStream_Write(This, Buffer, Size, &Count);

    return Complete(hr, Count, AsyncCallback, State);
}

static HRESULT WINAPI StreamSeek(IMFByteStream *This, MFBYTESTREAM_SEEK_ORIGIN Origin, LONGLONG Offset, DWORD Flags,
                                 QWORD *Position)
{
    HRESULT hr = Move(FromStream(This), (Origin == msoCurrent ? FromStream(This)->Position : 0) + Offset);

    if (Position)
        *Position = FromStream(This)->Position;
    return hr;
}

static HRESULT WINAPI StreamFlush(IMFByteStream *This)
{
    return S_OK;
}

static HRESULT WINAPI StreamClose(IMFByteStream *This)
{
    InterlockedIncrement(&FromStream(This)->Closes);
    return S_OK;
}

static const IMFByteStreamVtbl StreamVtbl =
{
    StreamQueryInterface, StreamAddRef, StreamRelease, StreamGetCapabilities, StreamGetLength, StreamSetLength,
    StreamGetCurrentPosition, StreamSetCurrentPosition, StreamIsEndOfStream, StreamRead, StreamBeginRead, StreamEnd,
    StreamWrite, StreamBeginWrite, StreamEnd, StreamSeek, StreamFlush, StreamClose
};

static void Put(RECORDER *Recorder, const void *Data, ULONG Size)
{
    memcpy(Recorder->Data + Recorder->Length, Data, Size);
    Recorder->Length += Size;
}

static void PutChunk(RECORDER *Recorder, const char *Name, const void *Data, ULONG Size)
{
    Put(Recorder, Name, 4);
    Put(Recorder, &Size, sizeof(Size));
    Put(Recorder, Data, Size);
}

static ULONG OpenList(RECORDER *Recorder, const char *List, const char *Type)
{
    ULONG Start = Recorder->Length;

    PutChunk(Recorder, List, Type, 4);
    return Start;
}

static void CloseList(RECORDER *Recorder, ULONG Start)
{
    ULONG Size = Recorder->Length - Start - 8;

    memcpy(Recorder->Data + Start + 4, &Size, sizeof(Size));
}

static void InitRecorder(RECORDER *Recorder, DWORD Capabilities)
{
    memset(Recorder, 0, sizeof(*Recorder));
    Recorder->IMFByteStream_iface.lpVtbl = &StreamVtbl;
    Recorder->References = 1;
    Recorder->Capabilities = Capabilities;
    InitializeCriticalSection(&Recorder->Lock);
}

#define FRAMES 6

static void FillVideo(RECORDER *Recorder, DWORD Compression, WORD Bits, LONG Height)
{
    static BYTE Frame[64 * 64 * 4];
    ULONG Size = 64 * 64 * Bits / 8;
    BITMAPINFOHEADER Format = { sizeof(Format), 64, Height, 1, Bits, Compression, Size };
    ULONG Riff, Header, Stream, Movie, i, Index[FRAMES][4];
    ULONG Main[14] = { 100000, Size * 10, 0, 0x10, FRAMES, 0, 1, Size, 64, 64 };
    ULONG StreamHeader[14] = { 0, 0, 0, 0, 0, 1, 10, 0, FRAMES, Size, ~0u, Size, 0, 64 | 64 << 16 };

    memcpy(StreamHeader, "vidsDIB ", 8);
    Riff = OpenList(Recorder, "RIFF", "AVI ");
    Header = OpenList(Recorder, "LIST", "hdrl");
    PutChunk(Recorder, "avih", Main, sizeof(Main));
    Stream = OpenList(Recorder, "LIST", "strl");
    PutChunk(Recorder, "strh", StreamHeader, sizeof(StreamHeader));
    PutChunk(Recorder, "strf", &Format, sizeof(Format));
    CloseList(Recorder, Stream);
    CloseList(Recorder, Header);
    Movie = OpenList(Recorder, "LIST", "movi");
    for (i = 0; i < FRAMES; i++)
    {
        memcpy(&Index[i][0], "00db", 4);
        Index[i][1] = 0x10;
        Index[i][2] = Recorder->Length - Movie - 8;
        Index[i][3] = Size;
        memset(Frame, i * 16, Size);
        PutChunk(Recorder, "00db", Frame, Size);
    }
    CloseList(Recorder, Movie);
    PutChunk(Recorder, "idx1", Index, sizeof(Index));
    CloseList(Recorder, Riff);
}
