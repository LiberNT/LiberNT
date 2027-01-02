/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What each file system control answers to each kind of handle and to each buffer length
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The API test asks the mounted volume, the host test asks the driver in its own process */
enum
{
    CONTROL_FILE,           /* read and write access */
    CONTROL_READ,           /* FILE_READ_DATA */
    CONTROL_APPEND,         /* FILE_APPEND_DATA */
    CONTROL_ATTRIBUTES,     /* FILE_WRITE_ATTRIBUTES */
    CONTROL_STREAM,
    CONTROL_DIRECTORY,
    CONTROL_JUNCTION,
    CONTROL_VOLUME,
    CONTROL_HANDLES
};

#define CONTROL_BUFFER_LENGTH 4096
#define FS_CONTROL(Function, Method, Access) CTL_CODE(FILE_DEVICE_FILE_SYSTEM, Function, Method, Access)

#ifndef FSCTL_SET_ZERO_DATA
#define FSCTL_SET_ZERO_DATA FS_CONTROL(50, METHOD_BUFFERED, FILE_WRITE_DATA)
#endif
#ifndef FSCTL_INVALIDATE_VOLUMES
#define FSCTL_INVALIDATE_VOLUMES FS_CONTROL(21, METHOD_BUFFERED, FILE_ANY_ACCESS)
#endif

typedef struct _CONTROL_CASE
{
    PCSTR Name;
    ULONG Code;
    ULONG InputLength;
    ULONG OutputLength;
    PCSTR Answers;          /* one for each handle: the low half of an error, or status:length; - is not asked */
} CONTROL_CASE;

static const CONTROL_CASE ControlCases[] =
{
    { "lock", FSCTL_LOCK_VOLUME, 0, 0, "22 22 22 22 22 22 22 -" },
    { "unlock", FSCTL_UNLOCK_VOLUME, 0, 0, "22 22 22 22 22 22 22 2a" },
    { "dismount", FSCTL_DISMOUNT_VOLUME, 0, 0, "22 22 22 22 22 22 22 -" },
    { "is mounted", FSCTL_IS_VOLUME_MOUNTED, 0, 0, "0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "mark dirty", FSCTL_MARK_VOLUME_DIRTY, 0, 0, "22 22 22 22 22 22 22 -" },
    { "is dirty", FSCTL_IS_VOLUME_DIRTY, 0, 0, "e8 e8 e8 e8 e8 e8 e8 e8" },
    { "is dirty", FSCTL_IS_VOLUME_DIRTY, 4, 0, "d d d d d d d d" },
    { "is dirty", FSCTL_IS_VOLUME_DIRTY, 0, 3, "d d d d d d d d" },
    { "is dirty", FSCTL_IS_VOLUME_DIRTY, 0, 4, "d d d d d d d 0:4" },
    { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 0, "23 23 23 23 23 23 23 23" },
    { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 95, "23 23 23 23 23 23 23 23" },
    { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 96, "0:96 0:96 0:96 0:96 0:96 0:96 0:96 0:96" },
    { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 101, "0:96 0:96 0:96 0:96 0:96 0:96 0:96 0:96" },
    { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 102, "0:102 0:102 0:102 0:102 0:102 0:102 0:102 0:102" },
    { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 104, "0:104 0:104 0:104 0:104 0:104 0:104 0:104 0:104" },
    { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 108, "0:108 0:108 0:108 0:108 0:108 0:108 0:108 0:108" },
    { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 110, "0:110 0:110 0:110 0:110 0:110 0:110 0:110 0:110" },
    { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 112, "0:112 0:112 0:112 0:112 0:112 0:112 0:112 0:112" },
    { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 116, "0:116 0:116 0:116 0:116 0:116 0:116 0:116 0:116" },
    { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 120, "0:120 0:120 0:120 0:120 0:120 0:120 0:120 0:120" },
    { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 124, "0:124 0:124 0:124 0:124 0:124 0:124 0:124 0:124" },
    { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 127, "0:124 0:124 0:124 0:124 0:124 0:124 0:124 0:124" },
    { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 128, "0:128 0:128 0:128 0:128 0:128 0:128 0:128 0:128" },
    { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 4096, "0:128 0:128 0:128 0:128 0:128 0:128 0:128 0:128" },
    { "file record", FSCTL_GET_NTFS_FILE_RECORD, 7, 1036, "22 22 22 22 22 22 22 23" },
    { "file record", FSCTL_GET_NTFS_FILE_RECORD, 8, 15, "22 22 22 22 22 22 22 23" },
    { "file record", FSCTL_GET_NTFS_FILE_RECORD, 8, 16, "22 22 22 22 22 22 22 80000005:16" },
    { "file record", FSCTL_GET_NTFS_FILE_RECORD, 8, 1035, "22 22 22 22 22 22 22 80000005:1035" },
    { "file record", FSCTL_GET_NTFS_FILE_RECORD, 8, 1036, "22 22 22 22 22 22 22 0:1036" },
    { "bitmap", FSCTL_GET_VOLUME_BITMAP, 7, 23, "22 22 22 22 22 22 22 23" },
    { "bitmap", FSCTL_GET_VOLUME_BITMAP, 7, 24, "22 22 22 22 22 22 22 d" },
    { "bitmap", FSCTL_GET_VOLUME_BITMAP, 8, 23, "22 22 22 22 22 22 22 23" },
    { "bitmap", FSCTL_GET_VOLUME_BITMAP, 8, 24, "22 22 22 22 22 22 22 80000005:24" },
    { "pointers", FSCTL_GET_RETRIEVAL_POINTERS, 7, 31, "d d d d d d d d" },
    { "pointers", FSCTL_GET_RETRIEVAL_POINTERS, 8, 31, "23 23 23 23 23 23 23 23" },
    { "pointers", FSCTL_GET_RETRIEVAL_POINTERS, 8, 32, "0:32 0:32 11 11 0:32 11 11 11" },
    { "move", FSCTL_MOVE_FILE, 0, 0, "22 22 22 22 22 22 22 23" },
    { "move", FSCTL_MOVE_FILE, 31, 0, "22 22 22 22 22 22 22 23" },
    { "move", FSCTL_MOVE_FILE, 32, 0, "22 22 22 22 22 22 22 8" },
    { "extend", FSCTL_EXTEND_VOLUME, 7, 0, "d d d d d d d d" },
    { "extend", FSCTL_EXTEND_VOLUME, 8, 0, "d d d d d d d d" },
    { "shrink", FSCTL_SHRINK_VOLUME, 23, 0, "d d d d d d d d" },
    { "shrink", FSCTL_SHRINK_VOLUME, 24, 0, "d d d d d d d d" },
    /* The overlay filter of Windows, where it is attached, looks at the input before the handle */
    { "set reparse point", FSCTL_SET_REPARSE_POINT, 0, 0, "206 - 206 206 206 206 206 -" },
    { "set reparse point", FSCTL_SET_REPARSE_POINT, 7, 0, "278 - 278 278 278 278 278 -" },
    { "set reparse point", FSCTL_SET_REPARSE_POINT, 35, 0, "278 - 278 278 278 278 278 -" },
    { "set reparse point", FSCTL_SET_REPARSE_POINT, 36, 8, "d 22 d d d d d d" },
    { "set reparse point", FSCTL_SET_REPARSE_POINT, 36, 0, "103 22 103 103 103 0:0 0:0 d" },
    { "get reparse point", FSCTL_GET_REPARSE_POINT, 0, 0, "e8 e8 e8 e8 e8 e8 e8 d" },
    { "get reparse point", FSCTL_GET_REPARSE_POINT, 8, 0, "d d d d d d d d" },
    { "get reparse point", FSCTL_GET_REPARSE_POINT, 8, 64, "d d d d d d d d" },
    { "get reparse point", FSCTL_GET_REPARSE_POINT, 0, 27, "275 275 275 275 275 275 23 d" },
    { "get reparse point", FSCTL_GET_REPARSE_POINT, 0, 28, "275 275 275 275 275 275 80000005:28 d" },
    { "get reparse point", FSCTL_GET_REPARSE_POINT, 0, 64, "275 275 275 275 275 275 0:36 d" },
    { "delete reparse point", FSCTL_DELETE_REPARSE_POINT, 0, 0, "206 22 206 206 206 206 206 d" },
    { "delete reparse point", FSCTL_DELETE_REPARSE_POINT, 0, 8, "d d d d d d d d" },
    { "delete reparse point", FSCTL_DELETE_REPARSE_POINT, 7, 0, "278 22 278 278 278 278 278 d" },
    { "delete reparse point", FSCTL_DELETE_REPARSE_POINT, 8, 8, "d d d d d d d d" },
    { "delete reparse point", FSCTL_DELETE_REPARSE_POINT, 8, 0, "275 22 275 275 275 275 0:0 d" },
    { "make id", FSCTL_CREATE_OR_GET_OBJECT_ID, 0, 0, "e8 e8 e8 e8 e8 e8 e8 d" },
    { "make id", FSCTL_CREATE_OR_GET_OBJECT_ID, 4, 0, "d d d d d d d d" },
    { "make id", FSCTL_CREATE_OR_GET_OBJECT_ID, 0, 63, "d d d d d d d d" },
    { "make id", FSCTL_CREATE_OR_GET_OBJECT_ID, 0, 64, "0:64 0:64 0:64 0:64 0:64 0:64 0:64 d" },
    { "get id", FSCTL_GET_OBJECT_ID, 0, 0, "e8 e8 e8 e8 e8 e8 e8 d" },
    { "get id", FSCTL_GET_OBJECT_ID, 4, 0, "d d d d d d d d" },
    { "get id", FSCTL_GET_OBJECT_ID, 0, 63, "d d d d d d d d" },
    { "get id", FSCTL_GET_OBJECT_ID, 0, 64, "2f0 2f0 2f0 2f0 2f0 2f0 2f0 d" },
    { "set id", FSCTL_SET_OBJECT_ID, 63, 0, "d d d d d d d d" },
    { "set id", FSCTL_SET_OBJECT_ID, 64, 0, "22 22 22 22 22 22 22 d" },
    { "set id extended", FSCTL_SET_OBJECT_ID_EXTENDED, 47, 0, "d d d d d d d d" },
    { "set id extended", FSCTL_SET_OBJECT_ID_EXTENDED, 48, 0, "2f0 22 22 2f0 2f0 2f0 2f0 d" },
    { "delete id", FSCTL_DELETE_OBJECT_ID, 0, 0, "0:0 22 22 0:0 0:0 0:0 0:0 d" },
    { "delete id", FSCTL_DELETE_OBJECT_ID, 4, 4, "0:0 22 22 0:0 0:0 0:0 0:0 d" },
    { "get compression", FSCTL_GET_COMPRESSION, 0, 0, "e8 e8 e8 e8 e8 e8 e8 e8" },
    { "get compression", FSCTL_GET_COMPRESSION, 2, 0, "d d d d d d d d" },
    { "get compression", FSCTL_GET_COMPRESSION, 0, 1, "d d d d d d d d" },
    { "get compression", FSCTL_GET_COMPRESSION, 0, 2, "0:2 0:2 0:2 0:2 0:2 0:2 0:2 d" },
    { "set compression", FSCTL_SET_COMPRESSION, 0, 0, "d 22 22 22 d d d d" },
    { "set compression", FSCTL_SET_COMPRESSION, 1, 0, "d 22 22 22 d d d d" },
    { "set compression", FSCTL_SET_COMPRESSION, 2, 0, "0:0 22 22 22 0:0 0:0 0:0 d" },
    { "sparse", FSCTL_SET_SPARSE, 0, 0, "0:0 22 0:0 0:0 0:0 d d d" },
    { "sparse", FSCTL_SET_SPARSE, 1, 0, "0:0 22 0:0 0:0 0:0 d d d" },
    { "sparse", FSCTL_SET_SPARSE, 1, 4, "0:0 22 0:0 0:0 0:0 d d d" },
    { "zero", FSCTL_SET_ZERO_DATA, 15, 0, "d 22 22 22 d d d d" },
    { "zero", FSCTL_SET_ZERO_DATA, 16, 0, "0:0 22 22 22 0:0 d d d" },
    { "ranges", FSCTL_QUERY_ALLOCATED_RANGES, 15, 16, "d d 22 22 d d d d" },
    { "ranges", FSCTL_QUERY_ALLOCATED_RANGES, 16, 15, "23 23 22 22 23 d d d" },
    { "ranges", FSCTL_QUERY_ALLOCATED_RANGES, 16, 16, "0:16 0:16 22 22 0:16 d d d" },
    { "invalidate", FSCTL_INVALIDATE_VOLUMES, 8, 0, "10 10 10 10 10 10 10 10" },
    { "unknown", FS_CONTROL(1023, METHOD_BUFFERED, FILE_ANY_ACCESS), 4, 4, "10 10 10 10 10 10 10 10" },
};

static const ULONG ControlJunction[] = {0xA0000003, 0x1C, 0x100000, 0x12, 0x3F005C, 0x5C003F, 0x3A0043, 0x78005C, 0};

static
VOID
ControlFillInput(_In_ ULONG Code, _Out_writes_bytes_(CONTROL_BUFFER_LENGTH) PVOID Buffer)
{
    PLONGLONG Values = (PLONGLONG)Buffer;

    memset(Buffer, 0, CONTROL_BUFFER_LENGTH);
    switch (Code)
    {
        case FSCTL_GET_NTFS_FILE_RECORD: Values[0] = 5; break;
        case FSCTL_MOVE_FILE: Values[2] = -1; break;
        case FSCTL_SET_REPARSE_POINT: memcpy(Buffer, ControlJunction, sizeof(ControlJunction)); break;
        case FSCTL_DELETE_REPARSE_POINT: memcpy(Buffer, ControlJunction, sizeof(ULONG)); break;
        case FSCTL_SET_OBJECT_ID: case FSCTL_SET_OBJECT_ID_EXTENDED: memset(Buffer, 0x5A, 64); break;
        case FSCTL_SET_ZERO_DATA: Values[1] = 4096; break;
        case FSCTL_QUERY_ALLOCATED_RANGES: Values[1] = 1 << 20; break;
        case FSCTL_SHRINK_VOLUME: Values[0] = 1; break;
    }
}

static
VOID
ControlDescribe(_Out_writes_(32) PSTR Text, _In_ NTSTATUS Status, _In_ ULONG_PTR Information)
{
    if ((ULONG)Status >= 0xC0000000)
        sprintf(Text, "%x", (unsigned int)Status & 0xFFFF);
    else
        sprintf(Text, "%x:%u", (unsigned int)Status, (unsigned int)Information);
}

/* Takes the next answer of the list; FALSE when the handle is not asked */
static
BOOLEAN
ControlNextAnswer(_Inout_ PCSTR *Answers, _Out_writes_(32) PSTR Answer)
{
    ULONG Length = 0;

    while (**Answers == ' ')
        ++*Answers;
    while (**Answers && **Answers != ' ')
        Answer[Length++] = *(*Answers)++;
    Answer[Length] = 0;
    return strcmp(Answer, "-") != 0;
}
