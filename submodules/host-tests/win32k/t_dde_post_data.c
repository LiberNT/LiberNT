/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A posted DDE message takes its data from user memory and fails when that cannot be read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/dde.c"
#include <hostrt.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static PROCESSINFO Sender, Receiver;
static THREADINFO SenderThread, ReceiverThread;
static WND Source, Target;
static PVOID Data, Unreadable;
static int DataSize;
static HGDIOBJ Moved;

PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID)
{
    return &SenderThread;
}

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID)
{
    return &Sender;
}

PWND FASTCALL UserGetWindowObject(HWND hWnd)
{
    return &Source;
}

PVOID FASTCALL IntCbAllocateMemory(ULONG Size)
{
    return calloc(1, Size);
}

VOID FASTCALL IntCbFreeMemory(PVOID Memory)
{
    free(Memory);
}

VOID FASTCALL UserEnterCo(VOID)
{
}

VOID FASTCALL UserLeaveCo(VOID)
{
}

NTSTATUS NTAPI KeUserModeCallback(ULONG Index, PVOID Argument, ULONG ArgumentLength, PVOID *Result, PULONG ResultLength)
{
    *Result = Argument;
    *ResultLength = ArgumentLength;
    return STATUS_SUCCESS;
}

NTSTATUS FASTCALL IntCaptureCallbackResult(PVOID Destination, PVOID ResultPointer, SIZE_T Length)
{
    PDDEPOSTGET_CALLBACK_ARGUMENTS Common = Destination;

    Common->pvData = Data;
    Common->size = DataSize;
    return STATUS_SUCCESS;
}

NTSTATUS _MmCopyFromCaller(PVOID Destination, PVOID Address, UINT Size)
{
    if (Address == Unreadable)
        return STATUS_ACCESS_VIOLATION;
    memcpy(Destination, Address, Size);
    return STATUS_SUCCESS;
}

BOOL NTAPI GreSetObjectOwner(HGDIOBJ Object, ULONG Owner)
{
    Moved = Object;
    return TRUE;
}

static BOOL Post(UINT Message, PVOID Buffer, int Size, PDDE_DATA *Packet)
{
    LPARAM lParam = 1;
    LONG_PTR Extra = 0;
    BOOL Result;

    Data = Buffer;
    DataSize = Size;
    Moved = NULL;
    Result = IntDdePostMessageHook(&Target, Message, 1, &lParam, &Extra);
    *Packet = (PDDE_DATA)Extra;
    return Result;
}

static void Free(PDDE_DATA Packet)
{
    if (Packet && Packet->pvBuffer)
        ExFreePoolWithTag(Packet->pvBuffer, USERTAG_DDE);
    if (Packet)
        ExFreePoolWithTag(Packet, USERTAG_DDE5);
}

int main(void)
{
    static const UINT Messages[] = { WM_DDE_POKE, WM_DDE_DATA, WM_DDE_EXECUTE, WM_DDE_ADVISE };
    HGDIOBJ Bitmap = (HGDIOBJ)(ULONG_PTR)0x1234;
    BYTE *Block = malloc(sizeof(DDEPOKE) + sizeof(HGDIOBJ));
    PDDE_DATA Packet;
    ULONG i;

    Unreadable = mmap(NULL, getpagesize(), PROT_NONE, MAP_ANON | MAP_PRIVATE, -1, 0);
    SenderThread.ppi = &Sender;
    ReceiverThread.ppi = &Receiver;
    Target.head.pti = &ReceiverThread;

    memset(Block, 0, sizeof(DDEPOKE) + sizeof(HGDIOBJ));
    ((DDEPOKE *)Block)->cfFormat = CF_BITMAP;
    memcpy(((DDEPOKE *)Block)->Value, &Bitmap, sizeof(Bitmap));

    for (i = 0; i < RTL_NUMBER_OF(Messages); i++)
    {
        HOST_CHECK_MSG(!Post(Messages[i], Unreadable, 64, &Packet), "message %x: data that cannot be read was posted", Messages[i]);
        HOST_CHECK_MSG(Packet == NULL, "message %x: a packet without data", Messages[i]);
        HOST_CHECK_MSG(!Post(Messages[i], Block, -2, &Packet), "message %x: a negative size was posted", Messages[i]);

        HOST_CHECK_MSG(Post(Messages[i], Block, 2, &Packet), "message %x: two bytes failed", Messages[i]);
        HOST_CHECK_MSG(Packet && Packet->cbSize == 2 && !memcmp(Packet->pvBuffer, Block, 2), "message %x: wrong data", Messages[i]);
        HOST_CHECK_MSG(Moved == NULL, "message %x: two bytes moved an object", Messages[i]);
        Free(Packet);

        HOST_CHECK_MSG(Post(Messages[i], NULL, 0, &Packet), "message %x: no data failed", Messages[i]);
        HOST_CHECK_MSG(Packet && Packet->cbSize == 0 && !Packet->pvBuffer, "message %x: unexpected data", Messages[i]);
        Free(Packet);
    }

    HOST_CHECK_MSG(Post(WM_DDE_POKE, Block, FIELD_OFFSET(DDEPOKE, Value) + sizeof(HGDIOBJ), &Packet), "a bitmap failed");
    HOST_CHECK_MSG(Moved == Bitmap, "the bitmap did not go to the receiver");
    Free(Packet);
    free(Block);
    return HOST_CHECK_DONE();
}
