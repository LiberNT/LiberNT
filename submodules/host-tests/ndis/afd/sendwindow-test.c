/*
 * PROJECT:     LiberNT host-native network tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check send-window replacement and retention of pending data
 * COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>
 */
#include "drivers/network/afd/afd/sendwindow.c"
#include <hostrt.h>

DWORD DebugTraceLevel = MIN_TRACE;
static LONG Outstanding;
static BOOLEAN FailAllocation, FailResident;
static POOL_TYPE LastPool;
static PCHAR TransportWindow;

PVOID NTAPI
ExAllocatePoolWithTag(POOL_TYPE Pool, SIZE_T Size, ULONG Tag)
{
    LastPool = Pool;
    if (FailAllocation || (FailResident && Pool == NonPagedPoolNx))
        return NULL;
    Outstanding++;
    return malloc(Size);
}

VOID NTAPI
ExFreePoolWithTag(PVOID Pointer, ULONG Tag)
{
    HOST_CHECK(Pointer && (PCHAR)Pointer + SYSTEM_CACHE_ALIGNMENT_SIZE != TransportWindow);
    Outstanding--;
    free(Pointer);
}

static void CheckResidentLimit(void)
{
    PCHAR Buffers[17], Extra;
    ULONG i, Resident = 0;

    HOST_CHECK(!AfdAllocateWindow(0));
    HOST_CHECK(!AfdAllocateWindow(MAXULONG));
    FailResident = TRUE;
    Extra = AfdAllocateWindow(65536);
    HOST_CHECK(Extra && !AfdWindowResident(Extra) && LastPool == PagedPool);
    AfdFreeWindow(Extra);
    FailResident = FALSE;
    for (i = 0; i < 17; ++i)
    {
        Buffers[i] = AfdAllocateWindow(2 * 1024 * 1024 - SYSTEM_CACHE_ALIGNMENT_SIZE);
        HOST_CHECK(Buffers[i]);
        Resident += AfdWindowResident(Buffers[i]);
    }
    HOST_CHECK(Resident == 16 && !AfdWindowResident(Buffers[16]));
    AfdFreeWindow(Buffers[0]);
    Buffers[0] = AfdAllocateWindow(2 * 1024 * 1024 - SYSTEM_CACHE_ALIGNMENT_SIZE);
    HOST_CHECK(Buffers[0] && AfdWindowResident(Buffers[0]));
    for (i = 0; i < 17; ++i)
        AfdFreeWindow(Buffers[i]);
    HOST_CHECK(Outstanding == 0);
}

int main(void)
{
    static AFD_FCB Fcb;
    HOST_CHECK(AfdSetSendWindowSize(&Fcb, 32) == STATUS_SUCCESS);
    for (ULONG i = 0; i < 48; ++i)
        Fcb.Send.Window[i] = (char)i;
    Fcb.Send.BytesUsed = 48;
    Fcb.SendIrp.InFlightRequest = (PIRP)&Fcb;
    TransportWindow = Fcb.Send.Window;

    HOST_CHECK(AfdSetSendWindowSize(&Fcb, 8) == STATUS_SUCCESS);
    HOST_CHECK(Fcb.Send.Window == TransportWindow && Fcb.PendingSendWindowSize == 8);
    HOST_CHECK(AfdSetSendWindowSize(&Fcb, 16) == STATUS_SUCCESS);
    HOST_CHECK(Fcb.Send.Window == TransportWindow && Fcb.PendingSendWindowSize == 16);
    HOST_CHECK(Outstanding == 2);
    FailAllocation = TRUE;
    HOST_CHECK(AfdSetSendWindowSize(&Fcb, 24) == STATUS_NO_MEMORY);
    HOST_CHECK(Fcb.PendingSendWindowSize == 16 && Fcb.Send.BytesUsed == 48);
    FailAllocation = FALSE;
    HOST_CHECK(AfdSetSendWindowSize(&Fcb, 32) == STATUS_SUCCESS);
    HOST_CHECK(!Fcb.PendingSendWindow && Outstanding == 1);
    HOST_CHECK(AfdSetSendWindowSize(&Fcb, 8) == STATUS_SUCCESS);

    TransportWindow = NULL;
    Fcb.SendIrp.InFlightRequest = NULL;
    AfdApplySendWindow(&Fcb);
    HOST_CHECK(Fcb.Send.Size == 32 && Fcb.Send.BytesUsed == 48);
    memmove(Fcb.Send.Window, Fcb.Send.Window + 32, 16);
    Fcb.Send.BytesUsed = 16;
    AfdApplySendWindow(&Fcb);
    HOST_CHECK(Fcb.Send.Size == 8 && Fcb.Send.BytesUsed == 16 && !Fcb.PendingSendWindow);
    for (ULONG i = 0; i < 16; ++i)
        HOST_CHECK(Fcb.Send.Window[i] == (char)(32 + i));
    HOST_CHECK(AfdSetSendWindowSize(&Fcb, 128) == STATUS_SUCCESS);
    HOST_CHECK(Fcb.Send.Size == 128 && Fcb.Send.BytesUsed == 16);
    Fcb.Flags = AFD_ENDPOINT_CONNECTIONLESS;
    HOST_CHECK(AfdSetSendWindowSize(&Fcb, 1024 * 1024) == STATUS_SUCCESS);
    HOST_CHECK(LastPool == NonPagedPoolNx);
    HOST_CHECK(Fcb.Send.Size == 128 && Outstanding == 1);
    Fcb.Flags = 0;
    HOST_CHECK(AfdSetSendWindowSize(&Fcb, MAXULONG) == STATUS_SUCCESS);
    HOST_CHECK(Fcb.Send.Size == 128 && Outstanding == 1);
    Fcb.SendIrp.InFlightRequest = (PIRP)&Fcb;
    TransportWindow = Fcb.Send.Window;
    HOST_CHECK(AfdSetSendWindowSize(&Fcb, 1024 * 1024) == STATUS_SUCCESS);
    HOST_CHECK(Fcb.Send.Window == TransportWindow && Fcb.PendingSendWindowSize == 1024 * 1024);
    TransportWindow = NULL;
    Fcb.SendIrp.InFlightRequest = NULL;
    AfdApplySendWindow(&Fcb);
    HOST_CHECK(Fcb.Send.Size == 1024 * 1024 && Outstanding == 1);
    for (ULONG i = 0; i < 16; ++i)
        HOST_CHECK(Fcb.Send.Window[i] == (char)(32 + i));
    AfdFreeWindow(Fcb.Send.Window);
    HOST_CHECK(Outstanding == 0);
    CheckResidentLimit();
    return HOST_CHECK_DONE();
}
