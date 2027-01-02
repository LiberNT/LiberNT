/*
 * PROJECT:     LiberNT storage expansion tool
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Grow the last MBR partition and its NTFS volume to the end of the disk
 * COPYRIGHT:   Copyright 2026 Ahmed Arif
 */

#include "expandcore.h"

#include <stddef.h>
#include <string.h>

#ifndef EXPAND_VOLUME_ONLY
#include <stdarg.h>
#include <stdio.h>

#ifdef _WIN32
#define ExpandVsnprintf _vsnprintf
#else
#define ExpandVsnprintf vsnprintf
#endif
#endif

#define ALIGN_UP8(x) (((x) + 7) & ~(uint64_t)7)

#define MBR_TABLE_OFFSET      0x1BE
#define MBR_SIGNATURE_OFFSET  0x1FE
#define MBR_SIGNATURE         0xAA55
#define MBR_ENTRY_COUNT       4
#define MBR_TYPE_EMPTY        0x00
#define MBR_TYPE_EXTENDED     0x05
#define MBR_TYPE_EXTENDED_LBA 0x0F
#define MBR_TYPE_GPT          0xEE

/*
 * "EFI PART", the GPT header signature, as it appears on disk.  A GPT keeps
 * two copies: the primary header in LBA 1 and a backup in the very last
 * sector, each followed (or preceded) by 32 sectors of partition entries.
 */
#define GPT_SIGNATURE         0x5452415020494645ULL
#define GPT_SIGNATURE_LOW     0x20494645
#define GPT_SIGNATURE_HIGH    0x54524150
#define GPT_RESERVED_SECTORS  33
#define GPT_HEADER_MIN_SIZE   92
#define GPT_ENTRY_MIN_SIZE    128
#define GPT_MAX_ENTRY_BYTES   32768

#define NTFS_FILE_MAGIC       0x454C4946
#ifndef EXPAND_VOLUME_ONLY
#define NTFS_RECORD_MFTMIRR   1
#define NTFS_RECORD_LOGFILE   2
#endif
#define NTFS_RECORD_BITMAP    6
#define NTFS_RECORD_BADCLUS   8

#define ATTR_TYPE_DATA        0x80
#define ATTR_TYPE_END         0xFFFFFFFF
#define ATTR_COMPRESSION_MASK 0x00FF
#define ATTR_ENCRYPTED        0x4000
#define ATTR_SPARSE           0x8000
#define ATTR_NONRESIDENT_HEADER_SIZE 0x40

#define MAX_RUNS              512
#define MAX_RECORD_SIZE       16384
#define MAX_MAPPING_PAIRS     4096
#define MAX_SECTOR_SIZE       4096
#define BITMAP_CHUNK          65536

#pragma pack(push, 1)

typedef struct _MBR_ENTRY
{
    uint8_t  Status;
    uint8_t  StartChs[3];
    uint8_t  Type;
    uint8_t  EndChs[3];
    uint32_t StartLba;
    uint32_t SectorCount;
} MBR_ENTRY;

typedef struct _GPT_HEADER
{
    uint64_t Signature;
    uint32_t Revision;
    uint32_t HeaderSize;
    uint32_t HeaderCrc32;
    uint32_t Reserved;
    uint64_t MyLba;
    uint64_t AlternateLba;
    uint64_t FirstUsableLba;
    uint64_t LastUsableLba;
    uint8_t  DiskGuid[16];
    uint64_t EntryArrayLba;
    uint32_t EntryCount;
    uint32_t EntrySize;
    uint32_t EntryArrayCrc32;
} GPT_HEADER;

typedef struct _GPT_ENTRY
{
    uint8_t  TypeGuid[16];
    uint8_t  UniqueGuid[16];
    uint64_t StartingLba;
    uint64_t EndingLba;
    uint64_t Attributes;
    uint8_t  Name[72];
} GPT_ENTRY;

typedef struct _NTFS_BOOT_SECTOR
{
    uint8_t  JumpInstruction[3];
    uint8_t  OemId[8];
    uint16_t BytesPerSector;
    uint8_t  SectorsPerCluster;
    uint8_t  Reserved0[7];
    uint8_t  MediaDescriptor;
    uint8_t  Reserved1[2];
    uint16_t SectorsPerTrack;
    uint16_t NumberOfHeads;
    uint32_t HiddenSectors;
    uint8_t  Reserved3[4];
    uint32_t Unknown;
    uint64_t SectorsInVolume;
    uint64_t MftLcn;
    uint64_t MftMirrLcn;
    int8_t   ClustersPerFileRecord;
    uint8_t  Reserved4[3];
    int8_t   ClustersPerIndexRecord;
    uint8_t  Reserved5[3];
    uint64_t SerialNumber;
    uint32_t Checksum;
} NTFS_BOOT_SECTOR;

typedef struct _NTFS_RECORD_HEADER
{
    uint32_t Magic;
    uint16_t UpdateSequenceOffset;
    uint16_t SizeOfUpdateSequence;
    uint64_t LogFileSequenceNumber;
} NTFS_RECORD_HEADER;

typedef struct _NTFS_FILE_RECORD_HEADER
{
    NTFS_RECORD_HEADER Header;
    uint16_t SequenceNumber;
    uint16_t HardLinkCount;
    uint16_t AttributeOffset;
    uint16_t Flags;
    uint32_t ActualSize;
    uint32_t AllocatedSize;
    uint64_t BaseFileRecord;
    uint16_t NextAttributeId;
    uint16_t Padding;
    uint32_t MftRecordNumber;
} NTFS_FILE_RECORD_HEADER;

typedef struct _NTFS_ATTRIBUTE
{
    uint32_t Type;
    uint32_t Length;
    uint8_t  IsNonResident;
    uint8_t  NameLength;
    uint16_t NameOffset;
    uint16_t Flags;
    uint16_t AttributeId;
    uint64_t FirstVcn;
    uint64_t LastVcn;
    uint16_t DataRunsOffset;
    uint16_t CompressionUnitSize;
    uint32_t Reserved;
    uint64_t AllocatedSize;
    uint64_t DataSize;
    uint64_t InitializedSize;
} NTFS_ATTRIBUTE;

#pragma pack(pop)

typedef struct _NTFS_RUN
{
    uint64_t Lcn;
    uint64_t Length;
    int Sparse;
} NTFS_RUN;

typedef struct _NTFS_WORKSPACE
{
    uint8_t Record[MAX_RECORD_SIZE];
    uint8_t Staged[MAX_RECORD_SIZE];
    uint8_t Chunk[BITMAP_CHUNK];
    uint8_t Encoded[MAX_MAPPING_PAIRS];
    uint8_t Boot[MAX_SECTOR_SIZE];
    NTFS_RUN Runs[MAX_RUNS];
} NTFS_WORKSPACE;

typedef char NTFS_WORKSPACE_FITS[sizeof(NTFS_WORKSPACE) <= EXPAND_WORKSPACE_BYTES ? 1 : -1];

typedef struct _NTFS_CONTEXT
{
    EXPAND_DEVICE* Device;
    NTFS_WORKSPACE* Work;
    uint64_t PartitionStart;
    uint64_t MftLcn;
    uint64_t MftMirrLcn;
    uint32_t MirrorRecords;
    uint64_t OldClusters;
    uint64_t NewClusters;
    uint32_t BytesPerSector;
    uint32_t ClusterSize;
    uint32_t RecordSize;
} NTFS_CONTEXT;

const char*
ExpandStatusText(int Status)
{
    switch (Status)
    {
        case EXPAND_OK: return "success";
        case EXPAND_IO_ERROR: return "disk I/O failed";
        case EXPAND_NO_MBR: return "no MBR partition table found";
        case EXPAND_GPT_UNSUPPORTED: return "GPT disks are not supported";
        case EXPAND_NOT_LAST: return "the target partition is not the last one on the disk";
        case EXPAND_NOTHING_TO_DO: return "nothing to expand";
        case EXPAND_NOT_NTFS: return "the target partition does not hold an NTFS volume";
        case EXPAND_CORRUPT: return "unexpected on-disk metadata";
        case EXPAND_NO_ROOM: return "no room for the new run list";
        case EXPAND_BAD_PARAMETER: return "invalid parameter";
        case EXPAND_TOO_LARGE: return "the requested size does not fit an MBR partition entry";
        case EXPAND_STALE_GPT:
            return "a leftover GPT header lies inside an MBR partition, so it "
                   "cannot be erased without touching the partition's data";
        default: return "unknown error";
    }
}

#ifndef EXPAND_VOLUME_ONLY
static void
Report(EXPAND_DEVICE* Device, const char* Format, ...)
{
    char Line[256];
    va_list Args;

    if (!Device->Log)
        return;

    va_start(Args, Format);
    ExpandVsnprintf(Line, sizeof(Line) - 1, Format, Args);
    va_end(Args);
    Line[sizeof(Line) - 1] = 0;
    Device->Log(Device->Context, Line);
}
#endif

static int
IsPowerOfTwo(uint64_t Value)
{
    return Value != 0 && (Value & (Value - 1)) == 0;
}

/* Records on large sectors may use a 512-byte update-sequence stride. */
#define MINIMUM_FIXUP_STRIDE 512u

static uint32_t
FixupStride(const NTFS_RECORD_HEADER* Header, uint32_t RecordSize, uint32_t BytesPerSector)
{
    uint32_t Count = Header->SizeOfUpdateSequence;
    uint32_t UsaSize = Count * 2;
    uint32_t Stride;

    if (Count < 2 ||
        RecordSize < BytesPerSector ||
        (RecordSize % BytesPerSector) != 0 ||
        (Header->UpdateSequenceOffset & 1) != 0 ||
        Header->UpdateSequenceOffset < offsetof(NTFS_FILE_RECORD_HEADER, Padding))
    {
        return 0;
    }
    Stride = RecordSize / (Count - 1);
    if (Stride * (Count - 1) != RecordSize ||
        Stride < MINIMUM_FIXUP_STRIDE ||
        Stride > BytesPerSector ||
        !IsPowerOfTwo(Stride) ||
        Header->UpdateSequenceOffset + UsaSize > Stride - 2)
    {
        return 0;
    }
    return Stride;
}

static int
ApplyFixup(uint8_t* Record, uint32_t RecordSize, uint32_t BytesPerSector)
{
    NTFS_RECORD_HEADER* Header = (NTFS_RECORD_HEADER*)Record;
    uint32_t Stride = FixupStride(Header, RecordSize, BytesPerSector);
    uint16_t* Usa;
    uint8_t* SectorTail;
    uint32_t Count = Header->SizeOfUpdateSequence;
    uint32_t Index;

    if (Stride == 0)
        return 0;

    Usa = (uint16_t*)(Record + Header->UpdateSequenceOffset);
    SectorTail = Record + Stride - 2;

    for (Index = 1; Index < Count; Index++)
    {
        uint16_t Stamped;

        memcpy(&Stamped, SectorTail, 2);
        if (Stamped != Usa[0])
            return 0;
        memcpy(SectorTail, &Usa[Index], 2);
        SectorTail += Stride;
    }

    return 1;
}

static int
CommitFixup(uint8_t* Record, uint32_t RecordSize, uint32_t BytesPerSector)
{
    NTFS_RECORD_HEADER* Header = (NTFS_RECORD_HEADER*)Record;
    uint32_t Stride = FixupStride(Header, RecordSize, BytesPerSector);
    uint16_t* Usa;
    uint8_t* SectorTail;
    uint32_t Count = Header->SizeOfUpdateSequence;
    uint32_t Index;

    if (Stride == 0)
        return 0;

    Usa = (uint16_t*)(Record + Header->UpdateSequenceOffset);
    SectorTail = Record + Stride - 2;

    Usa[0]++;
    if (Usa[0] == 0)
        Usa[0]++;

    for (Index = 1; Index < Count; Index++)
    {
        memcpy(&Usa[Index], SectorTail, 2);
        memcpy(SectorTail, &Usa[0], 2);
        SectorTail += Stride;
    }

    return 1;
}

static uint32_t
SignedMappingBytes(int64_t Value)
{
    uint32_t Bytes;

    for (Bytes = 1; Bytes < 8; Bytes++)
    {
        int64_t Minimum = -((int64_t)1 << (Bytes * 8 - 1));
        int64_t Maximum = ((int64_t)1 << (Bytes * 8 - 1)) - 1;

        if (Value >= Minimum && Value <= Maximum)
            return Bytes;
    }

    return 8;
}

static int
DecodeRuns(const uint8_t* Buffer,
           const uint8_t* End,
           NTFS_RUN* Runs,
           uint32_t Maximum,
           uint32_t* Count)
{
    const uint8_t* Current = Buffer;
    uint64_t Lcn = 0;
    uint32_t Total = 0;

    if (Buffer > End)
        return 0;

    while (Current < End && *Current != 0)
    {
        uint8_t Header = *Current++;
        uint32_t LengthBytes = Header & 0x0F;
        uint32_t OffsetBytes = Header >> 4;
        uint64_t Length = 0;
        int64_t Delta = 0;
        uint32_t Index;

        if (LengthBytes == 0 || LengthBytes > 8 || OffsetBytes > 8)
            return 0;
        if ((uint64_t)(End - Current) < (uint64_t)LengthBytes + OffsetBytes)
            return 0;
        if (Total >= Maximum)
            return 0;

        for (Index = 0; Index < LengthBytes; Index++)
            Length |= (uint64_t)Current[Index] << (Index * 8);
        Current += LengthBytes;

        if (Length == 0)
            return 0;

        if (OffsetBytes != 0)
        {
            for (Index = 0; Index < OffsetBytes; Index++)
                Delta |= (int64_t)((uint64_t)Current[Index] << (Index * 8));
            if (OffsetBytes < 8 && (Current[OffsetBytes - 1] & 0x80) != 0)
                Delta |= -((int64_t)1 << (OffsetBytes * 8));
            Current += OffsetBytes;

            Lcn = (uint64_t)((int64_t)Lcn + Delta);
            Runs[Total].Lcn = Lcn;
            Runs[Total].Sparse = 0;
        }
        else
        {
            Runs[Total].Lcn = 0;
            Runs[Total].Sparse = 1;
        }

        Runs[Total].Length = Length;
        Total++;
    }

    *Count = Total;
    return 1;
}

static uint32_t
EncodeRuns(const NTFS_RUN* Runs, uint32_t Count, uint8_t* Buffer, uint32_t Capacity)
{
    uint64_t Previous = 0;
    uint32_t Offset = 0;
    uint32_t Index;

    for (Index = 0; Index < Count; Index++)
    {
        uint32_t LengthBytes;
        uint32_t OffsetBytes = 0;
        int64_t Delta = 0;
        uint32_t Byte;

        if (Runs[Index].Length == 0)
            return 0;

        LengthBytes = SignedMappingBytes((int64_t)Runs[Index].Length);

        if (!Runs[Index].Sparse)
        {
            Delta = (int64_t)(Runs[Index].Lcn - Previous);
            OffsetBytes = SignedMappingBytes(Delta);
        }

        if (Offset + 1 + LengthBytes + OffsetBytes + 1 > Capacity)
            return 0;

        Buffer[Offset++] = (uint8_t)((OffsetBytes << 4) | LengthBytes);
        for (Byte = 0; Byte < LengthBytes; Byte++)
            Buffer[Offset++] = (uint8_t)(Runs[Index].Length >> (Byte * 8));
        for (Byte = 0; Byte < OffsetBytes; Byte++)
            Buffer[Offset++] = (uint8_t)((uint64_t)Delta >> (Byte * 8));

        if (!Runs[Index].Sparse)
            Previous = Runs[Index].Lcn;
    }

    if (Offset + 1 > Capacity)
        return 0;
    Buffer[Offset++] = 0;

    return Offset;
}

static NTFS_ATTRIBUTE*
FindAttribute(uint8_t* Record,
              uint32_t RecordSize,
              uint32_t Type,
              const uint16_t* Name,
              uint32_t NameLength)
{
    NTFS_FILE_RECORD_HEADER* Header = (NTFS_FILE_RECORD_HEADER*)Record;
    uint32_t Offset = Header->AttributeOffset;

    if (Offset < sizeof(NTFS_FILE_RECORD_HEADER))
        return NULL;

    while (Offset + 8 <= RecordSize)
    {
        NTFS_ATTRIBUTE* Attribute = (NTFS_ATTRIBUTE*)(Record + Offset);
        uint32_t Next;

        if (Attribute->Type == ATTR_TYPE_END)
            return NULL;

        if (Attribute->Length < 0x18 ||
            Attribute->Length > RecordSize - Offset ||
            (Attribute->Length & 7) != 0)
        {
            return NULL;
        }

        Next = Offset + Attribute->Length;

        if (Attribute->Type == Type &&
            Attribute->NameLength == NameLength &&
            (NameLength == 0 ||
             ((uint32_t)Attribute->NameOffset + NameLength * 2 <= Attribute->Length &&
              memcmp(Record + Offset + Attribute->NameOffset, Name, NameLength * 2) == 0)))
        {
            return Attribute;
        }

        Offset = Next;
    }

    return NULL;
}

static int
ReadRecord(NTFS_CONTEXT* Context, uint32_t Number, uint8_t* Record)
{
    uint64_t Offset = Context->PartitionStart +
                      Context->MftLcn * Context->ClusterSize +
                      (uint64_t)Number * Context->RecordSize;

    if (!Context->Device->Read(Context->Device->Context, Offset, Context->RecordSize, Record))
        return EXPAND_IO_ERROR;

    if (((NTFS_FILE_RECORD_HEADER*)Record)->Header.Magic != NTFS_FILE_MAGIC)
        return EXPAND_CORRUPT;

    if (!ApplyFixup(Record, Context->RecordSize, Context->BytesPerSector))
        return EXPAND_CORRUPT;

    return EXPAND_OK;
}

static int
WriteRecord(NTFS_CONTEXT* Context, uint32_t Number, uint8_t* Record)
{
    uint64_t Offset = Context->PartitionStart +
                      Context->MftLcn * Context->ClusterSize +
                      (uint64_t)Number * Context->RecordSize;

    if (!CommitFixup(Record, Context->RecordSize, Context->BytesPerSector))
        return EXPAND_CORRUPT;

    if (!Context->Device->Write(Context->Device->Context, Offset, Context->RecordSize, Record))
        return EXPAND_IO_ERROR;

    if (Number < Context->MirrorRecords)
    {
        Offset = Context->PartitionStart +
                 Context->MftMirrLcn * Context->ClusterSize +
                 (uint64_t)Number * Context->RecordSize;
        if (!Context->Device->Write(Context->Device->Context, Offset, Context->RecordSize, Record))
            return EXPAND_IO_ERROR;
    }

    return EXPAND_OK;
}

static int
ReplaceRuns(NTFS_CONTEXT* Context,
            uint8_t* Record,
            NTFS_ATTRIBUTE* Attribute,
            const NTFS_RUN* Runs,
            uint32_t RunCount,
            uint64_t LastVcn,
            uint64_t AllocatedSize,
            uint64_t DataSize,
            uint64_t InitializedSize)
{
    uint8_t* Encoded = Context->Work->Encoded;
    NTFS_FILE_RECORD_HEADER* Header = (NTFS_FILE_RECORD_HEADER*)Record;
    uint32_t AttributeOffset = (uint32_t)((uint8_t*)Attribute - Record);
    uint32_t RunsOffset = Attribute->DataRunsOffset;
    uint32_t OldLength = Attribute->Length;
    uint32_t Limit = Header->AllocatedSize < Context->RecordSize ? Header->AllocatedSize : Context->RecordSize;
    uint32_t EncodedLength;
    uint32_t NewLength;
    uint32_t Tail;

    if (RunsOffset < ATTR_NONRESIDENT_HEADER_SIZE || RunsOffset >= OldLength ||
        Header->ActualSize > Limit ||
        Header->ActualSize < AttributeOffset + OldLength + 4)
    {
        return EXPAND_CORRUPT;
    }
    Tail = Header->ActualSize - (AttributeOffset + OldLength);

    EncodedLength = EncodeRuns(Runs, RunCount, Encoded, MAX_MAPPING_PAIRS);
    if (EncodedLength == 0)
        return EXPAND_CORRUPT;

    NewLength = (uint32_t)ALIGN_UP8((uint64_t)RunsOffset + EncodedLength);
    if (AttributeOffset + NewLength + Tail > Limit)
        return EXPAND_NO_ROOM;

    if (NewLength > OldLength)
        memmove(Record + AttributeOffset + NewLength, Record + AttributeOffset + OldLength, Tail);

    memset((uint8_t*)Attribute + RunsOffset, 0, NewLength - RunsOffset);
    memcpy((uint8_t*)Attribute + RunsOffset, Encoded, EncodedLength);

    if (NewLength < OldLength)
        memmove(Record + AttributeOffset + NewLength, Record + AttributeOffset + OldLength, Tail);

    Attribute->Length = NewLength;
    Attribute->LastVcn = LastVcn;
    Attribute->AllocatedSize = AllocatedSize;
    Attribute->DataSize = DataSize;
    Attribute->InitializedSize = InitializedSize;
    Header->ActualSize = AttributeOffset + NewLength + Tail;

    return EXPAND_OK;
}

static int
RunsTransfer(NTFS_CONTEXT* Context,
             const NTFS_RUN* Runs,
             uint32_t RunCount,
             uint64_t FileOffset,
             uint32_t Length,
             uint8_t* Buffer,
             int Write)
{
    uint32_t ClusterSize = Context->ClusterSize;
    uint32_t Done = 0;

    while (Done < Length)
    {
        uint64_t Position = FileOffset + Done;
        uint64_t Vcn = Position / ClusterSize;
        uint64_t InCluster = Position % ClusterSize;
        uint64_t Base = 0;
        uint32_t Index;
        int Found = 0;

        for (Index = 0; Index < RunCount; Index++)
        {
            uint64_t RunVcn;
            uint64_t Disk;
            uint64_t Available;
            uint32_t Chunk;

            if (Vcn >= Base + Runs[Index].Length)
            {
                Base += Runs[Index].Length;
                continue;
            }

            if (Runs[Index].Sparse)
                return EXPAND_CORRUPT;

            RunVcn = Vcn - Base;
            Disk = Context->PartitionStart +
                   (Runs[Index].Lcn + RunVcn) * ClusterSize + InCluster;
            Available = (Runs[Index].Length - RunVcn) * ClusterSize - InCluster;
            Chunk = (uint32_t)(Available < Length - Done ? Available : Length - Done);

            if (Write)
            {
                if (!Context->Device->Write(Context->Device->Context, Disk, Chunk, Buffer + Done))
                    return EXPAND_IO_ERROR;
            }
            else
            {
                if (!Context->Device->Read(Context->Device->Context, Disk, Chunk, Buffer + Done))
                    return EXPAND_IO_ERROR;
            }

            Done += Chunk;
            Found = 1;
            break;
        }

        if (!Found)
            return EXPAND_CORRUPT;
    }

    return EXPAND_OK;
}

#ifndef EXPAND_VOLUME_ONLY
static int
ReadMbr(EXPAND_DEVICE* Device, uint8_t* Sector)
{
    if (!Device->Read(Device->Context, 0, Device->SectorSize, Sector))
        return EXPAND_IO_ERROR;

    if (*(uint16_t*)(Sector + MBR_SIGNATURE_OFFSET) != MBR_SIGNATURE)
        return EXPAND_NO_MBR;

    return EXPAND_OK;
}

/*
 * GPT protects both of its copies with CRC32 (the reflected IEEE polynomial),
 * over the header with its own CRC field taken as zero, and separately over
 * the whole partition entry array.  Firmware checks both, so a table written
 * without recomputing them reads as corrupt and is silently discarded in
 * favour of the other copy -- or of nothing at all.
 */
static uint32_t
Crc32(const uint8_t* Data, uint32_t Length)
{
    uint32_t Crc = 0xFFFFFFFFu;
    uint32_t i;
    int Bit;

    for (i = 0; i < Length; i++)
    {
        Crc ^= Data[i];
        for (Bit = 0; Bit < 8; Bit++)
            Crc = (Crc >> 1) ^ (0xEDB88320u & (uint32_t)-(int32_t)(Crc & 1));
    }
    return ~Crc;
}

static uint32_t
GptHeaderCrc(const GPT_HEADER* Header)
{
    uint8_t Copy[sizeof(*Header)];
    uint32_t Size = Header->HeaderSize;

    if (Size != sizeof(Copy))
        return 0;
    memcpy(Copy, Header, Size);
    /* The field is defined to read as zero while its own value is computed. */
    memset(Copy + 16, 0, 4);
    return Crc32(Copy, Size);
}

static int
GptReadHeader(EXPAND_DEVICE* Device, uint64_t Lba, GPT_HEADER* Header)
{
    uint8_t Sector[MAX_SECTOR_SIZE];

    if (!Device->Read(Device->Context, Lba * Device->SectorSize,
                      Device->SectorSize, Sector))
    {
        return EXPAND_IO_ERROR;
    }
    memcpy(Header, Sector, sizeof(*Header));

    if (Header->Signature != GPT_SIGNATURE)
        return EXPAND_NO_MBR;
    /* Only the fixed header is retained and rewritten by this implementation.
     * Reject extensions before computing a CRC over the captured structure. */
    if (Header->HeaderSize != sizeof(*Header))
    {
        return EXPAND_CORRUPT;
    }
    if (GptHeaderCrc(Header) != Header->HeaderCrc32)
        return EXPAND_CORRUPT;
    if (Header->EntrySize < GPT_ENTRY_MIN_SIZE ||
        (Header->EntrySize % 8) != 0 ||
        Header->EntryCount == 0 ||
        (uint64_t)Header->EntryCount * Header->EntrySize > GPT_MAX_ENTRY_BYTES)
    {
        return EXPAND_CORRUPT;
    }
    return EXPAND_OK;
}

static int
GptReadEntries(EXPAND_DEVICE* Device, const GPT_HEADER* Header, uint8_t* Entries)
{
    uint32_t Bytes = Header->EntryCount * Header->EntrySize;

    if (!Device->Read(Device->Context, Header->EntryArrayLba * Device->SectorSize,
                      Bytes, Entries))
    {
        return EXPAND_IO_ERROR;
    }
    if (Crc32(Entries, Bytes) != Header->EntryArrayCrc32)
        return EXPAND_CORRUPT;
    return EXPAND_OK;
}

static GPT_ENTRY*
GptEntryAt(uint8_t* Entries, const GPT_HEADER* Header, uint32_t Index)
{
    return (GPT_ENTRY*)(Entries + (uint64_t)Index * Header->EntrySize);
}

static int
GptEntryUsed(const GPT_ENTRY* Entry)
{
    int i;

    /* An unused slot is an all-zero type GUID. */
    for (i = 0; i < 16; i++)
    {
        if (Entry->TypeGuid[i] != 0)
            return 1;
    }
    return 0;
}

/*
 * Where the last usable sector falls once the backup copy is placed at the end
 * of *this* disk.  A GPT written for a smaller disk leaves its backup stranded
 * mid-disk, so the value is always recomputed rather than trusted.
 */
static uint64_t
GptLastUsable(EXPAND_DEVICE* Device, const GPT_HEADER* Header)
{
    uint64_t DiskSectors = Device->DiskSize / Device->SectorSize;
    uint64_t EntrySectors;

    EntrySectors = ((uint64_t)Header->EntryCount * Header->EntrySize +
                    Device->SectorSize - 1) / Device->SectorSize;
    if (DiskSectors < EntrySectors + 2)
        return 0;
    /* Backup header in the last sector, its entry array immediately before. */
    return DiskSectors - EntrySectors - 2;
}

/*
 * Chooses the GPT partition to grow and how far it may run.  Only the extent
 * is decided here; the NTFS sizing that follows is identical for either table
 * style, because it works from the partition's byte range alone.
 */
static int ExpandFinishPlan(EXPAND_DEVICE* Device, EXPAND_PLAN* Plan,
                            uint64_t MinimumGain);

static int
GptBuildPlan(EXPAND_DEVICE* Device,
             uint32_t PartitionNumber,
             uint64_t PadSectors,
             EXPAND_PLAN* Plan,
             uint64_t* PartitionSectors)
{
    uint8_t Entries[GPT_MAX_ENTRY_BYTES];
    GPT_HEADER Header;
    GPT_ENTRY* Entry;
    uint64_t LastUsable;
    uint64_t EndLba;
    uint64_t TargetEnd;
    uint32_t Index;
    uint32_t Ordinal = 0;
    int Target = -1;
    int Status;

    /*
     * Prefer the primary copy, but a disk whose primary was overwritten is
     * still described completely by the backup, which is the copy firmware
     * would fall back to as well.
     */
    Status = GptReadHeader(Device, 1, &Header);
    if (Status != EXPAND_OK)
    {
        uint64_t DiskSectors = Device->DiskSize / Device->SectorSize;

        if (DiskSectors == 0)
            return EXPAND_CORRUPT;
        Status = GptReadHeader(Device, DiskSectors - 1, &Header);
        if (Status != EXPAND_OK)
            return Status;
    }

    Status = GptReadEntries(Device, &Header, Entries);
    if (Status != EXPAND_OK)
        return Status;

    for (Index = 0; Index < Header.EntryCount; Index++)
    {
        Entry = GptEntryAt(Entries, &Header, Index);
        if (!GptEntryUsed(Entry) || Entry->EndingLba < Entry->StartingLba)
            continue;

        Ordinal++;

        if (PartitionNumber != 0)
        {
            if (Ordinal == PartitionNumber)
            {
                Target = (int)Index;
                Plan->PartitionNumber = Ordinal;
            }
        }
        else if (Target < 0 ||
                 Entry->StartingLba >
                     GptEntryAt(Entries, &Header, (uint32_t)Target)->StartingLba)
        {
            Target = (int)Index;
            Plan->PartitionNumber = Ordinal;
        }
    }

    if (Target < 0)
        return EXPAND_BAD_PARAMETER;

    Entry = GptEntryAt(Entries, &Header, (uint32_t)Target);
    TargetEnd = Entry->EndingLba;

    for (Index = 0; Index < Header.EntryCount; Index++)
    {
        GPT_ENTRY* Other = GptEntryAt(Entries, &Header, Index);

        if (Index == (uint32_t)Target || !GptEntryUsed(Other))
            continue;
        if (Other->EndingLba > TargetEnd)
            return EXPAND_NOT_LAST;
    }

    LastUsable = GptLastUsable(Device, &Header);
    if (LastUsable <= Entry->StartingLba)
        return EXPAND_BAD_PARAMETER;

    EndLba = LastUsable;
    if (PadSectors != 0)
    {
        if (EndLba <= PadSectors)
            return EXPAND_BAD_PARAMETER;
        EndLba -= PadSectors;
    }
    if (EndLba < Entry->EndingLba)
        EndLba = Entry->EndingLba;
    if (EndLba <= Entry->StartingLba)
        return EXPAND_BAD_PARAMETER;

    Plan->TableStyle = EXPAND_TABLE_GPT;
    Plan->PartitionSlot = (uint32_t)Target;
    Plan->PartitionType = 0;
    Plan->PartitionStart = Entry->StartingLba * Device->SectorSize;
    Plan->OldPartitionBytes =
        (Entry->EndingLba - Entry->StartingLba + 1) * Device->SectorSize;
    Plan->NewPartitionBytes =
        (EndLba - Entry->StartingLba + 1) * Device->SectorSize;
    Plan->PartitionGain = Plan->NewPartitionBytes - Plan->OldPartitionBytes;
    Plan->RewritePartitionTable = EndLba != Entry->EndingLba;
    *PartitionSectors = EndLba - Entry->StartingLba + 1;
    return EXPAND_OK;
}

/*
 * Rewrites both copies.  Order matters: the backup is written first, so that
 * an interruption leaves the primary still describing the smaller partition
 * rather than leaving the two copies disagreeing about a partition that the
 * volume has already been told it owns.
 */
static int
GptApplyPlan(EXPAND_DEVICE* Device, const EXPAND_PLAN* Plan)
{
    uint8_t Entries[GPT_MAX_ENTRY_BYTES];
    uint8_t Sector[MAX_SECTOR_SIZE];
    GPT_HEADER Primary;
    GPT_HEADER Backup;
    GPT_ENTRY* Entry;
    uint64_t DiskSectors = Device->DiskSize / Device->SectorSize;
    uint64_t LastUsable;
    uint64_t EntrySectors;
    uint64_t BackupArrayLba;
    uint32_t Bytes;
    uint32_t Crc;
    int Status;

    Status = GptReadHeader(Device, 1, &Primary);
    if (Status != EXPAND_OK)
    {
        if (DiskSectors == 0)
            return EXPAND_CORRUPT;
        Status = GptReadHeader(Device, DiskSectors - 1, &Primary);
        if (Status != EXPAND_OK)
            return Status;
    }

    Status = GptReadEntries(Device, &Primary, Entries);
    if (Status != EXPAND_OK)
        return Status;

    Bytes = Primary.EntryCount * Primary.EntrySize;
    EntrySectors = (Bytes + Device->SectorSize - 1) / Device->SectorSize;
    LastUsable = GptLastUsable(Device, &Primary);
    if (LastUsable == 0 || DiskSectors < EntrySectors + 2)
        return EXPAND_CORRUPT;
    BackupArrayLba = DiskSectors - 1 - EntrySectors;

    Entry = GptEntryAt(Entries, &Primary, Plan->PartitionSlot);
    Entry->EndingLba =
        Entry->StartingLba + Plan->NewPartitionBytes / Device->SectorSize - 1;
    if (Entry->EndingLba > LastUsable)
        return EXPAND_NO_ROOM;

    Crc = Crc32(Entries, Bytes);

    /* Both copies describe this disk, so both get the recomputed geometry. */
    Primary.EntryArrayCrc32 = Crc;
    Primary.LastUsableLba = LastUsable;
    Primary.MyLba = 1;
    Primary.AlternateLba = DiskSectors - 1;
    Primary.EntryArrayLba = 2;
    Primary.HeaderCrc32 = 0;
    Primary.HeaderCrc32 = GptHeaderCrc(&Primary);

    Backup = Primary;
    Backup.MyLba = DiskSectors - 1;
    Backup.AlternateLba = 1;
    Backup.EntryArrayLba = BackupArrayLba;
    Backup.HeaderCrc32 = 0;
    Backup.HeaderCrc32 = GptHeaderCrc(&Backup);

    /* Backup array and header first. */
    if (!Device->Write(Device->Context, BackupArrayLba * Device->SectorSize,
                       Bytes, Entries))
    {
        return EXPAND_IO_ERROR;
    }
    memset(Sector, 0, Device->SectorSize);
    memcpy(Sector, &Backup, sizeof(Backup));
    if (!Device->Write(Device->Context, (DiskSectors - 1) * Device->SectorSize,
                       Device->SectorSize, Sector))
    {
        return EXPAND_IO_ERROR;
    }

    /* Then the primary, which is the copy firmware reads first. */
    if (!Device->Write(Device->Context, Primary.EntryArrayLba * Device->SectorSize,
                       Bytes, Entries))
    {
        return EXPAND_IO_ERROR;
    }

    /* The protective MBR entry spans the disk after LBA 0, capped at 32 bits (UEFI). */
    if (ReadMbr(Device, Sector) == EXPAND_OK)
    {
        uint32_t Count = DiskSectors - 1 > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)(DiskSectors - 1);
        uint32_t Index;

        for (Index = 0; Index < 4; Index++)
        {
            MBR_ENTRY Protective;

            memcpy(&Protective, Sector + 446 + Index * sizeof(MBR_ENTRY), sizeof(Protective));
            if (Protective.Type != 0xEE || Protective.StartLba != 1 || Protective.SectorCount == Count)
                continue;
            Protective.SectorCount = Count;
            memcpy(Sector + 446 + Index * sizeof(MBR_ENTRY), &Protective, sizeof(Protective));
            if (!Device->Write(Device->Context, 0, Device->SectorSize, Sector))
                return EXPAND_IO_ERROR;
            break;
        }
    }
    memset(Sector, 0, Device->SectorSize);
    memcpy(Sector, &Primary, sizeof(Primary));
    if (!Device->Write(Device->Context, 1 * Device->SectorSize,
                       Device->SectorSize, Sector))
    {
        return EXPAND_IO_ERROR;
    }

    Report(Device,
           "GPT partition %lu now ends at LBA %llu (both copies rewritten)\n",
           (unsigned long)Plan->PartitionNumber,
           (unsigned long long)Entry->EndingLba);
    return EXPAND_OK;
}

/*
 * A protective MBR entry is only one of the ways a GPT announces itself, and
 * it is the one most easily lost: writing a plain MBR image over the front of
 * a disk replaces LBA 0 and LBA 1 but leaves the backup header at the far end
 * untouched, because the image is far shorter than the disk.  What remains is
 * a disk whose partition table says MBR and whose trailing metadata still
 * says GPT.  Report every sector that still carries a GPT header signature.
 */
static int
ProbeStaleGpt(EXPAND_DEVICE* Device, uint64_t Lbas[EXPAND_STALE_GPT_HEADERS], uint32_t* Count)
{
    uint8_t Sector[MAX_SECTOR_SIZE];
    uint64_t Candidates[EXPAND_STALE_GPT_HEADERS];
    uint32_t Index;
    uint32_t Low;
    uint32_t High;

    *Count = 0;

    if (Device->SectorSize == 0 || Device->DiskSize < 2 * Device->SectorSize)
        return EXPAND_OK;

    Candidates[0] = 1;
    Candidates[1] = Device->DiskSize / Device->SectorSize - 1;

    for (Index = 0; Index < EXPAND_STALE_GPT_HEADERS; Index++)
    {
        if (Index != 0 && Candidates[Index] == Candidates[0])
            break;

        if (!Device->Read(Device->Context, Candidates[Index] * Device->SectorSize,
                          Device->SectorSize, Sector))
        {
            return EXPAND_IO_ERROR;
        }
        Low = *(uint32_t*)Sector;
        High = *(uint32_t*)(Sector + 4);
        if (Low == GPT_SIGNATURE_LOW && High == GPT_SIGNATURE_HIGH)
            Lbas[(*Count)++] = Candidates[Index];
    }

    return EXPAND_OK;
}

int
ExpandBuildPlan(EXPAND_DEVICE* Device,
                uint32_t PartitionNumber,
                uint64_t PadBytes,
                uint64_t MinimumGain,
                EXPAND_PLAN* Plan)
{
    uint8_t Sector[MAX_SECTOR_SIZE];
    MBR_ENTRY* Table;
    uint64_t DiskSectors;
    uint64_t PadSectors;
    uint64_t EndSector;
    uint64_t TargetEnd;
    uint64_t NewSectors;
    uint64_t FinalSectors;
    uint32_t SectorSize = Device->SectorSize;
    uint64_t StaleLba[EXPAND_STALE_GPT_HEADERS];
    uint32_t StaleCount = 0;
    uint32_t Index;
    uint32_t Slot;
    uint32_t Ordinal = 0;
    int Target = -1;
    int Protective = 0;
    int Status;

    if (SectorSize < 512 || SectorSize > MAX_SECTOR_SIZE || !IsPowerOfTwo(SectorSize))
        return EXPAND_BAD_PARAMETER;

    memset(Plan, 0, sizeof(*Plan));

    Status = ReadMbr(Device, Sector);
    if (Status != EXPAND_OK)
        return Status;

    Table = (MBR_ENTRY*)(Sector + MBR_TABLE_OFFSET);

    /*
     * A protective MBR means the real table is the GPT, so grow that instead.
     * Anything else in the MBR alongside GPT metadata is a disk describing
     * itself two contradictory ways, which is handled below.
     */
    for (Slot = 0; Slot < MBR_ENTRY_COUNT; Slot++)
    {
        if (Table[Slot].Type == MBR_TYPE_GPT)
            Protective = 1;
    }

    Status = ProbeStaleGpt(Device, StaleLba, &StaleCount);
    if (Status != EXPAND_OK)
        return Status;

    if (Protective)
    {
        uint64_t GptSectors = 0;

        if (StaleCount == 0)
            return EXPAND_CORRUPT;
        Status = GptBuildPlan(Device, PartitionNumber,
                              (PadBytes + SectorSize - 1) / SectorSize,
                              Plan, &GptSectors);
        if (Status != EXPAND_OK)
            return Status;
        return ExpandFinishPlan(Device, Plan, MinimumGain);
    }

    /*
     * No protective entry, yet a GPT header survives somewhere.  Behind a
     * legacy MBR such a header describes nothing (UEFI 2.10 section 5.2.3),
     * but readers that ignore that rule take it for the disk's table.  Erase
     * every leftover header outside the partitions; one inside a partition
     * cannot be told apart from its data, so refuse instead.
     */
    for (Index = 0; Index < StaleCount; Index++)
    {
        for (Slot = 0; Slot < MBR_ENTRY_COUNT; Slot++)
        {
            if (Table[Slot].Type == MBR_TYPE_EMPTY || Table[Slot].SectorCount == 0)
                continue;

            if (StaleLba[Index] >= Table[Slot].StartLba &&
                StaleLba[Index] < (uint64_t)Table[Slot].StartLba + Table[Slot].SectorCount)
            {
                return EXPAND_STALE_GPT;
            }
        }

        Plan->StaleGptLba[Plan->StaleGptCount++] = StaleLba[Index];
    }

    Plan->TableStyle = EXPAND_TABLE_MBR;

    for (Slot = 0; Slot < MBR_ENTRY_COUNT; Slot++)
    {
        if (Table[Slot].Type == MBR_TYPE_EMPTY || Table[Slot].SectorCount == 0)
            continue;

        Ordinal++;

        if (PartitionNumber != 0)
        {
            if (Ordinal == PartitionNumber)
            {
                Target = (int)Slot;
                Plan->PartitionNumber = Ordinal;
            }
        }
        else if (Target < 0 || Table[Slot].StartLba > Table[Target].StartLba)
        {
            Target = (int)Slot;
            Plan->PartitionNumber = Ordinal;
        }
    }

    if (Target < 0)
        return EXPAND_BAD_PARAMETER;

    if (Table[Target].Type == MBR_TYPE_EXTENDED ||
        Table[Target].Type == MBR_TYPE_EXTENDED_LBA)
    {
        return EXPAND_BAD_PARAMETER;
    }

    TargetEnd = (uint64_t)Table[Target].StartLba + Table[Target].SectorCount;

    for (Slot = 0; Slot < MBR_ENTRY_COUNT; Slot++)
    {
        if ((int)Slot == Target ||
            Table[Slot].Type == MBR_TYPE_EMPTY ||
            Table[Slot].SectorCount == 0)
        {
            continue;
        }

        if ((uint64_t)Table[Slot].StartLba + Table[Slot].SectorCount > TargetEnd)
            return EXPAND_NOT_LAST;
    }

    DiskSectors = Device->DiskSize / SectorSize;
    PadSectors = (PadBytes + SectorSize - 1) / SectorSize;

    if (DiskSectors <= PadSectors)
        return EXPAND_BAD_PARAMETER;

    EndSector = DiskSectors - PadSectors;

    /*
     * Keep the trailing GPT area out of the partition even on a disk that
     * carries no GPT today.  Ending exactly at the last sector puts the NTFS
     * backup boot sector on top of where a backup GPT header belongs, so the
     * two would overwrite each other depending on which was written last, and
     * a disk left that way cannot be diagnosed from either table.
     */
    if (EndSector > GPT_RESERVED_SECTORS)
        EndSector -= GPT_RESERVED_SECTORS;

    if (EndSector > 0xFFFFFFFFULL)
        EndSector = 0xFFFFFFFFULL;
    if (EndSector <= Table[Target].StartLba)
        return EXPAND_BAD_PARAMETER;

    NewSectors = EndSector - Table[Target].StartLba;
    FinalSectors = NewSectors > Table[Target].SectorCount
                       ? NewSectors
                       : Table[Target].SectorCount;

    Plan->PartitionSlot = (uint32_t)Target;
    Plan->PartitionType = Table[Target].Type;
    Plan->PartitionStart = (uint64_t)Table[Target].StartLba * SectorSize;
    Plan->OldPartitionBytes = (uint64_t)Table[Target].SectorCount * SectorSize;
    Plan->NewPartitionBytes = FinalSectors * SectorSize;
    Plan->PartitionGain = Plan->NewPartitionBytes - Plan->OldPartitionBytes;
    Plan->RewritePartitionTable = FinalSectors != Table[Target].SectorCount;

    return ExpandFinishPlan(Device, Plan, MinimumGain);
}

/*
 * The volume half of the plan, shared by both table styles: it needs only the
 * partition's byte range, which each planner has already settled.
 */
static int
ExpandFinishPlan(EXPAND_DEVICE* Device, EXPAND_PLAN* Plan, uint64_t MinimumGain)
{
    uint8_t Boot[MAX_SECTOR_SIZE];
    NTFS_BOOT_SECTOR* BootSector;
    uint64_t VolumeSectors;
    uint32_t SectorSize = Device->SectorSize;

    if (!Device->Read(Device->Context, Plan->PartitionStart, SectorSize, Boot))
        return EXPAND_IO_ERROR;

    BootSector = (NTFS_BOOT_SECTOR*)Boot;

    if (memcmp(BootSector->OemId, "NTFS    ", 8) != 0)
        return EXPAND_NOT_NTFS;

    if (!IsPowerOfTwo(BootSector->BytesPerSector) ||
        BootSector->BytesPerSector < 512 ||
        BootSector->BytesPerSector > MAX_SECTOR_SIZE ||
        !IsPowerOfTwo(BootSector->SectorsPerCluster) ||
        BootSector->SectorsPerCluster > 128 ||
        BootSector->SectorsInVolume == 0)
    {
        return EXPAND_CORRUPT;
    }

    Plan->BytesPerSector = BootSector->BytesPerSector;
    Plan->ClusterSize = (uint32_t)BootSector->BytesPerSector * BootSector->SectorsPerCluster;
    Plan->OldVolumeSectors = BootSector->SectorsInVolume;
    Plan->OldClusters = BootSector->SectorsInVolume / BootSector->SectorsPerCluster;

    VolumeSectors = Plan->NewPartitionBytes / BootSector->BytesPerSector;
    if (VolumeSectors < 2)
        return EXPAND_CORRUPT;

    Plan->NewVolumeSectors = VolumeSectors - 1;
    if (Plan->NewVolumeSectors < Plan->OldVolumeSectors)
        Plan->NewVolumeSectors = Plan->OldVolumeSectors;

    Plan->NewClusters = Plan->NewVolumeSectors / BootSector->SectorsPerCluster;
    Plan->VolumeGain = (Plan->NewClusters - Plan->OldClusters) * Plan->ClusterSize;
    Plan->RewriteVolume = Plan->NewClusters > Plan->OldClusters;

    if (!Plan->RewritePartitionTable && !Plan->RewriteVolume)
        return EXPAND_NOTHING_TO_DO;

    if (Plan->PartitionGain < MinimumGain && Plan->VolumeGain < MinimumGain)
        return EXPAND_NOTHING_TO_DO;

    return EXPAND_OK;
}
#endif

static int
FindLowFreeRun(NTFS_CONTEXT* Context,
               const NTFS_RUN* Runs,
               uint32_t RunCount,
               uint64_t Count,
               uint64_t* Lcn)
{
    uint8_t* Chunk = Context->Work->Chunk;
    uint64_t Bytes = (Context->OldClusters + 7) / 8;
    uint64_t Position;
    uint64_t Start = 0;
    uint64_t Length = 0;
    int Status;

    for (Position = 0; Position < Bytes; )
    {
        uint64_t Remaining = Bytes - Position;
        uint32_t ChunkLength = (uint32_t)(Remaining < BITMAP_CHUNK ? Remaining : BITMAP_CHUNK);
        uint32_t Byte;

        Status = RunsTransfer(Context, Runs, RunCount, Position, ChunkLength, Chunk, 0);
        if (Status != EXPAND_OK)
            return Status;

        for (Byte = 0; Byte < ChunkLength; Byte++)
        {
            uint32_t Bit;

            for (Bit = 0; Bit < 8; Bit++)
            {
                uint64_t Cluster = (Position + Byte) * 8 + Bit;

                if (Cluster >= Context->OldClusters)
                    return EXPAND_NO_ROOM;
                if (Chunk[Byte] & (1u << Bit))
                {
                    Length = 0;
                    continue;
                }
                if (Length == 0)
                    Start = Cluster;
                if (++Length == Count)
                {
                    *Lcn = Start;
                    return EXPAND_OK;
                }
            }
        }
        Position += ChunkLength;
    }

    return EXPAND_NO_ROOM;
}

static int
GrowBitmap(NTFS_CONTEXT* Context, uint32_t* ExtraClusters)
{
    uint8_t* Record = Context->Work->Record;
    uint8_t* Chunk = Context->Work->Chunk;
    NTFS_RUN* Runs = Context->Work->Runs;
    NTFS_ATTRIBUTE* Attribute;
    uint32_t RunCount = 0;
    uint32_t ClusterSize = Context->ClusterSize;
    uint64_t OldBitmapClusters;
    uint64_t NewBitmapDataSize;
    uint64_t NewBitmapClusters;
    uint64_t Extra;
    uint64_t NewLcn = Context->OldClusters;
    uint64_t FirstByte;
    uint64_t EndByte;
    uint64_t Position;
    uint8_t Preserved = 0;
    int Status;

    Status = ReadRecord(Context, NTFS_RECORD_BITMAP, Record);
    if (Status != EXPAND_OK)
        return Status;

    Attribute = FindAttribute(Record, Context->RecordSize, ATTR_TYPE_DATA, NULL, 0);
    if (!Attribute || !Attribute->IsNonResident)
        return EXPAND_CORRUPT;

    if (Attribute->FirstVcn != 0 ||
        (Attribute->Flags & (ATTR_COMPRESSION_MASK | ATTR_ENCRYPTED | ATTR_SPARSE)) != 0)
    {
        return EXPAND_CORRUPT;
    }

    if (!DecodeRuns((uint8_t*)Attribute + Attribute->DataRunsOffset,
                    (uint8_t*)Attribute + Attribute->Length,
                    Runs,
                    MAX_RUNS,
                    &RunCount) ||
        RunCount == 0)
    {
        return EXPAND_CORRUPT;
    }

    OldBitmapClusters = Attribute->AllocatedSize / ClusterSize;
    if (OldBitmapClusters == 0 || Attribute->LastVcn + 1 != OldBitmapClusters)
        return EXPAND_CORRUPT;

    NewBitmapDataSize = ALIGN_UP8((Context->NewClusters + 7) / 8);
    NewBitmapClusters = (NewBitmapDataSize + ClusterSize - 1) / ClusterSize;
    if (NewBitmapClusters < OldBitmapClusters)
        NewBitmapClusters = OldBitmapClusters;
    Extra = NewBitmapClusters - OldBitmapClusters;

    if (Extra != 0)
    {
        uint64_t LowLcn;

        if (FindLowFreeRun(Context, Runs, RunCount, Extra, &LowLcn) == EXPAND_OK)
            NewLcn = LowLcn;
        if (NewLcn + Extra > Context->NewClusters)
            return EXPAND_NO_ROOM;

        if (!Runs[RunCount - 1].Sparse &&
            Runs[RunCount - 1].Lcn + Runs[RunCount - 1].Length == NewLcn)
        {
            Runs[RunCount - 1].Length += Extra;
        }
        else
        {
            if (RunCount >= MAX_RUNS)
                return EXPAND_NO_ROOM;
            Runs[RunCount].Lcn = NewLcn;
            Runs[RunCount].Length = Extra;
            Runs[RunCount].Sparse = 0;
            RunCount++;
        }
    }

    FirstByte = Context->OldClusters / 8;
    EndByte = NewBitmapClusters * ClusterSize;

    if ((Context->OldClusters & 7) != 0)
    {
        Status = RunsTransfer(Context, Runs, RunCount, FirstByte, 1, &Preserved, 0);
        if (Status != EXPAND_OK)
            return Status;
        Preserved &= (uint8_t)((1u << (Context->OldClusters & 7)) - 1);
    }

    for (Position = FirstByte; Position < EndByte; )
    {
        uint64_t Remaining = EndByte - Position;
        uint32_t Length = (uint32_t)(Remaining < BITMAP_CHUNK ? Remaining : BITMAP_CHUNK);
        uint32_t Byte;

        for (Byte = 0; Byte < Length; Byte++)
        {
            uint64_t Base = (Position + Byte) * 8;
            uint8_t Value = 0;
            uint32_t Bit;

            for (Bit = 0; Bit < 8; Bit++)
            {
                uint64_t Cluster = Base + Bit;

                if (Cluster < Context->OldClusters)
                    continue;
                if (Cluster >= Context->NewClusters ||
                    (Extra != 0 && Cluster >= NewLcn && Cluster < NewLcn + Extra))
                {
                    Value |= (uint8_t)(1u << Bit);
                }
            }

            if (Position + Byte == FirstByte)
                Value |= Preserved;

            Chunk[Byte] = Value;
        }

        Status = RunsTransfer(Context, Runs, RunCount, Position, Length, Chunk, 1);
        if (Status != EXPAND_OK)
            return Status;

        Position += Length;
    }

    for (Position = NewLcn; Extra != 0 && Position < NewLcn + Extra && Position < Context->OldClusters; )
    {
        uint8_t Value;

        Status = RunsTransfer(Context, Runs, RunCount, Position / 8, 1, &Value, 0);
        if (Status != EXPAND_OK)
            return Status;
        do
        {
            Value |= (uint8_t)(1u << (Position & 7));
            Position++;
        } while ((Position & 7) != 0 && Position < NewLcn + Extra && Position < Context->OldClusters);
        Status = RunsTransfer(Context, Runs, RunCount, (Position - 1) / 8, 1, &Value, 1);
        if (Status != EXPAND_OK)
            return Status;
    }

    Status = ReplaceRuns(Context,
                         Record,
                         Attribute,
                         Runs,
                         RunCount,
                         NewBitmapClusters - 1,
                         NewBitmapClusters * ClusterSize,
                         NewBitmapDataSize,
                         NewBitmapDataSize);
    if (Status != EXPAND_OK)
        return Status;

    Status = WriteRecord(Context, NTFS_RECORD_BITMAP, Record);
    if (Status != EXPAND_OK)
        return Status;

    *ExtraClusters = (uint32_t)Extra;
    return EXPAND_OK;
}

static int
GrowBadClusters(NTFS_CONTEXT* Context)
{
    static const uint16_t BadName[4] = { '$', 'B', 'a', 'd' };
    uint8_t* Record = Context->Work->Record;
    NTFS_RUN* Runs = Context->Work->Runs;
    NTFS_ATTRIBUTE* Attribute;
    uint32_t RunCount = 0;
    uint64_t Mapped = 0;
    uint64_t Missing;
    uint64_t Initialized;
    uint32_t Index;
    int Status;

    Status = ReadRecord(Context, NTFS_RECORD_BADCLUS, Record);
    if (Status != EXPAND_OK)
        return Status;

    Attribute = FindAttribute(Record, Context->RecordSize, ATTR_TYPE_DATA, BadName, 4);
    if (!Attribute || !Attribute->IsNonResident)
        return EXPAND_CORRUPT;

    if (!DecodeRuns((uint8_t*)Attribute + Attribute->DataRunsOffset,
                    (uint8_t*)Attribute + Attribute->Length,
                    Runs,
                    MAX_RUNS,
                    &RunCount) ||
        RunCount == 0)
    {
        return EXPAND_CORRUPT;
    }

    for (Index = 0; Index < RunCount; Index++)
        Mapped += Runs[Index].Length;

    if (Mapped >= Context->NewClusters)
        return EXPAND_OK;

    Missing = Context->NewClusters - Mapped;
    Initialized = Attribute->InitializedSize;

    if (Runs[RunCount - 1].Sparse)
    {
        Runs[RunCount - 1].Length += Missing;
    }
    else
    {
        if (RunCount >= MAX_RUNS)
            return EXPAND_NO_ROOM;
        Runs[RunCount].Lcn = 0;
        Runs[RunCount].Length = Missing;
        Runs[RunCount].Sparse = 1;
        RunCount++;
    }

    Status = ReplaceRuns(Context,
                         Record,
                         Attribute,
                         Runs,
                         RunCount,
                         Context->NewClusters - 1,
                         Context->NewClusters * Context->ClusterSize,
                         Context->NewClusters * Context->ClusterSize,
                         Initialized);
    if (Status != EXPAND_OK)
        return Status;

    return WriteRecord(Context, NTFS_RECORD_BADCLUS, Record);
}

static int
LocateRecords(NTFS_CONTEXT* Context, const NTFS_BOOT_SECTOR* BootSector)
{
    if (BootSector->ClustersPerFileRecord >= 0)
    {
        Context->RecordSize = (uint32_t)BootSector->ClustersPerFileRecord * Context->ClusterSize;
    }
    else
    {
        int Shift = -BootSector->ClustersPerFileRecord;

        if (Shift >= 31)
            return EXPAND_CORRUPT;
        Context->RecordSize = 1u << Shift;
    }

    if (Context->RecordSize < Context->BytesPerSector ||
        Context->RecordSize > MAX_RECORD_SIZE ||
        (Context->RecordSize % Context->BytesPerSector) != 0)
    {
        return EXPAND_CORRUPT;
    }

    Context->MftLcn = BootSector->MftLcn;
    Context->MftMirrLcn = BootSector->MftMirrLcn;
    /* $MFTMirr holds one cluster of records, and never fewer than four. */
    Context->MirrorRecords = Context->ClusterSize > 4 * Context->RecordSize
        ? Context->ClusterSize / Context->RecordSize
        : 4;
    return EXPAND_OK;
}

static int
WriteBootSectors(NTFS_CONTEXT* Context, uint64_t NewVolumeSectors)
{
    EXPAND_DEVICE* Device = Context->Device;
    uint8_t* Boot = Context->Work->Boot;

    ((NTFS_BOOT_SECTOR*)Boot)->SectorsInVolume = NewVolumeSectors;

    if (!Device->Write(Device->Context,
                       Context->PartitionStart + NewVolumeSectors * Context->BytesPerSector,
                       Context->BytesPerSector,
                       Boot))
    {
        return EXPAND_IO_ERROR;
    }

    if (!Device->Write(Device->Context, Context->PartitionStart, Context->BytesPerSector, Boot))
        return EXPAND_IO_ERROR;

    return EXPAND_OK;
}

int
ExpandGrowVolume(EXPAND_DEVICE* Device,
                 uint64_t VolumeStart,
                 uint64_t NewVolumeSectors,
                 void* Workspace)
{
    NTFS_CONTEXT Context;
    NTFS_BOOT_SECTOR* BootSector;
    uint32_t Extra = 0;
    int Status;

    if (!Workspace || Device->SectorSize < 512 || Device->SectorSize > MAX_SECTOR_SIZE)
        return EXPAND_BAD_PARAMETER;

    memset(&Context, 0, sizeof(Context));
    Context.Device = Device;
    Context.Work = (NTFS_WORKSPACE*)Workspace;
    Context.PartitionStart = VolumeStart;

    if (!Device->Read(Device->Context, VolumeStart, Device->SectorSize, Context.Work->Boot))
        return EXPAND_IO_ERROR;

    BootSector = (NTFS_BOOT_SECTOR*)Context.Work->Boot;

    if (memcmp(BootSector->OemId, "NTFS    ", 8) != 0)
        return EXPAND_NOT_NTFS;

    if (BootSector->BytesPerSector != Device->SectorSize ||
        !IsPowerOfTwo(BootSector->SectorsPerCluster) ||
        BootSector->SectorsPerCluster > 128 ||
        BootSector->SectorsInVolume == 0)
    {
        return EXPAND_CORRUPT;
    }

    Context.BytesPerSector = BootSector->BytesPerSector;
    Context.ClusterSize = (uint32_t)BootSector->BytesPerSector * BootSector->SectorsPerCluster;
    Context.OldClusters = BootSector->SectorsInVolume / BootSector->SectorsPerCluster;
    Context.NewClusters = NewVolumeSectors / BootSector->SectorsPerCluster;

    if (Context.NewClusters < Context.OldClusters)
        return EXPAND_BAD_PARAMETER;
    if (Context.NewClusters == Context.OldClusters)
        return EXPAND_NOTHING_TO_DO;
    /* The backup boot sector goes in the sector after the volume. */
    if (Device->DiskSize != 0 &&
        (NewVolumeSectors + 1 > (Device->DiskSize - VolumeStart) / Context.BytesPerSector ||
         VolumeStart > Device->DiskSize))
    {
        return EXPAND_BAD_PARAMETER;
    }

    Status = LocateRecords(&Context, BootSector);
    if (Status != EXPAND_OK)
        return Status;

    Status = GrowBitmap(&Context, &Extra);
    if (Status != EXPAND_OK)
        return Status;

    Status = GrowBadClusters(&Context);
    if (Status != EXPAND_OK)
        return Status;

    return WriteBootSectors(&Context, NewVolumeSectors);
}

#ifndef EXPAND_VOLUME_ONLY
/* Offline only: a mounted volume must not see these files move. */
static int
UpdateBitmapRange(NTFS_CONTEXT* Context,
                  const NTFS_RUN* BitmapRuns,
                  uint32_t BitmapRunCount,
                  uint64_t Lcn,
                  uint64_t Count,
                  int Allocate)
{
    uint8_t* Chunk = Context->Work->Chunk;

    while (Count != 0)
    {
        uint64_t FirstByte = Lcn / 8;
        uint64_t LastByte = (Lcn + Count - 1) / 8;
        uint32_t Length = (uint32_t)(LastByte - FirstByte + 1 < BITMAP_CHUNK
                                         ? LastByte - FirstByte + 1
                                         : BITMAP_CHUNK);
        uint64_t Covered = (FirstByte + Length) * 8 - Lcn;
        uint64_t Cluster;
        int Status;

        if (Covered > Count)
            Covered = Count;
        Status = RunsTransfer(Context, BitmapRuns, BitmapRunCount, FirstByte, Length, Chunk, 0);
        if (Status != EXPAND_OK)
            return Status;
        for (Cluster = Lcn; Cluster < Lcn + Covered; Cluster++)
        {
            uint8_t Mask = (uint8_t)(1u << (Cluster & 7));
            uint8_t* Byte = &Chunk[Cluster / 8 - FirstByte];

            *Byte = Allocate ? (uint8_t)(*Byte | Mask) : (uint8_t)(*Byte & ~Mask);
        }
        Status = RunsTransfer(Context, BitmapRuns, BitmapRunCount, FirstByte, Length, Chunk, 1);
        if (Status != EXPAND_OK)
            return Status;
        Lcn += Covered;
        Count -= Covered;
    }
    return EXPAND_OK;
}

static int
ReadBitmapRuns(NTFS_CONTEXT* Context, uint8_t* Record, NTFS_RUN* Runs, uint32_t* RunCount)
{
    NTFS_ATTRIBUTE* Attribute;
    int Status = ReadRecord(Context, NTFS_RECORD_BITMAP, Record);

    if (Status != EXPAND_OK)
        return Status;
    Attribute = FindAttribute(Record, Context->RecordSize, ATTR_TYPE_DATA, NULL, 0);
    if (!Attribute || !Attribute->IsNonResident || Attribute->FirstVcn != 0 ||
        !DecodeRuns((uint8_t*)Attribute + Attribute->DataRunsOffset,
                    (uint8_t*)Attribute + Attribute->Length,
                    Runs,
                    MAX_RUNS,
                    RunCount) ||
        *RunCount == 0)
    {
        return EXPAND_CORRUPT;
    }
    return EXPAND_OK;
}

/* The copy is in use before the record switches to it; the old clusters go last. */
static int
RelocateSystemFile(NTFS_CONTEXT* Context, uint32_t RecordNumber)
{
    NTFS_RUN FileRuns[MAX_RUNS];
    NTFS_RUN* BitmapRuns = Context->Work->Runs;
    uint8_t* Record = Context->Work->Staged;
    uint8_t* Chunk = Context->Work->Chunk;
    NTFS_ATTRIBUTE* Attribute;
    NTFS_RUN NewRun;
    uint32_t FileRunCount = 0;
    uint32_t BitmapRunCount = 0;
    uint64_t Clusters = 0;
    uint64_t NewLcn;
    uint64_t Offset;
    uint64_t Bytes;
    uint32_t Index;
    int Beyond = 0;
    int Status;

    Status = ReadRecord(Context, RecordNumber, Record);
    if (Status != EXPAND_OK)
        return Status;
    Attribute = FindAttribute(Record, Context->RecordSize, ATTR_TYPE_DATA, NULL, 0);
    if (!Attribute || !Attribute->IsNonResident || Attribute->FirstVcn != 0 ||
        (Attribute->Flags & (ATTR_COMPRESSION_MASK | ATTR_ENCRYPTED | ATTR_SPARSE)) != 0 ||
        !DecodeRuns((uint8_t*)Attribute + Attribute->DataRunsOffset,
                    (uint8_t*)Attribute + Attribute->Length,
                    FileRuns,
                    MAX_RUNS,
                    &FileRunCount) ||
        FileRunCount == 0)
    {
        return EXPAND_CORRUPT;
    }
    for (Index = 0; Index < FileRunCount; Index++)
    {
        if (FileRuns[Index].Sparse)
            return EXPAND_CORRUPT;
        if (FileRuns[Index].Lcn + FileRuns[Index].Length > Context->NewClusters)
            Beyond = 1;
        Clusters += FileRuns[Index].Length;
    }
    if (!Beyond)
        return EXPAND_OK;
    if (Clusters != Attribute->AllocatedSize / Context->ClusterSize)
        return EXPAND_CORRUPT;

    Status = ReadBitmapRuns(Context, Context->Work->Record, BitmapRuns, &BitmapRunCount);
    if (Status != EXPAND_OK)
        return Status;
    Status = FindLowFreeRun(Context, BitmapRuns, BitmapRunCount, Clusters, &NewLcn);
    if (Status != EXPAND_OK)
        return Status;
    if (NewLcn + Clusters > Context->NewClusters)
        return EXPAND_NO_ROOM;

    Bytes = Clusters * Context->ClusterSize;
    NewRun.Lcn = NewLcn;
    NewRun.Length = Clusters;
    NewRun.Sparse = 0;
    for (Offset = 0; Offset < Bytes; Offset += BITMAP_CHUNK)
    {
        uint32_t Length = (uint32_t)(Bytes - Offset < BITMAP_CHUNK ? Bytes - Offset : BITMAP_CHUNK);

        Status = RunsTransfer(Context, FileRuns, FileRunCount, Offset, Length, Chunk, 0);
        if (Status == EXPAND_OK)
            Status = RunsTransfer(Context, &NewRun, 1, Offset, Length, Chunk, 1);
        if (Status != EXPAND_OK)
            return Status;
    }
    Status = UpdateBitmapRange(Context, BitmapRuns, BitmapRunCount, NewLcn, Clusters, 1);
    if (Status != EXPAND_OK)
        return Status;

    Status = ReadRecord(Context, RecordNumber, Record);
    if (Status != EXPAND_OK)
        return Status;
    Attribute = FindAttribute(Record, Context->RecordSize, ATTR_TYPE_DATA, NULL, 0);
    if (!Attribute)
        return EXPAND_CORRUPT;
    Status = ReplaceRuns(Context, Record, Attribute, &NewRun, 1, Attribute->LastVcn,
                         Attribute->AllocatedSize, Attribute->DataSize, Attribute->InitializedSize);
    if (Status != EXPAND_OK)
        return Status;
    if (RecordNumber == NTFS_RECORD_MFTMIRR)
    {
        NTFS_BOOT_SECTOR* Boot = (NTFS_BOOT_SECTOR*)Context->Work->Boot;

        Context->MftMirrLcn = NewLcn;
        Boot->MftMirrLcn = NewLcn;
        if (!Context->Device->Write(Context->Device->Context,
                                    Context->PartitionStart + Boot->SectorsInVolume * Context->BytesPerSector,
                                    Context->BytesPerSector,
                                    Context->Work->Boot) ||
            !Context->Device->Write(Context->Device->Context,
                                    Context->PartitionStart,
                                    Context->BytesPerSector,
                                    Context->Work->Boot))
        {
            return EXPAND_IO_ERROR;
        }
    }
    Status = WriteRecord(Context, RecordNumber, Record);
    if (Status != EXPAND_OK)
        return Status;

    for (Index = 0; Index < FileRunCount; Index++)
    {
        Status = UpdateBitmapRange(Context, BitmapRuns, BitmapRunCount,
                                   FileRuns[Index].Lcn, FileRuns[Index].Length, 0);
        if (Status != EXPAND_OK)
            return Status;
    }
    Report(Context->Device, "moved record %lu to cluster %llu (%llu clusters)\n",
           (unsigned long)RecordNumber, (unsigned long long)NewLcn, (unsigned long long)Clusters);
    return EXPAND_OK;
}

/* The shrink may drop only clusters $Bitmap shows free. */
static int
CheckTailFree(NTFS_CONTEXT* Context)
{
    NTFS_RUN* BitmapRuns = Context->Work->Runs;
    uint8_t* Chunk = Context->Work->Chunk;
    uint32_t BitmapRunCount = 0;
    uint64_t Cluster = Context->NewClusters;
    int Status;

    Status = ReadBitmapRuns(Context, Context->Work->Record, BitmapRuns, &BitmapRunCount);
    if (Status != EXPAND_OK)
        return Status;
    while (Cluster < Context->OldClusters)
    {
        uint64_t FirstByte = Cluster / 8;
        uint64_t LastByte = (Context->OldClusters - 1) / 8;
        uint32_t Length = (uint32_t)(LastByte - FirstByte + 1 < BITMAP_CHUNK
                                         ? LastByte - FirstByte + 1
                                         : BITMAP_CHUNK);
        uint64_t End = (FirstByte + Length) * 8;

        if (End > Context->OldClusters)
            End = Context->OldClusters;
        Status = RunsTransfer(Context, BitmapRuns, BitmapRunCount, FirstByte, Length, Chunk, 0);
        if (Status != EXPAND_OK)
            return Status;
        for (; Cluster < End; Cluster++)
        {
            if (Chunk[Cluster / 8 - FirstByte] & (1u << (Cluster & 7)))
            {
                Report(Context->Device, "cluster %llu beyond the new end is in use\n",
                       (unsigned long long)Cluster);
                return EXPAND_NO_ROOM;
            }
        }
    }
    return EXPAND_OK;
}
#endif

static int
PrepareShrinkBitmap(NTFS_CONTEXT* Context, uint8_t* Record, uint32_t* RunCount)
{
    NTFS_RUN* Runs = Context->Work->Runs;
    NTFS_ATTRIBUTE* Attribute;
    uint32_t ClusterSize = Context->ClusterSize;
    uint64_t NewBitmapDataSize;
    int Status;

    *RunCount = 0;

    Status = ReadRecord(Context, NTFS_RECORD_BITMAP, Record);
    if (Status != EXPAND_OK)
        return Status;

    Attribute = FindAttribute(Record, Context->RecordSize, ATTR_TYPE_DATA, NULL, 0);
    if (!Attribute || !Attribute->IsNonResident)
        return EXPAND_CORRUPT;

    if (Attribute->FirstVcn != 0 ||
        (Attribute->Flags & (ATTR_COMPRESSION_MASK | ATTR_ENCRYPTED | ATTR_SPARSE)) != 0)
    {
        return EXPAND_CORRUPT;
    }

    if (!DecodeRuns((uint8_t*)Attribute + Attribute->DataRunsOffset,
                    (uint8_t*)Attribute + Attribute->Length,
                    Runs,
                    MAX_RUNS,
                    RunCount) ||
        *RunCount == 0)
    {
        return EXPAND_CORRUPT;
    }

    NewBitmapDataSize = ALIGN_UP8((Context->NewClusters + 7) / 8);
    if (Attribute->AllocatedSize % ClusterSize != 0 ||
        Attribute->LastVcn + 1 != Attribute->AllocatedSize / ClusterSize ||
        NewBitmapDataSize > Attribute->AllocatedSize)
    {
        return EXPAND_CORRUPT;
    }

    Attribute->DataSize = NewBitmapDataSize;
    if (Attribute->InitializedSize > NewBitmapDataSize)
        Attribute->InitializedSize = NewBitmapDataSize;
    return EXPAND_OK;
}

static int
WriteBitmapPadding(NTFS_CONTEXT* Context, uint32_t RunCount)
{
    uint8_t* Chunk = Context->Work->Chunk;
    NTFS_RUN* Runs = Context->Work->Runs;
    uint64_t NewBitmapDataSize = ALIGN_UP8((Context->NewClusters + 7) / 8);
    uint64_t FirstByte = Context->NewClusters / 8;
    uint64_t Position;
    int Status;

    if ((Context->NewClusters & 7) != 0)
    {
        uint8_t Edge = 0;

        Status = RunsTransfer(Context, Runs, RunCount, FirstByte, 1, &Edge, 0);
        if (Status != EXPAND_OK)
            return Status;
        Edge |= (uint8_t)(0xFF << (Context->NewClusters & 7));
        Status = RunsTransfer(Context, Runs, RunCount, FirstByte, 1, &Edge, 1);
        if (Status != EXPAND_OK)
            return Status;
        FirstByte++;
    }

    for (Position = FirstByte; Position < NewBitmapDataSize; )
    {
        uint64_t Remaining = NewBitmapDataSize - Position;
        uint32_t Length = (uint32_t)(Remaining < BITMAP_CHUNK ? Remaining : BITMAP_CHUNK);

        memset(Chunk, 0xFF, Length);
        Status = RunsTransfer(Context, Runs, RunCount, Position, Length, Chunk, 1);
        if (Status != EXPAND_OK)
            return Status;
        Position += Length;
    }

    return EXPAND_OK;
}

static int
PrepareShrinkBadClusters(NTFS_CONTEXT* Context, uint8_t* Record)
{
    static const uint16_t BadName[4] = { '$', 'B', 'a', 'd' };
    NTFS_RUN* Runs = Context->Work->Runs;
    NTFS_ATTRIBUTE* Attribute;
    uint32_t RunCount = 0;
    uint32_t Kept = 0;
    uint32_t Index;
    uint64_t Mapped = 0;
    uint64_t NewSize;
    int Status;

    Status = ReadRecord(Context, NTFS_RECORD_BADCLUS, Record);
    if (Status != EXPAND_OK)
        return Status;

    Attribute = FindAttribute(Record, Context->RecordSize, ATTR_TYPE_DATA, BadName, 4);
    if (!Attribute || !Attribute->IsNonResident)
        return EXPAND_CORRUPT;

    if (!DecodeRuns((uint8_t*)Attribute + Attribute->DataRunsOffset,
                    (uint8_t*)Attribute + Attribute->Length,
                    Runs,
                    MAX_RUNS,
                    &RunCount) ||
        RunCount == 0)
    {
        return EXPAND_CORRUPT;
    }

    for (Index = 0; Index < RunCount; Index++)
    {
        uint64_t Room = Context->NewClusters - Mapped;

        if (Room == 0 || Runs[Index].Length > Room)
        {
            if (!Runs[Index].Sparse)
                return EXPAND_NO_ROOM;
            if (Room == 0)
                continue;
            Runs[Index].Length = Room;
        }
        Mapped += Runs[Index].Length;
        Kept = Index + 1;
    }
    if (Mapped != Context->NewClusters)
        return EXPAND_CORRUPT;
    RunCount = Kept;

    NewSize = Context->NewClusters * Context->ClusterSize;
    return ReplaceRuns(Context,
                       Record,
                       Attribute,
                       Runs,
                       RunCount,
                       Context->NewClusters - 1,
                       NewSize,
                       NewSize,
                       Attribute->InitializedSize < NewSize ? Attribute->InitializedSize : NewSize);
}

int
ExpandShrinkVolume(EXPAND_DEVICE* Device,
                   uint64_t VolumeStart,
                   uint64_t NewVolumeSectors,
                   void* Workspace)
{
    NTFS_CONTEXT Context;
    NTFS_BOOT_SECTOR* BootSector;
    uint32_t RunCount = 0;
    int Status;

    if (!Workspace || Device->SectorSize < 512 || Device->SectorSize > MAX_SECTOR_SIZE)
        return EXPAND_BAD_PARAMETER;

    memset(&Context, 0, sizeof(Context));
    Context.Device = Device;
    Context.Work = (NTFS_WORKSPACE*)Workspace;
    Context.PartitionStart = VolumeStart;

    if (!Device->Read(Device->Context, VolumeStart, Device->SectorSize, Context.Work->Boot))
        return EXPAND_IO_ERROR;

    BootSector = (NTFS_BOOT_SECTOR*)Context.Work->Boot;

    if (memcmp(BootSector->OemId, "NTFS    ", 8) != 0)
        return EXPAND_NOT_NTFS;

    if (BootSector->BytesPerSector != Device->SectorSize ||
        !IsPowerOfTwo(BootSector->SectorsPerCluster) ||
        BootSector->SectorsPerCluster > 128 ||
        BootSector->SectorsInVolume == 0)
    {
        return EXPAND_CORRUPT;
    }

    Context.BytesPerSector = BootSector->BytesPerSector;
    Context.ClusterSize = (uint32_t)BootSector->BytesPerSector * BootSector->SectorsPerCluster;
    Context.OldClusters = BootSector->SectorsInVolume / BootSector->SectorsPerCluster;
    Context.NewClusters = NewVolumeSectors / BootSector->SectorsPerCluster;

    if (Context.NewClusters == 0 || Context.NewClusters >= Context.OldClusters)
        return EXPAND_BAD_PARAMETER;

    Status = LocateRecords(&Context, BootSector);
    if (Status != EXPAND_OK)
        return Status;

#ifndef EXPAND_VOLUME_ONLY
    Status = RelocateSystemFile(&Context, NTFS_RECORD_LOGFILE);
    if (Status == EXPAND_OK)
        Status = RelocateSystemFile(&Context, NTFS_RECORD_MFTMIRR);
    if (Status == EXPAND_OK)
        Status = CheckTailFree(&Context);
    if (Status != EXPAND_OK)
        return Status;
#endif

    Status = PrepareShrinkBadClusters(&Context, Context.Work->Staged);
    if (Status != EXPAND_OK)
        return Status;

    Status = PrepareShrinkBitmap(&Context, Context.Work->Record, &RunCount);
    if (Status != EXPAND_OK)
        return Status;

    Status = WriteBootSectors(&Context, NewVolumeSectors);
    if (Status != EXPAND_OK)
        return Status;

    Status = WriteBitmapPadding(&Context, RunCount);
    if (Status != EXPAND_OK)
        return Status;

    Status = WriteRecord(&Context, NTFS_RECORD_BADCLUS, Context.Work->Staged);
    if (Status != EXPAND_OK)
        return Status;

    return WriteRecord(&Context, NTFS_RECORD_BITMAP, Context.Work->Record);
}

#ifndef EXPAND_VOLUME_ONLY
int
ExpandEraseStaleGpt(EXPAND_DEVICE* Device, const EXPAND_PLAN* Plan)
{
    uint8_t Zero[MAX_SECTOR_SIZE];
    uint32_t Index;

    if (Plan->StaleGptCount > EXPAND_STALE_GPT_HEADERS)
        return EXPAND_BAD_PARAMETER;

    memset(Zero, 0, sizeof(Zero));
    for (Index = 0; Index < Plan->StaleGptCount; Index++)
    {
        if (!Device->Write(Device->Context, Plan->StaleGptLba[Index] * Device->SectorSize,
                           Device->SectorSize, Zero))
        {
            return EXPAND_IO_ERROR;
        }

        Report(Device, "erased the leftover GPT header in sector %llu\n",
               (unsigned long long)Plan->StaleGptLba[Index]);
    }

    return EXPAND_OK;
}

int
ExpandApplyPlan(EXPAND_DEVICE* Device, const EXPAND_PLAN* Plan)
{
    static NTFS_WORKSPACE Work;
    NTFS_CONTEXT Context;
    uint8_t Sector[MAX_SECTOR_SIZE];
    MBR_ENTRY* Table;
    uint32_t Extra = 0;
    int Status;

    Status = ExpandEraseStaleGpt(Device, Plan);
    if (Status != EXPAND_OK)
        return Status;

    memset(&Context, 0, sizeof(Context));
    Context.Device = Device;
    Context.Work = &Work;
    Context.PartitionStart = Plan->PartitionStart;
    Context.BytesPerSector = Plan->BytesPerSector;
    Context.ClusterSize = Plan->ClusterSize;
    Context.OldClusters = Plan->OldClusters;
    Context.NewClusters = Plan->NewClusters;

    if (!Device->Read(Device->Context, Plan->PartitionStart, Plan->BytesPerSector, Work.Boot))
        return EXPAND_IO_ERROR;

    Status = LocateRecords(&Context, (NTFS_BOOT_SECTOR*)Work.Boot);
    if (Status != EXPAND_OK)
        return Status;

    if (Plan->RewriteVolume)
    {
        Status = GrowBitmap(&Context, &Extra);
        if (Status != EXPAND_OK)
            return Status;

        Report(Device,
               "$Bitmap now covers %llu clusters (+%lu cluster(s) of backing store)\n",
               (unsigned long long)Plan->NewClusters,
               (unsigned long)Extra);

        Status = GrowBadClusters(&Context);
        if (Status != EXPAND_OK)
            return Status;

        Report(Device, "$BadClus:$Bad now spans the whole cluster space\n");
    }

    if (Plan->RewritePartitionTable && Plan->TableStyle == EXPAND_TABLE_GPT)
    {
        Status = GptApplyPlan(Device, Plan);
        if (Status != EXPAND_OK)
            return Status;
    }
    else if (Plan->RewritePartitionTable)
    {
        Status = ReadMbr(Device, Sector);
        if (Status != EXPAND_OK)
            return Status;

        Table = (MBR_ENTRY*)(Sector + MBR_TABLE_OFFSET);
        Table[Plan->PartitionSlot].SectorCount =
            (uint32_t)(Plan->NewPartitionBytes / Device->SectorSize);

        if (!Device->Write(Device->Context, 0, Device->SectorSize, Sector))
            return EXPAND_IO_ERROR;

        Report(Device,
               "partition %lu now spans %llu sector(s)\n",
               (unsigned long)Plan->PartitionNumber,
               (unsigned long long)(Plan->NewPartitionBytes / Device->SectorSize));
    }

    if (Plan->RewriteVolume)
    {
        Status = WriteBootSectors(&Context, Plan->NewVolumeSectors);
        if (Status != EXPAND_OK)
            return Status;

        Report(Device,
               "$Boot now declares %llu sector(s)\n",
               (unsigned long long)Plan->NewVolumeSectors);
    }

    return EXPAND_OK;
}
#endif
