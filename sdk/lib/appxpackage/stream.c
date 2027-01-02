/*
 * PROJECT:     LiberNT package reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read-only stream over a file of a package
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxpackage_p.h"

typedef struct _FILE_STREAM
{
    IStream IStream_iface;
    LONG References;
    PAPPX_PACKAGE Package;
    const APPX_PACKAGE_FILE *File;
    SRWLOCK Lock;
    ULONGLONG Position;
    ULONGLONG CacheOffset;
    ULONG CacheSize;
    ULONG CacheLimit;
    PBYTE Cache;
} FILE_STREAM, *PFILE_STREAM;

static const IStreamVtbl FileStreamVtbl;
static LONG StreamCount;

static
PFILE_STREAM
FromStream(
    _In_ IStream *iface)
{
    return CONTAINING_RECORD(iface, FILE_STREAM, IStream_iface);
}

static
HRESULT
WINAPI
FileStream_QueryInterface(
    IStream *iface,
    REFIID Iid,
    void **Object)
{
    if (!Object)
        return E_POINTER;
    if (!IsEqualGUID(Iid, &IID_IStream) && !IsEqualGUID(Iid, &IID_ISequentialStream) && !IsEqualGUID(Iid, &IID_IUnknown))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    *Object = iface;
    IStream_AddRef(iface);
    return S_OK;
}

static
ULONG
WINAPI
FileStream_AddRef(
    IStream *iface)
{
    return InterlockedIncrement(&FromStream(iface)->References);
}

static
ULONG
WINAPI
FileStream_Release(
    IStream *iface)
{
    PFILE_STREAM Stream = FromStream(iface);
    ULONG References = InterlockedDecrement(&Stream->References);

    if (!References)
    {
        AppxPackageRelease(Stream->Package);
        AppxFree(Stream->Cache);
        AppxFree(Stream);
        InterlockedDecrement(&StreamCount);
    }
    return References;
}

static
HRESULT
ReadAt(
    _Inout_ PFILE_STREAM Stream,
    _Out_writes_bytes_to_(Size, *Read) PBYTE Buffer,
    _In_ ULONG Size,
    _Out_ PULONG Read)
{
    ULONGLONG Start;
    ULONG Length;
    HRESULT hr = S_OK;

    *Read = 0;
    while (*Read < Size && Stream->Position < Stream->File->Size)
    {
        Start = Stream->Position - Stream->Position % Stream->CacheLimit;
        if (!Stream->CacheSize || Stream->CacheOffset != Start)
        {
            Stream->CacheSize = 0;
            if (!Stream->Cache)
                Stream->Cache = AppxAllocate(Stream->CacheLimit);
            if (!Stream->Cache)
                return E_OUTOFMEMORY;
            hr = AppxPackageReadFile(Stream->Package, Stream->File, Start, Stream->Cache, Stream->CacheLimit, &Length);
            if (FAILED(hr))
                break;
            Stream->CacheOffset = Start;
            Stream->CacheSize = Length;
        }
        assert(Stream->Position - Start < Stream->CacheSize);
        Length = min(Size - *Read, Stream->CacheSize - (ULONG)(Stream->Position - Start));
        CopyMemory(Buffer + *Read, Stream->Cache + (Stream->Position - Start), Length);
        *Read += Length;
        Stream->Position += Length;
    }
    return hr;
}

static
HRESULT
WINAPI
FileStream_Read(
    IStream *iface,
    void *Buffer,
    ULONG Size,
    ULONG *Read)
{
    PFILE_STREAM Stream = FromStream(iface);
    ULONG Length;
    HRESULT hr;

    if (Read)
        *Read = 0;
    if (!Buffer)
        return E_POINTER;
    AcquireSRWLockExclusive(&Stream->Lock);
    hr = ReadAt(Stream, Buffer, Size, &Length);
    ReleaseSRWLockExclusive(&Stream->Lock);
    if (Read)
        *Read = Length;
    if (FAILED(hr))
        return hr;
    return Length == Size ? S_OK : S_FALSE;
}

static
HRESULT
WINAPI
FileStream_Write(
    IStream *iface,
    const void *Buffer,
    ULONG Size,
    ULONG *Written)
{
    if (Written)
        *Written = 0;
    return E_NOTIMPL;
}

static
HRESULT
WINAPI
FileStream_Seek(
    IStream *iface,
    LARGE_INTEGER Move,
    DWORD Origin,
    ULARGE_INTEGER *Position)
{
    PFILE_STREAM Stream = FromStream(iface);
    ULONGLONG Base;
    HRESULT hr = S_OK;

    if (Origin > STREAM_SEEK_END)
        return STG_E_INVALIDFUNCTION;
    AcquireSRWLockExclusive(&Stream->Lock);
    Base = Origin == STREAM_SEEK_SET ? 0 : Origin == STREAM_SEEK_CUR ? Stream->Position : Stream->File->Size;
    if (Move.QuadPart < 0 ? 0 - (ULONGLONG)Move.QuadPart > Base : (ULONGLONG)Move.QuadPart > MAXLONGLONG - Base)
        hr = STG_E_INVALIDFUNCTION;
    else
        Stream->Position = Base + Move.QuadPart;
    if (Position)
        Position->QuadPart = Stream->Position;
    ReleaseSRWLockExclusive(&Stream->Lock);
    return hr;
}

static
HRESULT
WINAPI
FileStream_SetSize(
    IStream *iface,
    ULARGE_INTEGER Size)
{
    return E_NOTIMPL;
}

static
HRESULT
WINAPI
FileStream_CopyTo(
    IStream *iface,
    IStream *Target,
    ULARGE_INTEGER Size,
    ULARGE_INTEGER *Read,
    ULARGE_INTEGER *Written)
{
    ULONGLONG TotalRead = 0, TotalWritten = 0;
    ULONG Length, Part;
    PBYTE Buffer;
    HRESULT hr = S_OK;

    if (!Target)
        return E_POINTER;
    Buffer = AppxAllocate(APPX_BLOCK_SIZE);
    if (!Buffer)
        return E_OUTOFMEMORY;
    while (TotalRead < Size.QuadPart)
    {
        hr = IStream_Read(iface, Buffer, (ULONG)min(APPX_BLOCK_SIZE, Size.QuadPart - TotalRead), &Length);
        if (FAILED(hr) || !Length)
            break;
        TotalRead += Length;
        Part = 0;
        hr = IStream_Write(Target, Buffer, Length, &Part);
        TotalWritten += Part;
        if (SUCCEEDED(hr) && Part != Length)
            hr = STG_E_MEDIUMFULL;
        if (FAILED(hr))
            break;
    }
    AppxFree(Buffer);
    if (Read)
        Read->QuadPart = TotalRead;
    if (Written)
        Written->QuadPart = TotalWritten;
    return SUCCEEDED(hr) ? S_OK : hr;
}

static
HRESULT
WINAPI
FileStream_Commit(
    IStream *iface,
    DWORD Flags)
{
    return E_NOTIMPL;
}

static
HRESULT
WINAPI
FileStream_Revert(
    IStream *iface)
{
    return E_NOTIMPL;
}

static
HRESULT
WINAPI
FileStream_LockRegion(
    IStream *iface,
    ULARGE_INTEGER Offset,
    ULARGE_INTEGER Size,
    DWORD Type)
{
    return E_NOTIMPL;
}

static
HRESULT
WINAPI
FileStream_UnlockRegion(
    IStream *iface,
    ULARGE_INTEGER Offset,
    ULARGE_INTEGER Size,
    DWORD Type)
{
    return E_NOTIMPL;
}

static
HRESULT
WINAPI
FileStream_Stat(
    IStream *iface,
    STATSTG *Stat,
    DWORD Flags)
{
    if (!Stat)
        return E_POINTER;
    ZeroMemory(Stat, sizeof(*Stat));
    Stat->type = STGTY_STREAM;
    Stat->cbSize.QuadPart = FromStream(iface)->File->Size;
    return S_OK;
}

static
HRESULT
WINAPI
FileStream_Clone(
    IStream *iface,
    IStream **Clone)
{
    PFILE_STREAM Stream = FromStream(iface);
    HRESULT hr;

    if (!Clone)
        return E_POINTER;
    hr = AppxStreamCreate(Stream->Package, Stream->File, Clone);
    if (SUCCEEDED(hr))
    {
        AcquireSRWLockShared(&Stream->Lock);
        FromStream(*Clone)->Position = Stream->Position;
        ReleaseSRWLockShared(&Stream->Lock);
    }
    return hr;
}

static const IStreamVtbl FileStreamVtbl =
{
    FileStream_QueryInterface,
    FileStream_AddRef,
    FileStream_Release,
    FileStream_Read,
    FileStream_Write,
    FileStream_Seek,
    FileStream_SetSize,
    FileStream_CopyTo,
    FileStream_Commit,
    FileStream_Revert,
    FileStream_LockRegion,
    FileStream_UnlockRegion,
    FileStream_Stat,
    FileStream_Clone
};

LONG
AppxCountStreams(VOID)
{
    return StreamCount;
}

HRESULT
AppxStreamCreate(
    _In_ PAPPX_PACKAGE Package,
    _In_ const APPX_PACKAGE_FILE *File,
    _Outptr_ IStream **Stream)
{
    PFILE_STREAM New;

    *Stream = NULL;
    New = AppxAllocate(sizeof(*New));
    if (!New)
        return E_OUTOFMEMORY;
    ZeroMemory(New, sizeof(*New));
    New->IStream_iface.lpVtbl = (IStreamVtbl *)&FileStreamVtbl;
    New->References = 1;
    New->Package = Package;
    New->File = File;
    /* A file without blocks is checked as a whole, so it is kept as a whole */
    New->CacheLimit = File->Map || CONTAINING_RECORD(File, APPX_ENTRY, File)->Nested ? APPX_BLOCK_SIZE : (ULONG)min(max(File->Size, 1), APPX_LOAD_MAX);
    InitializeSRWLock(&New->Lock);
    AppxPackageReference(Package);
    InterlockedIncrement(&StreamCount);
    *Stream = &New->IStream_iface;
    return S_OK;
}
