/*
 * PROJECT:     LiberNT host-native network tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify completion byte counts when a datagram send fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef uintptr_t ULONG_PTR, *PULONG_PTR;
typedef void VOID, *PVOID;
typedef unsigned char BOOLEAN, *PUCHAR;
typedef struct { ULONG Flags; } AFD_FCB, *PAFD_FCB;
typedef struct { PAFD_FCB FsContext; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; } IRP, *PIRP;
typedef struct { ULONG Flags, Length; PVOID CapturedBuffer; } ELEMENT, *PAFD_TRANSMIT_PKT_ELEMENT;
typedef struct
{
    PIRP Irp;
    PFILE_OBJECT SocketObject;
    ULONG References, ElementCount, Flags;
    ELEMENT *Elements;
    struct { PVOID buf; ULONG len; } SendBuffer;
    struct { PVOID BufferArray; ULONG BufferCount, AfdFlags, TdiFlags; } SendInfo;
    struct { ULONG DisconnectType; struct { int64_t QuadPart; } Timeout; } DisconnectInfo;
} CONTEXT, *PAFD_TRANSMIT_CONTEXT;

#define NTAPI
#define ASSERT assert
#define NT_SUCCESS(Status) ((Status) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL (-1)
#define STATUS_BUFFER_TOO_SMALL (-2)
#define STATUS_INSUFFICIENT_RESOURCES (-3)
#define AFD_ENDPOINT_CONNECTIONLESS 1
#define AFD_TRANSMIT_PACKET_LENGTH 65536
#define AFD_TP_ELEMENT_MEMORY 1
#define AFD_TP_ELEMENT_EOP 4
#define AFD_TF_DISCONNECT 1
#define AFD_DISCONNECT_SEND 1
#define AFD_OVERLAPPED 1
#define IOCTL_AFD_SEND 1
#define IOCTL_AFD_DISCONNECT 2
#define PASSIVE_LEVEL 0
#define KeGetCurrentIrql() PASSIVE_LEVEL
#define RtlCopyMemory memcpy
#define ExAllocatePoolWithTag(Pool, Size, Tag) malloc(Size)
#define ExFreePoolWithTag(Buffer, Tag) free(Buffer)
#define AfdTransmitPktFileData(...) (abort(), STATUS_UNSUCCESSFUL)
#define AfdTransmitPktFileIntoBuffer(...) (abort(), STATUS_UNSUCCESSFUL)
#define AfdReleaseTransmitPackets(Context) ((void)0)
#define AfdStopTransmitCancel(Context) ((void)0)
#define AfdDereferenceTransmit(Context) ((void)0)
#define ObDereferenceObject(Object) ((void)0)
#define PsTerminateSystemThread(Status) ((void)0)
#define IoCompleteRequest(Irp, Boost) (++Completions)

static unsigned Attempts, FailAt, Completions;

static NTSTATUS
AfdTransmitCall(CONTEXT *Context, ULONG Code, PVOID Info, ULONG Size, PULONG_PTR Sent)
{
    assert(Code == IOCTL_AFD_SEND);
    assert(Info == &Context->SendInfo && Size == sizeof(Context->SendInfo));
    *Sent = 0;
    if (++Attempts == FailAt)
        return STATUS_UNSUCCESSFUL;
    *Sent = Context->SendBuffer.len;
    return STATUS_SUCCESS;
}

#include "afd_packets.h"

static int
CheckCompletion(unsigned Fail, ULONG_PTR Expected)
{
    AFD_FCB Fcb = {AFD_ENDPOINT_CONNECTIONLESS};
    FILE_OBJECT Socket = {&Fcb};
    IRP Irp = {0};
    ELEMENT Elements[] = {
        {AFD_TP_ELEMENT_MEMORY | AFD_TP_ELEMENT_EOP, 3, "abc"},
        {AFD_TP_ELEMENT_MEMORY, 2, "de"}
    };
    CONTEXT Context = {0};

    Context.Irp = &Irp;
    Context.SocketObject = &Socket;
    Context.References = 1;
    Context.Elements = Elements;
    Context.ElementCount = 2;
    Attempts = Completions = 0;
    FailAt = Fail;
    AfdTransmitPacketsThread(&Context);
    assert(Completions == 1 && Attempts == (Fail ? Fail : 2));
    assert(Irp.IoStatus.Status == (Fail ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS));
    printf("failed send %u, completed %zu bytes, expected %zu\n",
           Fail, (size_t)Irp.IoStatus.Information, (size_t)Expected);
    return Irp.IoStatus.Information != Expected;
}

int main(void)
{
    int Failures = CheckCompletion(0, 5);
    Failures += CheckCompletion(1, 0);
    Failures += CheckCompletion(2, 3);
    return Failures != 0;
}
