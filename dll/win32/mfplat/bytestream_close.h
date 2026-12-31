/*
 * PROJECT:     LiberNT Media Foundation
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Serialize file byte stream access with Close
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>

static BOOL bytestream_lock_open(struct bytestream *stream)
{
    EnterCriticalSection(&stream->cs);
    if (stream->stream || stream->hfile)
        return TRUE;
    LeaveCriticalSection(&stream->cs);
    return FALSE;
}

static BOOL bytestream_file_is_open(struct bytestream *stream)
{
    BOOL open;

    EnterCriticalSection(&stream->cs);
    open = stream->hfile != NULL;
    LeaveCriticalSection(&stream->cs);
    return open;
}

static HRESULT bytestream_close_file(struct bytestream *stream)
{
    HRESULT hr = E_INVALIDARG;

    EnterCriticalSection(&stream->cs);
    assert(!stream->stream);
    if (stream->hfile)
    {
        if (CloseHandle(stream->hfile))
        {
            stream->hfile = NULL;
            stream->capabilities = 0;
            hr = S_OK;
        }
        else
            hr = HRESULT_FROM_WIN32(GetLastError());
    }
    assert(stream->hfile || !stream->capabilities);
    LeaveCriticalSection(&stream->cs);
    return hr;
}

static HRESULT bytestream_file_length(struct bytestream *stream, QWORD *length)
{
    LARGE_INTEGER size;
    HRESULT hr = S_OK;

    if (!length)
        return E_INVALIDARG;
    if (!bytestream_lock_open(stream))
        return MF_E_INVALIDREQUEST;

    assert(stream->hfile);
    if (GetFileSizeEx(stream->hfile, &size))
        *length = size.QuadPart;
    else
        hr = HRESULT_FROM_WIN32(GetLastError());
    LeaveCriticalSection(&stream->cs);
    return hr;
}

static HRESULT bytestream_file_set_length(struct bytestream *stream, QWORD length)
{
    LARGE_INTEGER position;
    HRESULT hr = S_OK;

    if (!bytestream_lock_open(stream))
        return E_UNEXPECTED;

    assert(stream->hfile);
    position.QuadPart = length;
    if (SetFilePointerEx(stream->hfile, position, NULL, FILE_BEGIN) && SetEndOfFile(stream->hfile))
        stream->position = min(stream->position, length);
    else
        hr = HRESULT_FROM_WIN32(GetLastError());
    LeaveCriticalSection(&stream->cs);
    return hr;
}

static HRESULT bytestream_file_flush(struct bytestream *stream)
{
    HRESULT hr = S_OK;

    if (!bytestream_lock_open(stream))
        return E_INVALIDARG;

    assert(stream->hfile);
    if (stream->capabilities & MFBYTESTREAM_IS_WRITABLE && !FlushFileBuffers(stream->hfile))
        hr = HRESULT_FROM_WIN32(GetLastError());
    LeaveCriticalSection(&stream->cs);
    return hr;
}

static HRESULT bytestream_file_capabilities(struct bytestream *stream, DWORD *capabilities)
{
    EnterCriticalSection(&stream->cs);
    assert(stream->hfile || !stream->capabilities);
    *capabilities = stream->capabilities;
    LeaveCriticalSection(&stream->cs);
    return S_OK;
}

static HRESULT bytestream_get_position(struct bytestream *stream, QWORD *position)
{
    EnterCriticalSection(&stream->cs);
    *position = stream->position;
    LeaveCriticalSection(&stream->cs);
    return S_OK;
}

static HRESULT bytestream_submit_io(struct bytestream *stream, IRtwqAsyncResult *request)
{
    if (!stream->stream && !bytestream_file_is_open(stream))
        return MF_E_INVALIDREQUEST;
    return RtwqPutWorkItem(MFASYNC_CALLBACK_QUEUE_IO, 0, request);
}

static HRESULT bytestream_run_io_locked(struct bytestream *stream, struct async_stream_op *op)
{
    assert(stream->cs.OwningThread == ULongToHandle(GetCurrentThreadId()));
    assert(op->type == ASYNC_STREAM_OP_READ || op->type == ASYNC_STREAM_OP_WRITE);
    if (!stream->stream && !stream->hfile)
        return MF_E_OPERATION_CANCELLED;
    if (op->type == ASYNC_STREAM_OP_READ)
        return IMFByteStream_Read(&stream->IMFByteStream_iface, op->u.dest, op->requested_length, &op->actual_length);
    return IMFByteStream_Write(&stream->IMFByteStream_iface, op->u.src, op->requested_length, &op->actual_length);
}
