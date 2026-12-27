/*
 * PROJECT:     LiberNT Media Engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Byte stream that leaves the stream of the application open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <assert.h>
#include "mfapi.h"
#include "mediaengine_private.h"

typedef struct
{
    IMFByteStream IMFByteStream_iface;
    LONG References;
    IMFByteStream *Stream;
} ENGINE_STREAM;

static ENGINE_STREAM *FromStream(IMFByteStream *This)
{
    return CONTAINING_RECORD(This, ENGINE_STREAM, IMFByteStream_iface);
}

static HRESULT WINAPI EngineStreamQueryInterface(IMFByteStream *This, REFIID Iid, void **Object)
{
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IMFByteStream))
        return IMFByteStream_QueryInterface(FromStream(This)->Stream, Iid, Object);

    *Object = This;
    IMFByteStream_AddRef(This);
    return S_OK;
}

static ULONG WINAPI EngineStreamAddRef(IMFByteStream *This)
{
    ULONG References = InterlockedIncrement(&FromStream(This)->References);

    assert(References > 1);
    return References;
}

static ULONG WINAPI EngineStreamRelease(IMFByteStream *This)
{
    ENGINE_STREAM *Engine = FromStream(This);
    ULONG References = InterlockedDecrement(&Engine->References);

    assert((LONG)References >= 0);
    if (!References)
    {
        IMFByteStream_Release(Engine->Stream);
        free(Engine);
    }
    return References;
}

static HRESULT WINAPI EngineStreamGetCapabilities(IMFByteStream *This, DWORD *Capabilities)
{
    return IMFByteStream_GetCapabilities(FromStream(This)->Stream, Capabilities);
}

static HRESULT WINAPI EngineStreamGetLength(IMFByteStream *This, QWORD *Length)
{
    return IMFByteStream_GetLength(FromStream(This)->Stream, Length);
}

static HRESULT WINAPI EngineStreamSetLength(IMFByteStream *This, QWORD Length)
{
    return IMFByteStream_SetLength(FromStream(This)->Stream, Length);
}

static HRESULT WINAPI EngineStreamGetCurrentPosition(IMFByteStream *This, QWORD *Position)
{
    return IMFByteStream_GetCurrentPosition(FromStream(This)->Stream, Position);
}

static HRESULT WINAPI EngineStreamSetCurrentPosition(IMFByteStream *This, QWORD Position)
{
    return IMFByteStream_SetCurrentPosition(FromStream(This)->Stream, Position);
}

static HRESULT WINAPI EngineStreamIsEndOfStream(IMFByteStream *This, BOOL *End)
{
    return IMFByteStream_IsEndOfStream(FromStream(This)->Stream, End);
}

static HRESULT WINAPI EngineStreamRead(IMFByteStream *This, BYTE *Buffer, ULONG Size, ULONG *Count)
{
    return IMFByteStream_Read(FromStream(This)->Stream, Buffer, Size, Count);
}

static HRESULT WINAPI EngineStreamBeginRead(IMFByteStream *This, BYTE *Buffer, ULONG Size, IMFAsyncCallback *Callback,
                                            IUnknown *State)
{
    return IMFByteStream_BeginRead(FromStream(This)->Stream, Buffer, Size, Callback, State);
}

static HRESULT WINAPI EngineStreamEndRead(IMFByteStream *This, IMFAsyncResult *Result, ULONG *Count)
{
    return IMFByteStream_EndRead(FromStream(This)->Stream, Result, Count);
}

static HRESULT WINAPI EngineStreamWrite(IMFByteStream *This, const BYTE *Buffer, ULONG Size, ULONG *Count)
{
    return IMFByteStream_Write(FromStream(This)->Stream, Buffer, Size, Count);
}

static HRESULT WINAPI EngineStreamBeginWrite(IMFByteStream *This, const BYTE *Buffer, ULONG Size,
                                             IMFAsyncCallback *Callback, IUnknown *State)
{
    return IMFByteStream_BeginWrite(FromStream(This)->Stream, Buffer, Size, Callback, State);
}

static HRESULT WINAPI EngineStreamEndWrite(IMFByteStream *This, IMFAsyncResult *Result, ULONG *Count)
{
    return IMFByteStream_EndWrite(FromStream(This)->Stream, Result, Count);
}

static HRESULT WINAPI EngineStreamSeek(IMFByteStream *This, MFBYTESTREAM_SEEK_ORIGIN Origin, LONGLONG Offset,
                                       DWORD Flags, QWORD *Position)
{
    return IMFByteStream_Seek(FromStream(This)->Stream, Origin, Offset, Flags, Position);
}

static HRESULT WINAPI EngineStreamFlush(IMFByteStream *This)
{
    return IMFByteStream_Flush(FromStream(This)->Stream);
}

static HRESULT WINAPI EngineStreamClose(IMFByteStream *This)
{
    return S_OK;
}

static const IMFByteStreamVtbl EngineStreamVtbl =
{
    EngineStreamQueryInterface, EngineStreamAddRef, EngineStreamRelease, EngineStreamGetCapabilities,
    EngineStreamGetLength, EngineStreamSetLength, EngineStreamGetCurrentPosition, EngineStreamSetCurrentPosition,
    EngineStreamIsEndOfStream, EngineStreamRead, EngineStreamBeginRead, EngineStreamEndRead, EngineStreamWrite,
    EngineStreamBeginWrite, EngineStreamEndWrite, EngineStreamSeek, EngineStreamFlush, EngineStreamClose
};

HRESULT CreateEngineStream(IMFByteStream *Stream, IMFByteStream **Object)
{
    ENGINE_STREAM *Engine = calloc(1, sizeof(*Engine));

    assert(Stream);
    *Object = NULL;
    if (!Engine)
        return E_OUTOFMEMORY;

    Engine->IMFByteStream_iface.lpVtbl = &EngineStreamVtbl;
    Engine->References = 1;
    Engine->Stream = Stream;
    IMFByteStream_AddRef(Stream);
    *Object = &Engine->IMFByteStream_iface;
    return S_OK;
}
