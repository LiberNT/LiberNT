/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A formatted NTFS volume in memory below the real NTFS library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <ntfslib_new.h>
#include <ntfslib_new_internal.h>
#include <ntfsformat.h>

#define RAM_VOLUME_SIZE (4 * 1024 * 1024)

static UCHAR RamVolume[RAM_VOLUME_SIZE];
static ULONGLONG RamClock = 0x01DC000000000000ULL;

extern "C" LONG RamVolumeFailWriteAfter, RamVolumeFailReadAfter, RamVolumeFailedReads, RamVolumeBlocks;
LONG RamVolumeFailWriteAfter = -1, RamVolumeFailReadAfter = -1, RamVolumeFailedReads, RamVolumeBlocks;

static NTSTATUS RamCopy(ULONGLONG Offset, ULONG Length, void *Target, const void *Source)
{
    if (Offset > RAM_VOLUME_SIZE || Length > RAM_VOLUME_SIZE - Offset)
        return STATUS_END_OF_FILE;
    memcpy(Target, Source, Length);
    return STATUS_SUCCESS;
}

static NTSTATUS FormatWrite(void *Context, ULONGLONG Offset, ULONG Length, const void *Buffer)
{
    UNREFERENCED_PARAMETER(Context);
    return RamCopy(Offset, Length, RamVolume + Offset, Buffer);
}

static void *FormatAllocate(void *Context, ULONG Length)
{
    UNREFERENCED_PARAMETER(Context);
    return malloc(Length);
}

static void FormatFree(void *Context, void *Buffer)
{
    UNREFERENCED_PARAMETER(Context);
    free(Buffer);
}

extern "C" NTSTATUS RamVolumeFormat(void)
{
    static const WCHAR Label[] = {'R', 'A', 'M', 0};
    NtfsFormatParameters Parameters = {};

    memset(RamVolume, 0, sizeof(RamVolume));
    Parameters.TotalSectors = RAM_VOLUME_SIZE / 512;
    Parameters.BytesPerSector = 512;
    Parameters.SectorsPerCluster = 8;
    Parameters.SectorsPerTrack = 63;
    Parameters.NumberOfHeads = 255;
    Parameters.SerialNumber = 0x1122334455667788ULL;
    Parameters.VolumeLabel = Label;
    Parameters.CurrentTime = RamClock;
    Parameters.QuickFormat = TRUE;
    Parameters.Write = FormatWrite;
    Parameters.Allocate = FormatAllocate;
    Parameters.Free = FormatFree;
    return NtfsVolumeFormat(&Parameters);
}

extern "C" void RamVolumeSetReadOnly(PNtfsVolume DiskVolume, BOOLEAN ReadOnly)
{
    reinterpret_cast<PVolume>(DiskVolume)->IsReadOnly = ReadOnly;
}

extern "C" ULONGLONG RamVolumeHash(void)
{
    ULONGLONG Hash = 14695981039346656037ULL, Word;

    for (size_t Offset = 0; Offset < sizeof(RamVolume); Offset += sizeof(Word))
    {
        memcpy(&Word, RamVolume + Offset, sizeof(Word));
        Hash = (Hash ^ Word) * 1099511628211ULL;
        Hash ^= Hash >> 29;
    }
    return Hash;
}

extern "C" void *NtfsAllocatePoolWithTag(POOL_TYPE PoolType, size_t Size, ULONG Tag)
{
    UNREFERENCED_PARAMETER(PoolType);
    UNREFERENCED_PARAMETER(Tag);
    RamVolumeBlocks++;
    return malloc(Size ? Size : 1);
}

extern "C" void NtfsFreePool(void *Object)
{
    RamVolumeBlocks -= Object != NULL;
    free(Object);
}

extern "C" void NtfsInitializeMutex(PFAST_MUTEX Mutex) { ExInitializeFastMutex(Mutex); }
extern "C" void NtfsAcquireMutex(PFAST_MUTEX Mutex) { ExAcquireFastMutex(Mutex); }
extern "C" void NtfsReleaseMutex(PFAST_MUTEX Mutex) { ExReleaseFastMutex(Mutex); }

extern "C" void *NtfsReadPointerAcquire(void *const volatile *Source)
{
    return __atomic_load_n(Source, __ATOMIC_ACQUIRE);
}

extern "C" void NtfsWritePointerRelease(void *volatile *Destination, void *Value)
{
    __atomic_store_n(Destination, Value, __ATOMIC_RELEASE);
}

extern "C" NTSTATUS NtfsQuerySystemTime(PULONGLONG NtfsTime)
{
    *NtfsTime = RamClock += 10000000;
    return STATUS_SUCCESS;
}

extern "C" NTSTATUS NtfsReadVolumeContext(void *Context, ULONG BytesPerSector, ULONGLONG Offset, ULONG Length,
                                          PUCHAR Buffer)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(BytesPerSector);
    if (RamVolumeFailReadAfter == 0)
    {
        RamVolumeFailedReads++;
        return STATUS_DISK_CORRUPT_ERROR;
    }
    if (RamVolumeFailReadAfter > 0)
        RamVolumeFailReadAfter--;
    return RamCopy(Offset, Length, Buffer, RamVolume + Offset);
}

extern "C" NTSTATUS NtfsWriteVolumeContext(void *Context, ULONG BytesPerSector, ULONGLONG Offset, ULONG Length,
                                           PUCHAR Buffer)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(BytesPerSector);
    if (RamVolumeFailWriteAfter == 0)
        return STATUS_MEDIA_WRITE_PROTECTED;
    if (RamVolumeFailWriteAfter > 0)
        RamVolumeFailWriteAfter--;
    return RamCopy(Offset, Length, RamVolume + Offset, Buffer);
}

extern "C" NTSTATUS NtfsReadVolume(ULONGLONG Offset, ULONG Length, PUCHAR Buffer)
{
    return NtfsReadVolumeContext(NULL, 512, Offset, Length, Buffer);
}

extern "C" NTSTATUS NtfsWriteVolume(ULONGLONG Offset, ULONG Length, PUCHAR Buffer)
{
    return NtfsWriteVolumeContext(NULL, 512, Offset, Length, Buffer);
}

extern "C" NTSTATUS NtfsFlushVolumeContext(void *Context)
{
    UNREFERENCED_PARAMETER(Context);
    return STATUS_SUCCESS;
}

BOOLEAN NtfsIsNameInExpressionFallback(PUNICODE_STRING Expression, PUNICODE_STRING Name, BOOLEAN IgnoreCase,
                                       PWCHAR UpcaseTable);

extern "C" BOOLEAN NtfsIsNameInExpression(PUNICODE_STRING Expression, PUNICODE_STRING Name, BOOLEAN IgnoreCase,
                                          PWCHAR UpcaseTable)
{
    return NtfsIsNameInExpressionFallback(Expression, Name, IgnoreCase, UpcaseTable);
}

extern "C" NTSTATUS NtfsGenerate8dot3Name(PCUNICODE_STRING Name, PGENERATE_NAME_CONTEXT Context,
                                          PUNICODE_STRING ShortName)
{
    return NtfsGenerate8dot3NameFallback(Name, Context, ShortName);
}
