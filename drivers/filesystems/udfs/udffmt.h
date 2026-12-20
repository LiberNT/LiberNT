/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     On-disc structures of ECMA-167 3rd edition and OSTA UDF 2.60
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define UDF_SECTOR_SIZE 2048
#define UDF_VRS_FIRST_SECTOR 16
#define UDF_VRS_MAX_SECTORS 64
#define UDF_ANCHOR_SECTOR 256

#define UDF_TAG_PVD 1
#define UDF_TAG_AVDP 2
#define UDF_TAG_VDP 3
#define UDF_TAG_IUVD 4
#define UDF_TAG_PD 5
#define UDF_TAG_LVD 6
#define UDF_TAG_USD 7
#define UDF_TAG_TD 8
#define UDF_TAG_LVID 9
#define UDF_TAG_FSD 256
#define UDF_TAG_FID 257
#define UDF_TAG_AED 258
#define UDF_TAG_IE 259
#define UDF_TAG_TE 260
#define UDF_TAG_FE 261
#define UDF_TAG_EAHD 262
#define UDF_TAG_USE 263
#define UDF_TAG_SBD 264
#define UDF_TAG_PIE 265
#define UDF_TAG_EFE 266

#define UDF_ICB_FILE_TYPE_DIRECTORY 4
#define UDF_ICB_FILE_TYPE_FILE 5
#define UDF_ICB_FILE_TYPE_SYMLINK 12
#define UDF_ICB_FILE_TYPE_STREAM_DIRECTORY 13
#define UDF_ICB_FILE_TYPE_METADATA 250
#define UDF_ICB_FILE_TYPE_METADATA_MIRROR 251
#define UDF_ICB_FILE_TYPE_METADATA_BITMAP 252

#define UDF_ICB_STRATEGY_4 4
#define UDF_ICB_STRATEGY_4096 4096

#define UDF_ICB_FLAG_AD_MASK 0x0007
#define UDF_ICB_FLAG_AD_SHORT 0
#define UDF_ICB_FLAG_AD_LONG 1
#define UDF_ICB_FLAG_AD_EXTENDED 2
#define UDF_ICB_FLAG_AD_EMBEDDED 3

#define UDF_EXTENT_LENGTH_MASK 0x3FFFFFFF
#define UDF_EXTENT_TYPE_SHIFT 30
#define UDF_EXTENT_RECORDED 0
#define UDF_EXTENT_ALLOCATED 1
#define UDF_EXTENT_UNALLOCATED 2
#define UDF_EXTENT_NEXT 3

#define UDF_FID_HIDDEN 0x01
#define UDF_FID_DIRECTORY 0x02
#define UDF_FID_DELETED 0x04
#define UDF_FID_PARENT 0x08
#define UDF_FID_METADATA 0x10

#define UDF_PARTITION_MAP_TYPE1 1
#define UDF_PARTITION_MAP_TYPE2 2

#define UDF_CS0_COMPRESSION_8 8
#define UDF_CS0_COMPRESSION_16 16

#define UDF_TIMESTAMP_TYPE_LOCAL 1
#define UDF_TIMESTAMP_ZONE_UNSPECIFIED (-2047)

#pragma pack(push, 1)

typedef struct _UDF_TAG
{
    USHORT Identifier;
    USHORT Version;
    UCHAR Checksum;
    UCHAR Reserved;
    USHORT SerialNumber;
    USHORT Crc;
    USHORT CrcLength;
    ULONG Location;
} UDF_TAG, *PUDF_TAG;

typedef struct _UDF_EXTENT_AD
{
    ULONG Length;
    ULONG Location;
} UDF_EXTENT_AD, *PUDF_EXTENT_AD;

typedef struct _UDF_CHARSPEC
{
    UCHAR Type;
    UCHAR Info[63];
} UDF_CHARSPEC, *PUDF_CHARSPEC;

typedef struct _UDF_TIMESTAMP
{
    USHORT TypeAndZone;
    SHORT Year;
    UCHAR Month;
    UCHAR Day;
    UCHAR Hour;
    UCHAR Minute;
    UCHAR Second;
    UCHAR Centiseconds;
    UCHAR HundredsOfMicroseconds;
    UCHAR Microseconds;
} UDF_TIMESTAMP, *PUDF_TIMESTAMP;

typedef struct _UDF_REGID
{
    UCHAR Flags;
    CHAR Identifier[23];
    UCHAR Suffix[8];
} UDF_REGID, *PUDF_REGID;

typedef struct _UDF_LB_ADDR
{
    ULONG Block;
    USHORT Partition;
} UDF_LB_ADDR, *PUDF_LB_ADDR;

typedef struct _UDF_SHORT_AD
{
    ULONG Length;
    ULONG Position;
} UDF_SHORT_AD, *PUDF_SHORT_AD;

typedef struct _UDF_LONG_AD
{
    ULONG Length;
    UDF_LB_ADDR Location;
    UCHAR ImplementationUse[6];
} UDF_LONG_AD, *PUDF_LONG_AD;

typedef struct _UDF_EXT_AD
{
    ULONG Length;
    ULONG RecordedLength;
    ULONG InformationLength;
    UDF_LB_ADDR Location;
    UCHAR ImplementationUse[2];
} UDF_EXT_AD, *PUDF_EXT_AD;

typedef struct _UDF_VOLUME_STRUCTURE_DESCRIPTOR
{
    UCHAR Type;
    CHAR Identifier[5];
    UCHAR Version;
    UCHAR Data[2041];
} UDF_VOLUME_STRUCTURE_DESCRIPTOR, *PUDF_VOLUME_STRUCTURE_DESCRIPTOR;

typedef struct _UDF_ANCHOR
{
    UDF_TAG Tag;
    UDF_EXTENT_AD MainSequence;
    UDF_EXTENT_AD ReserveSequence;
    UCHAR Reserved[480];
} UDF_ANCHOR, *PUDF_ANCHOR;

typedef struct _UDF_PRIMARY_VOLUME_DESCRIPTOR
{
    UDF_TAG Tag;
    ULONG SequenceNumber;
    ULONG DescriptorNumber;
    UCHAR VolumeIdentifier[32];
    USHORT VolumeSequenceNumber;
    USHORT MaximumVolumeSequenceNumber;
    USHORT InterchangeLevel;
    USHORT MaximumInterchangeLevel;
    ULONG CharacterSetList;
    ULONG MaximumCharacterSetList;
    UCHAR VolumeSetIdentifier[128];
    UDF_CHARSPEC DescriptorCharacterSet;
    UDF_CHARSPEC ExplanatoryCharacterSet;
    UDF_EXTENT_AD VolumeAbstract;
    UDF_EXTENT_AD VolumeCopyrightNotice;
    UDF_REGID ApplicationIdentifier;
    UDF_TIMESTAMP RecordingTime;
    UDF_REGID ImplementationIdentifier;
    UCHAR ImplementationUse[64];
    ULONG PredecessorLocation;
    USHORT Flags;
    UCHAR Reserved[22];
} UDF_PRIMARY_VOLUME_DESCRIPTOR, *PUDF_PRIMARY_VOLUME_DESCRIPTOR;

typedef struct _UDF_IMPLEMENTATION_USE_VOLUME_DESCRIPTOR
{
    UDF_TAG Tag;
    ULONG SequenceNumber;
    UDF_REGID ImplementationIdentifier;
    UDF_CHARSPEC LogicalVolumeCharacterSet;
    UCHAR LogicalVolumeIdentifier[128];
    UCHAR Information1[36];
    UCHAR Information2[36];
    UCHAR Information3[36];
    UDF_REGID InformationImplementationIdentifier;
    UCHAR ImplementationUse[128];
} UDF_IMPLEMENTATION_USE_VOLUME_DESCRIPTOR, *PUDF_IMPLEMENTATION_USE_VOLUME_DESCRIPTOR;

typedef struct _UDF_PARTITION_DESCRIPTOR
{
    UDF_TAG Tag;
    ULONG SequenceNumber;
    USHORT Flags;
    USHORT Number;
    UDF_REGID Contents;
    UCHAR ContentsUse[128];
    ULONG AccessType;
    ULONG StartingLocation;
    ULONG Length;
    UDF_REGID ImplementationIdentifier;
    UCHAR ImplementationUse[128];
    UCHAR Reserved[156];
} UDF_PARTITION_DESCRIPTOR, *PUDF_PARTITION_DESCRIPTOR;

typedef struct _UDF_LOGICAL_VOLUME_DESCRIPTOR
{
    UDF_TAG Tag;
    ULONG SequenceNumber;
    UDF_CHARSPEC DescriptorCharacterSet;
    UCHAR LogicalVolumeIdentifier[128];
    ULONG LogicalBlockSize;
    UDF_REGID DomainIdentifier;
    UDF_LONG_AD FileSetDescriptorLocation;
    ULONG MapTableLength;
    ULONG NumberOfPartitionMaps;
    UDF_REGID ImplementationIdentifier;
    UCHAR ImplementationUse[128];
    UDF_EXTENT_AD IntegritySequence;
    UCHAR PartitionMaps[ANYSIZE_ARRAY];
} UDF_LOGICAL_VOLUME_DESCRIPTOR, *PUDF_LOGICAL_VOLUME_DESCRIPTOR;

typedef struct _UDF_PARTITION_MAP_TYPE1_ENTRY
{
    UCHAR Type;
    UCHAR Length;
    USHORT VolumeSequenceNumber;
    USHORT PartitionNumber;
} UDF_PARTITION_MAP_TYPE1_ENTRY, *PUDF_PARTITION_MAP_TYPE1_ENTRY;

typedef struct _UDF_PARTITION_MAP_METADATA
{
    UCHAR Type;
    UCHAR Length;
    UCHAR Reserved1[2];
    UDF_REGID PartitionTypeIdentifier;
    USHORT VolumeSequenceNumber;
    USHORT PartitionNumber;
    ULONG MetadataFileLocation;
    ULONG MetadataMirrorFileLocation;
    ULONG MetadataBitmapFileLocation;
    ULONG AllocationUnitSize;
    USHORT AlignmentUnitSize;
    UCHAR Flags;
    UCHAR Reserved2[5];
} UDF_PARTITION_MAP_METADATA, *PUDF_PARTITION_MAP_METADATA;

typedef struct _UDF_UNALLOCATED_SPACE_DESCRIPTOR
{
    UDF_TAG Tag;
    ULONG SequenceNumber;
    ULONG NumberOfAllocationDescriptors;
    UDF_EXTENT_AD AllocationDescriptors[ANYSIZE_ARRAY];
} UDF_UNALLOCATED_SPACE_DESCRIPTOR, *PUDF_UNALLOCATED_SPACE_DESCRIPTOR;

typedef struct _UDF_TERMINATING_DESCRIPTOR
{
    UDF_TAG Tag;
    UCHAR Reserved[496];
} UDF_TERMINATING_DESCRIPTOR, *PUDF_TERMINATING_DESCRIPTOR;

typedef struct _UDF_LOGICAL_VOLUME_INTEGRITY_DESCRIPTOR
{
    UDF_TAG Tag;
    UDF_TIMESTAMP RecordingTime;
    ULONG IntegrityType;
    UDF_EXTENT_AD NextIntegrityExtent;
    ULONGLONG UniqueId;
    UCHAR ContentsUseReserved[24];
    ULONG NumberOfPartitions;
    ULONG ImplementationUseLength;
    ULONG Tables[ANYSIZE_ARRAY];
} UDF_LOGICAL_VOLUME_INTEGRITY_DESCRIPTOR, *PUDF_LOGICAL_VOLUME_INTEGRITY_DESCRIPTOR;

typedef struct _UDF_LVID_IMPLEMENTATION_USE
{
    UDF_REGID ImplementationIdentifier;
    ULONG NumberOfFiles;
    ULONG NumberOfDirectories;
    USHORT MinimumReadRevision;
    USHORT MinimumWriteRevision;
    USHORT MaximumWriteRevision;
} UDF_LVID_IMPLEMENTATION_USE, *PUDF_LVID_IMPLEMENTATION_USE;

typedef struct _UDF_FILE_SET_DESCRIPTOR
{
    UDF_TAG Tag;
    UDF_TIMESTAMP RecordingTime;
    USHORT InterchangeLevel;
    USHORT MaximumInterchangeLevel;
    ULONG CharacterSetList;
    ULONG MaximumCharacterSetList;
    ULONG FileSetNumber;
    ULONG FileSetDescriptorNumber;
    UDF_CHARSPEC LogicalVolumeIdentifierCharacterSet;
    UCHAR LogicalVolumeIdentifier[128];
    UDF_CHARSPEC FileSetCharacterSet;
    UCHAR FileSetIdentifier[32];
    UCHAR CopyrightFileIdentifier[32];
    UCHAR AbstractFileIdentifier[32];
    UDF_LONG_AD RootDirectory;
    UDF_REGID DomainIdentifier;
    UDF_LONG_AD NextExtent;
    UDF_LONG_AD SystemStreamDirectory;
    UCHAR Reserved[32];
} UDF_FILE_SET_DESCRIPTOR, *PUDF_FILE_SET_DESCRIPTOR;

typedef struct _UDF_ICB_TAG
{
    ULONG PriorRecordedDirectEntries;
    USHORT StrategyType;
    UCHAR StrategyParameter[2];
    USHORT MaximumEntries;
    UCHAR Reserved;
    UCHAR FileType;
    UDF_LB_ADDR ParentIcb;
    USHORT Flags;
} UDF_ICB_TAG, *PUDF_ICB_TAG;

typedef struct _UDF_FILE_ENTRY
{
    UDF_TAG Tag;
    UDF_ICB_TAG IcbTag;
    ULONG Uid;
    ULONG Gid;
    ULONG Permissions;
    USHORT LinkCount;
    UCHAR RecordFormat;
    UCHAR RecordDisplayAttributes;
    ULONG RecordLength;
    ULONGLONG InformationLength;
    ULONGLONG LogicalBlocksRecorded;
    UDF_TIMESTAMP AccessTime;
    UDF_TIMESTAMP ModificationTime;
    UDF_TIMESTAMP AttributeTime;
    ULONG Checkpoint;
    UDF_LONG_AD ExtendedAttributeIcb;
    UDF_REGID ImplementationIdentifier;
    ULONGLONG UniqueId;
    ULONG ExtendedAttributesLength;
    ULONG AllocationDescriptorsLength;
    UCHAR Data[ANYSIZE_ARRAY];
} UDF_FILE_ENTRY, *PUDF_FILE_ENTRY;

typedef struct _UDF_EXTENDED_FILE_ENTRY
{
    UDF_TAG Tag;
    UDF_ICB_TAG IcbTag;
    ULONG Uid;
    ULONG Gid;
    ULONG Permissions;
    USHORT LinkCount;
    UCHAR RecordFormat;
    UCHAR RecordDisplayAttributes;
    ULONG RecordLength;
    ULONGLONG InformationLength;
    ULONGLONG ObjectSize;
    ULONGLONG LogicalBlocksRecorded;
    UDF_TIMESTAMP AccessTime;
    UDF_TIMESTAMP ModificationTime;
    UDF_TIMESTAMP CreationTime;
    UDF_TIMESTAMP AttributeTime;
    ULONG Checkpoint;
    ULONG Reserved;
    UDF_LONG_AD ExtendedAttributeIcb;
    UDF_LONG_AD StreamDirectoryIcb;
    UDF_REGID ImplementationIdentifier;
    ULONGLONG UniqueId;
    ULONG ExtendedAttributesLength;
    ULONG AllocationDescriptorsLength;
    UCHAR Data[ANYSIZE_ARRAY];
} UDF_EXTENDED_FILE_ENTRY, *PUDF_EXTENDED_FILE_ENTRY;

typedef struct _UDF_FILE_IDENTIFIER_DESCRIPTOR
{
    UDF_TAG Tag;
    USHORT FileVersionNumber;
    UCHAR FileCharacteristics;
    UCHAR FileIdentifierLength;
    UDF_LONG_AD Icb;
    USHORT ImplementationUseLength;
    UCHAR Data[ANYSIZE_ARRAY];
} UDF_FILE_IDENTIFIER_DESCRIPTOR, *PUDF_FILE_IDENTIFIER_DESCRIPTOR;

typedef struct _UDF_ALLOCATION_EXTENT_DESCRIPTOR
{
    UDF_TAG Tag;
    ULONG PreviousLocation;
    ULONG AllocationDescriptorsLength;
} UDF_ALLOCATION_EXTENT_DESCRIPTOR, *PUDF_ALLOCATION_EXTENT_DESCRIPTOR;

#pragma pack(pop)

C_ASSERT(sizeof(UDF_TAG) == 16);
C_ASSERT(sizeof(UDF_EXTENT_AD) == 8);
C_ASSERT(sizeof(UDF_CHARSPEC) == 64);
C_ASSERT(sizeof(UDF_TIMESTAMP) == 12);
C_ASSERT(sizeof(UDF_REGID) == 32);
C_ASSERT(sizeof(UDF_LB_ADDR) == 6);
C_ASSERT(sizeof(UDF_SHORT_AD) == 8);
C_ASSERT(sizeof(UDF_LONG_AD) == 16);
C_ASSERT(sizeof(UDF_EXT_AD) == 20);
C_ASSERT(sizeof(UDF_VOLUME_STRUCTURE_DESCRIPTOR) == UDF_SECTOR_SIZE);
C_ASSERT(sizeof(UDF_ANCHOR) == 512);
C_ASSERT(sizeof(UDF_PRIMARY_VOLUME_DESCRIPTOR) == 512);
C_ASSERT(sizeof(UDF_IMPLEMENTATION_USE_VOLUME_DESCRIPTOR) == 512);
C_ASSERT(sizeof(UDF_PARTITION_DESCRIPTOR) == 512);
C_ASSERT(FIELD_OFFSET(UDF_LOGICAL_VOLUME_DESCRIPTOR, LogicalBlockSize) == 212);
C_ASSERT(FIELD_OFFSET(UDF_LOGICAL_VOLUME_DESCRIPTOR, FileSetDescriptorLocation) == 248);
C_ASSERT(FIELD_OFFSET(UDF_LOGICAL_VOLUME_DESCRIPTOR, IntegritySequence) == 432);
C_ASSERT(FIELD_OFFSET(UDF_LOGICAL_VOLUME_DESCRIPTOR, PartitionMaps) == 440);
C_ASSERT(sizeof(UDF_PARTITION_MAP_TYPE1_ENTRY) == 6);
C_ASSERT(sizeof(UDF_PARTITION_MAP_METADATA) == 64);
C_ASSERT(FIELD_OFFSET(UDF_UNALLOCATED_SPACE_DESCRIPTOR, AllocationDescriptors) == 24);
C_ASSERT(sizeof(UDF_TERMINATING_DESCRIPTOR) == 512);
C_ASSERT(FIELD_OFFSET(UDF_LOGICAL_VOLUME_INTEGRITY_DESCRIPTOR, NumberOfPartitions) == 72);
C_ASSERT(FIELD_OFFSET(UDF_LOGICAL_VOLUME_INTEGRITY_DESCRIPTOR, Tables) == 80);
C_ASSERT(sizeof(UDF_LVID_IMPLEMENTATION_USE) == 46);
C_ASSERT(FIELD_OFFSET(UDF_FILE_SET_DESCRIPTOR, RootDirectory) == 400);
C_ASSERT(sizeof(UDF_FILE_SET_DESCRIPTOR) == 512);
C_ASSERT(sizeof(UDF_ICB_TAG) == 20);
C_ASSERT(FIELD_OFFSET(UDF_FILE_ENTRY, InformationLength) == 56);
C_ASSERT(FIELD_OFFSET(UDF_FILE_ENTRY, UniqueId) == 160);
C_ASSERT(FIELD_OFFSET(UDF_FILE_ENTRY, Data) == 176);
C_ASSERT(FIELD_OFFSET(UDF_EXTENDED_FILE_ENTRY, CreationTime) == 104);
C_ASSERT(FIELD_OFFSET(UDF_EXTENDED_FILE_ENTRY, UniqueId) == 200);
C_ASSERT(FIELD_OFFSET(UDF_EXTENDED_FILE_ENTRY, Data) == 216);
C_ASSERT(FIELD_OFFSET(UDF_FILE_IDENTIFIER_DESCRIPTOR, Data) == 38);
C_ASSERT(sizeof(UDF_ALLOCATION_EXTENT_DESCRIPTOR) == 24);
