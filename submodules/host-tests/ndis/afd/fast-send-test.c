/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Exercise AFD fast send dispatch, ownership and fallback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <assert.h>
#include <stdint.h>
#include <string.h>

typedef void *PVOID, *PDEVICE_OBJECT;
typedef unsigned int ULONG, UINT;
typedef int BOOLEAN, NTSTATUS, KPROCESSOR_MODE;
typedef struct { NTSTATUS Status; ULONG Information; } IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;
typedef struct { ULONG len; char *buf; } AFD_WSABUF;
typedef struct { AFD_WSABUF *BufferArray; ULONG BufferCount, AfdFlags, TdiFlags; } AFD_RECV_INFO;
typedef struct
{
    struct { ULONG State; } SharedData;
    ULONG Flags, PollState;
    NTSTATUS PollStatus[8];
    BOOLEAN CleanedUp, SendClosed;
    struct { ULONG Size, BytesUsed; char *Window; } Send;
    struct { void *InFlightRequest; } SendIrp;
    int PendingIrpList[3];
} AFD_FCB, *PAFD_FCB;
typedef struct { PAFD_FCB FsContext; } FILE_OBJECT, *PFILE_OBJECT;
typedef BOOLEAN FAST_IO_DEVICE_CONTROL(PFILE_OBJECT, BOOLEAN, PVOID, ULONG, PVOID, ULONG, ULONG,
                                       PIO_STATUS_BLOCK, PDEVICE_OBJECT);

#define NTAPI
#define UCHAR unsigned char
#define _In_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define FALSE 0
#define TRUE 1
#define KernelMode 0
#define UserMode 1
#define ExGetPreviousMode() UserMode
#define AfdIs32bitCaller(mode) FALSE
#define AFD_ENDPOINT_CONNECTIONLESS 1
#define SOCKET_STATE_CONNECTED 3
#define FUNCTION_SEND 2
#define AFD_EVENT_SEND 4
#define AFD_EVENT_CLOSE 32
#define AFD_EVENT_ABORT 16
#define AFD_IMMEDIATE 4
#define FD_WRITE_BIT 1
#define STATUS_SUCCESS 0
#define IOCTL_AFD_RECV 1
#define IOCTL_AFD_SEND 2
#define NT_SUCCESS(s) ((s) >= 0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define _SEH2_TRY if (1)
#define _SEH2_EXCEPT(e) else
#define _SEH2_END
#define ASSERT assert
#define ProbeForRead(p,n,a) assert((p) && (n))
#define RtlCopyMemory memcpy
#define IsListEmpty(l) (!*(l))
#define AfdFastConnectedSocketReadData(f,b,l,s) FALSE
#define PollReeval(d,f) (++Polls)

static int Locked, Polls, Sent, Fail, Cleared;
static BOOLEAN SocketAcquireStateLock(PAFD_FCB Fcb)
{
    assert(Fcb && !Locked);
    return Locked = TRUE;
}
static void SocketStateUnlock(PAFD_FCB Fcb)
{
    assert(Fcb && Locked);
    Locked = FALSE;
}
static BOOLEAN AfdCaptureStreamRequest(PVOID Input, ULONG Length, KPROCESSOR_MODE Mode, BOOLEAN Wow, AFD_RECV_INFO *Request)
{
    assert(Mode == UserMode && !Wow);
    if (!Input || Length < sizeof(*Request))
        return FALSE;
    memcpy(Request, Input, sizeof(*Request));
    return TRUE;
}
static void AfdReadUserWsaBuf(AFD_WSABUF *Array, UINT Index, KPROCESSOR_MODE Mode, BOOLEAN Wow, AFD_WSABUF *Buffer)
{
    assert(Mode == UserMode && !Wow && Index == 0);
    *Buffer = Array[Index];
}
static NTSTATUS AfdStartBufferedSend(PAFD_FCB Fcb)
{
    assert(Locked && Fcb->Send.BytesUsed && !Fcb->SendIrp.InFlightRequest);
    Sent++;
    return Fail ? -1 : 0;
}
static void AfdFailSendQueue(PAFD_FCB Fcb, NTSTATUS Status)
{
    assert(Locked && Status == -1);
    Fcb->Send.BytesUsed = 0;
    Cleared++;
}

#define STATUS_INVALID_USER_BUFFER (-2)
#include "fast-write.h"
#include "fast-send.h"

static BOOLEAN Write(PAFD_FCB Fcb, AFD_RECV_INFO *Request, PIO_STATUS_BLOCK Iosb)
{
    FILE_OBJECT File = { Fcb };
    BOOLEAN Done = AfdFastIoDeviceControl(&File, TRUE, Request, sizeof(*Request), NULL, 0, IOCTL_AFD_SEND, Iosb, NULL);
    assert(!Locked);
    return Done;
}

int main(void)
{
    char Buffer[16] = {0};
    AFD_FCB Fcb = {0};
    AFD_WSABUF Data = {4, "abcd"};
    AFD_RECV_INFO Request = {&Data, 1, AFD_IMMEDIATE, 0};
    IO_STATUS_BLOCK Iosb = {-2, 999};

    Fcb.SharedData.State = SOCKET_STATE_CONNECTED;
    Fcb.Send.Window = Buffer;
    Fcb.Send.Size = 8;
    assert(Write(&Fcb, &Request, &Iosb));
    assert(Sent == 1 && Polls == 1 && !Cleared && Iosb.Status == 0 && Iosb.Information == 4);
    assert(Fcb.Send.BytesUsed == 4 && !memcmp(Buffer, "abcd", 4));
    Fcb.SendIrp.InFlightRequest = &Fcb;
    Data.buf = "efgh";
    Request.AfdFlags = 0;
    assert(Write(&Fcb, &Request, &Iosb));
    assert(!(Fcb.PollState & AFD_EVENT_SEND) && Fcb.Send.BytesUsed == 8);
    assert(!memcmp(Buffer, "abcdefgh", 8) && Sent == 1);
    Iosb.Information = 999;
    assert(!Write(&Fcb, &Request, &Iosb));
    Fcb.SendIrp.InFlightRequest = NULL;
    Fcb.Send.BytesUsed = 0;
#define Reject(Field, Value) do { (Field) = (Value); assert(!Write(&Fcb, &Request, &Iosb)); (Field) = 0; } while (0)
    Reject(Fcb.SendClosed, 1);
    Reject(Fcb.CleanedUp, 1);
    Reject(Fcb.PendingIrpList[FUNCTION_SEND], 1);
    Reject(Fcb.PollState, AFD_EVENT_ABORT);
    Reject(Fcb.PollState, AFD_EVENT_CLOSE);
    Reject(Fcb.Flags, AFD_ENDPOINT_CONNECTIONLESS);
    Reject(Request.TdiFlags, 0x20);
    Reject(Request.AfdFlags, 0x2);
    Reject(Data.len, 9);
    assert(!Write(&Fcb, &Request, &Iosb));
    Data.len = 4;
    Reject(Request.BufferCount, 2);
    assert(!Write(&Fcb, &Request, &Iosb));
    Request.BufferCount = 1;
    assert(!Fcb.Send.BytesUsed && Iosb.Information == 999 && Sent == 1);
    assert(!memcmp(Buffer, "abcdefgh", 8));
    Fail = 1;
    assert(Write(&Fcb, &Request, &Iosb));
    assert(Sent == 2 && Cleared == 1 && !Fcb.Send.BytesUsed);
    assert(Iosb.Status == -1 && Iosb.Information == 0);
    return 0;
}
