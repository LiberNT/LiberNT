/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exports of the retired memory streams
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define STREAM_NOT_IMPLEMENTED ((HRESULT)0x80004001L)

VOID
NTAPI
RtlInitMemoryStream(
    _Out_ PRTL_MEMORY_STREAM Stream)
{
    UNREFERENCED_PARAMETER(Stream);
}

VOID
NTAPI
RtlInitOutOfProcessMemoryStream(
    _Out_ PRTL_MEMORY_STREAM Stream)
{
    UNREFERENCED_PARAMETER(Stream);
}

VOID
NTAPI
RtlFinalReleaseOutOfProcessMemoryStream(
    _In_ PRTL_MEMORY_STREAM Stream)
{
    UNREFERENCED_PARAMETER(Stream);
}

ULONG
NTAPI
RtlAddRefMemoryStream(
    _In_ struct IStream *This)
{
    UNREFERENCED_PARAMETER(This);
    return 0;
}

ULONG
NTAPI
RtlReleaseMemoryStream(
    _In_ struct IStream *This)
{
    UNREFERENCED_PARAMETER(This);
    return 0;
}

HRESULT
NTAPI
RtlQueryInterfaceMemoryStream(
    _In_ struct IStream *This,
    _In_ REFIID RequestedIid,
    _Outptr_ PVOID *ResultObject)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(RequestedIid);
    UNREFERENCED_PARAMETER(ResultObject);
    return STREAM_NOT_IMPLEMENTED;
}

HRESULT
NTAPI
RtlReadMemoryStream(
    _In_ struct IStream *This,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_opt_ PULONG BytesRead)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(BytesRead);
    return STREAM_NOT_IMPLEMENTED;
}

HRESULT
NTAPI
RtlReadOutOfProcessMemoryStream(
    _In_ struct IStream *This,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_opt_ PULONG BytesRead)
{
    return RtlReadMemoryStream(This, Buffer, Length, BytesRead);
}

HRESULT
NTAPI
RtlWriteMemoryStream(
    _In_ struct IStream *This,
    _In_reads_bytes_(Length) CONST VOID *Buffer,
    _In_ ULONG Length,
    _Out_opt_ PULONG BytesWritten)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(BytesWritten);
    return STREAM_NOT_IMPLEMENTED;
}

HRESULT
NTAPI
RtlSeekMemoryStream(
    _In_ struct IStream *This,
    _In_ LARGE_INTEGER RelativeOffset,
    _In_ ULONG Origin,
    _Out_opt_ PULARGE_INTEGER ResultOffset)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(RelativeOffset);
    UNREFERENCED_PARAMETER(Origin);
    UNREFERENCED_PARAMETER(ResultOffset);
    return STREAM_NOT_IMPLEMENTED;
}

HRESULT
NTAPI
RtlSetMemoryStreamSize(
    _In_ struct IStream *This,
    _In_ ULARGE_INTEGER NewSize)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(NewSize);
    return STREAM_NOT_IMPLEMENTED;
}

HRESULT
NTAPI
RtlCopyMemoryStreamTo(
    _In_ struct IStream *This,
    _In_ struct IStream *Target,
    _In_ ULARGE_INTEGER Length,
    _Out_opt_ PULARGE_INTEGER BytesRead,
    _Out_opt_ PULARGE_INTEGER BytesWritten)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(Target);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(BytesRead);
    UNREFERENCED_PARAMETER(BytesWritten);
    return STREAM_NOT_IMPLEMENTED;
}

HRESULT
NTAPI
RtlCopyOutOfProcessMemoryStreamTo(
    _In_ struct IStream *This,
    _In_ struct IStream *Target,
    _In_ ULARGE_INTEGER Length,
    _Out_opt_ PULARGE_INTEGER BytesRead,
    _Out_opt_ PULARGE_INTEGER BytesWritten)
{
    return RtlCopyMemoryStreamTo(This, Target, Length, BytesRead, BytesWritten);
}

/* A stream over memory writes nothing back and has one user, so it has no transactions and no region locks */
#define STREAM_REFUSE_REGION(Routine) \
    HRESULT NTAPI Routine(_In_ struct IStream *This, _In_ ULARGE_INTEGER Offset, _In_ ULARGE_INTEGER Length, \
                          _In_ ULONG LockType) \
    { \
        UNREFERENCED_PARAMETER(This); \
        UNREFERENCED_PARAMETER(Offset); \
        UNREFERENCED_PARAMETER(Length); \
        UNREFERENCED_PARAMETER(LockType); \
        return STREAM_NOT_IMPLEMENTED; \
    }

STREAM_REFUSE_REGION(RtlUnlockMemoryStreamRegion)
STREAM_REFUSE_REGION(RtlLockMemoryStreamRegion)

#undef STREAM_REFUSE_REGION

HRESULT NTAPI RtlRevertMemoryStream(_In_ struct IStream *This)
{
    UNREFERENCED_PARAMETER(This);
    return STREAM_NOT_IMPLEMENTED;
}

HRESULT NTAPI RtlCommitMemoryStream(_In_ struct IStream *This, _In_ ULONG CommitFlags)
{
    UNREFERENCED_PARAMETER(CommitFlags);
    return RtlRevertMemoryStream(This);
}

HRESULT
NTAPI
RtlStatMemoryStream(
    _In_ struct IStream *This,
    _Out_ struct tagSTATSTG *Stats,
    _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(Stats);
    UNREFERENCED_PARAMETER(Flags);
    return STREAM_NOT_IMPLEMENTED;
}

HRESULT
NTAPI
RtlCloneMemoryStream(
    _In_ struct IStream *This,
    _Outptr_ struct IStream **ResultStream)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(ResultStream);
    return STREAM_NOT_IMPLEMENTED;
}
