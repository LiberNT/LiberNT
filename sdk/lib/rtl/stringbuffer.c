/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Growable buffers and Unicode string concatenation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

static VOID
RtlpReleaseDynamicBuffer(PRTL_BUFFER Buffer)
{
    if (Buffer->Buffer && Buffer->Buffer != Buffer->StaticBuffer)
        RtlpFreeStringMemory(Buffer->Buffer, TAG_USTR);
}

NTSTATUS
NTAPI
RtlpEnsureBufferSize(ULONG Flags, PRTL_BUFFER Buffer, SIZE_T RequiredSize)
{
    PUCHAR Storage;

    if (!Buffer || (Flags & ~RTL_SKIP_BUFFER_COPY))
        return STATUS_INVALID_PARAMETER;
    if (RequiredSize <= Buffer->Size)
        return STATUS_SUCCESS;
    if (Buffer->Buffer == Buffer->StaticBuffer && Buffer->StaticBuffer && RequiredSize <= Buffer->StaticSize)
    {
        Buffer->Size = RequiredSize;
        return STATUS_SUCCESS;
    }

    Storage = RtlpAllocateStringMemory(RequiredSize, TAG_USTR);
    if (!Storage)
        return STATUS_NO_MEMORY;
    if (!(Flags & RTL_SKIP_BUFFER_COPY) && Buffer->Size)
    {
        ASSERT(Buffer->Buffer != NULL);
        RtlCopyMemory(Storage, Buffer->Buffer, Buffer->Size);
    }
    RtlpReleaseDynamicBuffer(Buffer);
    Buffer->Buffer = Storage;
    Buffer->Size = RequiredSize;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlMultiAppendUnicodeStringBuffer(PRTL_UNICODE_STRING_BUFFER Buffer, ULONG Count, PCUNICODE_STRING Parts)
{
    PRTL_BUFFER Bytes;
    ULONG Length, Required, Index, Offset;
    PWSTR Output;

    if (!Buffer || (Count && !Parts))
        return STATUS_INVALID_PARAMETER;
    Bytes = &Buffer->ByteBuffer;
    Length = Buffer->String.Length;
    if ((Length & 1) || (Length && !Buffer->String.Buffer))
        return STATUS_INVALID_PARAMETER;
    Required = Length + sizeof(WCHAR);
    for (Index = 0; Index < Count; ++Index)
    {
        if ((Parts[Index].Length & 1) || (Parts[Index].Length && !Parts[Index].Buffer))
            return STATUS_INVALID_PARAMETER;
        Required += Parts[Index].Length;
        if (Required > MAXUSHORT)
            return STATUS_NAME_TOO_LONG;
    }
    if (Required > MAXUSHORT)
        return STATUS_NAME_TOO_LONG;
    Output = (PWSTR)Bytes->Buffer;
    if (Required > Bytes->Size || !Output)
    {
        Output = RtlpAllocateStringMemory(Required, TAG_USTR);
        if (!Output)
            return STATUS_NO_MEMORY;
    }

    if (Length && Output != Buffer->String.Buffer)
        RtlMoveMemory(Output, Buffer->String.Buffer, Length);
    Offset = Length / sizeof(WCHAR);
    for (Index = 0; Index < Count; ++Index)
    {
        if (!Parts[Index].Length)
            continue;
        RtlMoveMemory(Output + Offset, Parts[Index].Buffer, Parts[Index].Length);
        Offset += Parts[Index].Length / sizeof(WCHAR);
    }
    ASSERT((Offset + 1) * sizeof(WCHAR) == Required);
    Output[Offset] = UNICODE_NULL;

    if ((PUCHAR)Output != Bytes->Buffer)
    {
        RtlpReleaseDynamicBuffer(Bytes);
        Bytes->Buffer = (PUCHAR)Output;
        Bytes->Size = Required;
    }
    Buffer->String.Buffer = Output;
    Buffer->String.Length = (USHORT)(Required - sizeof(WCHAR));
    Buffer->String.MaximumLength = (USHORT)Required;
    ASSERT(Bytes->Size >= Required);
    return STATUS_SUCCESS;
}
