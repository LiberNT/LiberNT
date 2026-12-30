/*
 * PROJECT:     LiberNT host-native network tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interleave a seek with each file-backed send path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef int NTSTATUS, OBJECT_ATTRIBUTES;
typedef unsigned int ULONG, *PULONG;
typedef uintptr_t ULONG_PTR, *PULONG_PTR;
typedef void *PVOID, *HANDLE;
typedef unsigned char *PUCHAR;
typedef struct { int64_t QuadPart; } LARGE_INTEGER;
typedef struct { ULONG Flags; LARGE_INTEGER CurrentByteOffset; } FILE_OBJECT;
typedef struct { NTSTATUS Status; ULONG Information; } IO_STATUS_BLOCK;
typedef struct { FILE_OBJECT *FileObject; LARGE_INTEGER Offset; ULONG WriteLength, PacketLength; }
    CONTEXT, *PAFD_TRANSMIT_CONTEXT;
typedef struct { FILE_OBJECT *FileObject; LARGE_INTEGER FileOffset; ULONG Length; }
    ELEMENT, *PAFD_TRANSMIT_PKT_ELEMENT;

#define ASSERT assert
#define KeGetCurrentIrql() 0
#define PASSIVE_LEVEL 0
#define FO_SYNCHRONOUS_IO 2
#define STATUS_SUCCESS 0
#define STATUS_PENDING 1
#define STATUS_END_OF_FILE (-1)
#define STATUS_BUFFER_TOO_SMALL (-2)
#define STATUS_INSUFFICIENT_RESOURCES (-3)
#define NT_SUCCESS(s) ((s) >= 0)
#define ExAllocatePoolWithTag(p,n,t) malloc(n)
#define ExFreePoolWithTag(p,t) free(p)
#define ObOpenObjectByPointer(f,a,b,c,d,e,h) (*(h) = (f), STATUS_SUCCESS)
#define InitializeObjectAttributes(a,...) ((void)(a))
#define ZwCreateEvent(h,...) (*(h) = NULL, STATUS_SUCCESS)
#define ZwClearEvent(h) ((void)(h))
#define ZwClose(h) ((void)(h))
#define ZwWaitForSingleObject(...) abort()
#define AfdTransmitSend(c,b,n,t) (*(t) += (n), STATUS_SUCCESS)

static ULONG Reads;

static NTSTATUS
Read(FILE_OBJECT *File, IO_STATUS_BLOCK *Io, void *Buffer, ULONG Length,
     LARGE_INTEGER *Offset, int Preserve)
{
    assert(Length && Offset->QuadPart == 10 + Reads);
    *(unsigned char *)Buffer = (unsigned char)Reads;
    Io->Information = 1;
    if (!Preserve)
        File->CurrentByteOffset.QuadPart = Offset->QuadPart + 1;
    /* The other handle seeks immediately after the first read releases the lock. */
    if (++Reads == 1)
        File->CurrentByteOffset.QuadPart = 12345;
    return STATUS_SUCCESS;
}

#define ZwReadFile(f,e,a,b,i,p,n,o,k) Read(f,i,p,n,o,0)
#define LntReadFileAt(f,e,i,p,n,o) Read(f,i,p,n,o,1)
#include "afd_position.h"

int main(void)
{
    FILE_OBJECT File = { FO_SYNCHRONOUS_IO, { 7 } };
    CONTEXT Context = { &File, { 10 }, 2, 1 };
    ELEMENT Element = { &File, { 10 }, 2 };
    unsigned char Buffer[2];
    unsigned Failed = 0;
    for (unsigned Path = 0; Path < 3; Path++)
    {
        ULONG_PTR Total = 0;
        ULONG Position = 0;
        File.CurrentByteOffset.QuadPart = 7;
        Reads = 0;
        if (Path == 0)
            assert(AfdTransmitFileData(&Context, &Total) == STATUS_SUCCESS);
        else if (Path == 1)
            assert(AfdTransmitPktFileData(&Context, &Element, &Total) == STATUS_SUCCESS);
        else
        {
            assert(AfdTransmitPktFileIntoBuffer(&Context, &Element, Buffer, 2, &Position) == STATUS_SUCCESS);
            assert(Buffer[0] == 0 && Buffer[1] == 1);
        }
        assert(Reads == 2 && Total + Position == 2);
        printf("path %u position %lld expected 12345\n", Path, (long long)File.CurrentByteOffset.QuadPart);
        Failed += File.CurrentByteOffset.QuadPart != 12345;
    }
    return Failed;
}
