/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive optimization backend over the LiberNT NTFS library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <string>
#include <vector>
#define WIN32_NO_STATUS
#include "volume.h"
#include <ndk/rtlfuncs.h>

/* The host has no process block; the heap below ignores its handle */
#undef RtlGetProcessHeap
#define RtlGetProcessHeap() ((PVOID)1)
#include "sdk/lib/fslib/ntfslib_new/env/um/um.cpp"
#include <ntfslib_new.h>
#include <ntfsformat.h>
#include <hostcheck.h>

#include <fcntl.h>
#include <sys/types.h>

extern "C"
{
int close(int);
ssize_t pread(int, void *, size_t, off_t);
ssize_t pwrite(int, const void *, size_t, off_t);

PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size) { return malloc(Size); }
LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Block) { free(Block); return TRUE; }
NTSTATUS NTAPI NtYieldExecution(VOID) { return STATUS_NO_YIELD_PERFORMED; }
NTSTATUS NTAPI LdrGetDllHandle(PWSTR Path, PULONG Characteristics, PUNICODE_STRING Name, PVOID *Base) { return STATUS_DLL_NOT_FOUND; }

NTSTATUS NTAPI NtQuerySystemTime(PLARGE_INTEGER Time)
{
    Time->QuadPart = 134000000000000000LL;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
NtDeviceIoControlFile(HANDLE File, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID ApcContext, PIO_STATUS_BLOCK IoStatus,
                      ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    HOST_CHECK(Code == IOCTL_DISK_GET_DRIVE_GEOMETRY && OutputLength == sizeof(DISK_GEOMETRY));
    RtlZeroMemory(Output, OutputLength);
    static_cast<PDISK_GEOMETRY>(Output)->BytesPerSector = 512;
    return IoStatus->Status = STATUS_SUCCESS;
}

NTSTATUS NTAPI
NtReadFile(HANDLE File, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID ApcContext, PIO_STATUS_BLOCK IoStatus, PVOID Buffer,
           ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    ssize_t Done = pread((int)(LONG_PTR)File, Buffer, Length, Offset->QuadPart);

    HOST_CHECK(!((Offset->QuadPart | Length) & 511));
    IoStatus->Information = Done < 0 ? 0 : Done;
    return IoStatus->Status = Done < 0 ? STATUS_UNEXPECTED_IO_ERROR : STATUS_SUCCESS;
}

NTSTATUS NTAPI
NtWriteFile(HANDLE File, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID ApcContext, PIO_STATUS_BLOCK IoStatus, PVOID Buffer,
            ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    ssize_t Done = pwrite((int)(LONG_PTR)File, Buffer, Length, Offset->QuadPart);

    HOST_CHECK(!((Offset->QuadPart | Length) & 511));
    IoStatus->Information = Done < 0 ? 0 : Done;
    return IoStatus->Status = Done < 0 ? STATUS_UNEXPECTED_IO_ERROR : STATUS_SUCCESS;
}

NTSTATUS NTAPI NtFlushBuffersFile(HANDLE File, PIO_STATUS_BLOCK IoStatus) { return IoStatus->Status = STATUS_SUCCESS; }
}

/* The library replaces operator delete for the whole program, the containers below included */
void *
operator new(size_t Size)
{
    void *Block = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size ? Size : 1);

    if (!Block)
        abort();
    return Block;
}

static PNtfsVolume Volume;

struct OpenStream
{
    PNtfsFileRecord File;
    AttributeType Type;
    PWSTR Name;
};

static NTSTATUS
WriteImage(void *Context, ULONGLONG Offset, ULONG Length, const void *Buffer)
{
    return pwrite(*(int *)Context, Buffer, Length, (off_t)Offset) == (ssize_t)Length ? STATUS_SUCCESS
                                                                                  : STATUS_INVALID_DEVICE_STATE;
}

static void *
AllocateBuffer(void *, ULONG Length)
{
    return malloc(Length);
}

static void
FreeBuffer(void *, void *Buffer)
{
    free(Buffer);
}

static ULONG
Length(PCWSTR Text)
{
    ULONG Count = 0;

    while (Text[Count])
        ++Count;
    return Count;
}

static NTSTATUS
Lookup(PCWSTR Path, PNtfsFileRecord *File)
{
    return NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), (PWCHAR)Path, File);
}

BOOL
VolumeReserve(const char *Image, ULONGLONG Sectors)
{
    std::vector<UCHAR> Zero(1024 * 1024);
    const ULONGLONG Size = Sectors * 512;
    int Descriptor = open(Image, O_RDWR | O_CREAT | O_TRUNC, 0644);
    ULONGLONG Offset = 0;

    if (Descriptor < 0)
        return FALSE;
    while (Offset < Size && pwrite(Descriptor, Zero.data(), Zero.size(), (off_t)Offset) == (ssize_t)Zero.size())
        Offset += Zero.size();
    return close(Descriptor) == 0 && Offset == Size;
}

BOOL
VolumeFormat(const char *Image, ULONGLONG Sectors, ULONG SectorsPerCluster)
{
    NtfsFormatParameters Parameters = {};
    WCHAR Label[] = L"DEFRAG";
    int Descriptor = open(Image, O_RDWR);
    NTSTATUS Status;

    if (Descriptor < 0)
        return FALSE;
    Parameters.TotalSectors = Sectors;
    Parameters.BytesPerSector = 512;
    Parameters.SectorsPerCluster = SectorsPerCluster;
    Parameters.SectorsPerTrack = 63;
    Parameters.NumberOfHeads = 255;
    Parameters.MediaDescriptor = 0xF8;
    Parameters.CurrentTime = 134000000000000000ULL;
    Parameters.VolumeLabel = Label;
    Parameters.QuickFormat = TRUE;
    Parameters.IoContext = &Descriptor;
    Parameters.Write = WriteImage;
    Parameters.Allocate = AllocateBuffer;
    Parameters.Free = FreeBuffer;
    Status = NtfsVolumeFormat(&Parameters);
    close(Descriptor);
    return NT_SUCCESS(Status);
}

static DWORD
QueryGeometry(PVOID, PDEFRAG_GEOMETRY Geometry)
{
    NtfsVolumeInformation Information;

    if (!NT_SUCCESS(NtfsVolumeQueryInformation(Volume, &Information)))
        return ERROR_GEN_FAILURE;
    *Geometry = {};
    Geometry->TotalClusters = Information.TotalClusters;
    Geometry->BytesPerCluster = Information.BytesPerCluster;
    return ERROR_SUCCESS;
}

static DWORD
ReadBitmap(PVOID, PUCHAR *Bitmap, PULONGLONG Clusters)
{
    ULONGLONG Returned;
    ULONG Size = (ULONG)((NtfsVolumeGetClustersInVolume(Volume) + 7) / 8);

    *Bitmap = (PUCHAR)malloc(Size);
    if (!*Bitmap)
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!NT_SUCCESS(NtfsVolumeReadBitmap(Volume, 0, &Returned, Clusters, *Bitmap, &Size)))
    {
        free(*Bitmap);
        *Bitmap = NULL;
        return ERROR_GEN_FAILURE;
    }
    return ERROR_SUCCESS;
}

static bool
Walk(const std::u16string &Path, PDEFRAG_STREAM_CALLBACK Callback, PVOID Context)
{
    PNtfsDirectory Directory = NtfsDirectoryCreate(Volume);
    std::vector<std::u16string> Children;
    PNtfsFileRecord File = NULL;
    NtfsDirectoryEntry Entry;
    bool Continue = true;

    if (NT_SUCCESS(Lookup((PCWSTR)Path.c_str(), &File)) && NT_SUCCESS(NtfsDirectoryLoadDirectory(Directory, File)))
    {
        for (BOOLEAN Restart = TRUE; NT_SUCCESS(NtfsDirectoryReadNext(Directory, Restart, &Entry)); Restart = FALSE)
        {
            std::u16string Name((const char16_t *)Entry.Name, Entry.NameLength);

            if (Name == u"." || Name == u".." || Name[0] == u'$')
                continue;
            Children.push_back((Path == u"\\" ? Path : Path + u"\\") + Name +
                               (Entry.FileAttributes & FN_DIRECTORY ? u"/" : u""));
        }
    }
    NtfsDirectoryDestroy(Directory);
    NtfsFileRecordDestroy(File);
    for (std::u16string &Child : Children)
    {
        bool IsDirectory = Child.back() == u'/';

        if (IsDirectory)
            Child.pop_back();
        Continue = Continue && Callback(Context, (PCWSTR)Child.c_str(), IsDirectory ? DEFRAG_STREAM_DIRECTORY : 0);
        if (Continue && IsDirectory)
            Continue = Walk(Child, Callback, Context);
    }
    return Continue;
}

static DWORD
Enumerate(PVOID, PDEFRAG_STREAM_CALLBACK Callback, PVOID Context)
{
    Walk(u"\\", Callback, Context);
    return ERROR_SUCCESS;
}

static DWORD
Open(PVOID, PCWSTR Path, PVOID *Stream)
{
    OpenStream *Result = new OpenStream();

    if (!NT_SUCCESS(Lookup(Path, &Result->File)))
    {
        delete Result;
        return ERROR_FILE_NOT_FOUND;
    }
    Result->Type = TypeData;
    if (NtfsFileRecordGetHeader(Result->File)->Flags & FR_IS_DIRECTORY)
    {
        Result->Type = TypeIndexAllocation;
        Result->Name = (PWSTR)L"$I30";
    }
    *Stream = Result;
    return ERROR_SUCCESS;
}

static DWORD
GetExtents(PVOID, PVOID Stream, PDEFRAG_EXTENT *Extents, PULONG Count)
{
    OpenStream *Open = (OpenStream *)Stream;
    std::vector<NtfsRetrievalExtent> Raw(65536);
    ULONG Size = (ULONG)Raw.size();
    ULONGLONG Vcn = 0;
    NTSTATUS Status = NtfsFileRecordQueryRetrievalPointers(Open->File, Open->Type, Open->Name, 0, &Vcn, Raw.data(), &Size);

    *Extents = NULL;
    *Count = 0;
    if (!NT_SUCCESS(Status))
        return ERROR_SUCCESS;
    *Extents = (PDEFRAG_EXTENT)malloc((Size + 1) * sizeof(**Extents));
    for (ULONG Index = 0; Index < Size; Vcn = Raw[Index++].NextVcn)
    {
        if (Raw[Index].Lcn >= 0)
            (*Extents)[(*Count)++] = { Vcn, (ULONGLONG)Raw[Index].Lcn, Raw[Index].NextVcn - Vcn };
    }
    return ERROR_SUCCESS;
}

static DWORD
Move(PVOID, PVOID Stream, ULONGLONG Vcn, ULONGLONG Lcn, ULONG Count)
{
    OpenStream *Open = (OpenStream *)Stream;
    NTSTATUS Status = NtfsFileRecordMoveClusters(Open->File, Open->Type, Open->Name, Vcn, Lcn, Count);

    if (NT_SUCCESS(Status))
        return ERROR_SUCCESS;
    return Status == STATUS_INVALID_PARAMETER ? ERROR_INVALID_PARAMETER : ERROR_ACCESS_DENIED;
}

static VOID
Close(PVOID, PVOID Stream)
{
    NtfsFileRecordDestroy(((OpenStream *)Stream)->File);
    delete (OpenStream *)Stream;
}

static BOOL
Progress(PVOID, DEFRAG_PHASE, ULONG)
{
    return TRUE;
}

BOOL
VolumeOpen(const char *Image, DEFRAG_BACKEND *Backend)
{
    ULONG BytesPerSector;

    *Backend = { NULL, QueryGeometry, ReadBitmap, Enumerate, Open, GetExtents, Move, Close, Progress };
    if (!NT_SUCCESS(NtfsDiskInitializeUm((HANDLE)(LONG_PTR)open(Image, O_RDWR), &BytesPerSector)))
        return FALSE;
    NtfsSetReadOnlyMode(FALSE);
    return NT_SUCCESS(NtfsProbePartitionAndOpenVolume(BytesPerSector, &Volume));
}

VOID
VolumeClose(VOID)
{
    NtfsVolumeDestroy(Volume);
    Volume = NULL;
    close((int)(LONG_PTR)VolumeHandle);
}

BOOL
VolumeCreate(PCWSTR Path, BOOL Directory, ULONG Flags)
{
    PNtfsFileRecord File = NULL;
    NTSTATUS Status = NtfsMasterFileTableCreateFile(NtfsVolumeGetMft(Volume), (PWCHAR)Path, Length(Path), Directory != 0,
                                                    0, &File);

    if (NT_SUCCESS(Status) && (Flags & VOLUME_COMPRESSED))
        Status = NtfsFileRecordSetCompression(File, NULL, TRUE);
    if (NT_SUCCESS(Status) && (Flags & VOLUME_SPARSE))
        Status = NtfsFileRecordSetSparse(File, TypeData, NULL, TRUE);
    NtfsFileRecordDestroy(File);
    return NT_SUCCESS(Status);
}

BOOL
VolumeWrite(PCWSTR Path, ULONGLONG Offset, const UCHAR *Data, ULONG Size)
{
    PNtfsFileRecord File = NULL;
    LARGE_INTEGER Position;
    ULONG Written = Size;
    NTSTATUS Status = Lookup(Path, &File);

    Position.QuadPart = (LONGLONG)Offset;
    if (NT_SUCCESS(Status))
        Status = NtfsFileRecordWriteFileData(File, TypeData, NULL, (PUCHAR)Data, &Written, &Position);
    NtfsFileRecordDestroy(File);
    return NT_SUCCESS(Status);
}

BOOL
VolumeRead(PCWSTR Path, ULONGLONG Offset, UCHAR *Data, ULONG Size)
{
    PNtfsFileRecord File = NULL;
    ULONG Left = Size;
    NTSTATUS Status = Lookup(Path, &File);

    if (NT_SUCCESS(Status))
        Status = NtfsFileRecordCopyData(File, TypeData, NULL, Data, &Left, Offset);
    NtfsFileRecordDestroy(File);
    return NT_SUCCESS(Status);
}

BOOL
VolumeDelete(PCWSTR Path)
{
    return NT_SUCCESS(NtfsMasterFileTableDeleteFile(NtfsVolumeGetMft(Volume), (PWCHAR)Path, Length(Path), FALSE));
}

ULONGLONG
VolumeCheckErrors(VOID)
{
    NtfsCheckResult Result = {};

    return NT_SUCCESS(NtfsVolumeCheck(Volume, FALSE, NULL, NULL, &Result)) ? Result.Errors : ~0ULL;
}
