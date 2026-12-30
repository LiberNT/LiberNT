/*
 * PROJECT:     LiberNT host-native network tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check send-window replacement and retention of pending data
 * COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>
 */
#include "afd.h"
#include <assert.h>
#include <stdlib.h>

static int Outstanding, FailAllocation;
static int LastPool, FailResident;
static PCHAR TransportWindow;

void *Allocate(int Pool, size_t Size)
{
    LastPool = Pool;
    if (FailAllocation || (FailResident && Pool == NonPagedPoolNx)) return NULL;
    PCHAR Pointer = malloc(Size);
    assert(Pointer != NULL);
    ++Outstanding;
    return Pointer;
}

void Release(void *Pointer)
{
    assert(Pointer && (PCHAR)Pointer + SYSTEM_CACHE_ALIGNMENT_SIZE != TransportWindow);
    --Outstanding;
    free(Pointer);
}

static void CheckResidentLimit(void)
{
    PCHAR Buffers[17], Extra;
    ULONG i, Resident = 0;

    assert(!AfdAllocateWindow(0));
    assert(!AfdAllocateWindow(UINT32_MAX));
    FailResident = 1;
    Extra = AfdAllocateWindow(65536);
    assert(Extra && !AfdWindowResident(Extra) && LastPool == PagedPool);
    AfdFreeWindow(Extra);
    FailResident = 0;
    for (i = 0; i < 17; ++i)
    {
        Buffers[i] = AfdAllocateWindow(2 * 1024 * 1024 - SYSTEM_CACHE_ALIGNMENT_SIZE);
        assert(Buffers[i]);
        Resident += AfdWindowResident(Buffers[i]);
    }
    assert(Resident == 16 && !AfdWindowResident(Buffers[16]));
    AfdFreeWindow(Buffers[0]);
    Buffers[0] = AfdAllocateWindow(2 * 1024 * 1024 - SYSTEM_CACHE_ALIGNMENT_SIZE);
    assert(Buffers[0] && AfdWindowResident(Buffers[0]));
    for (i = 0; i < 17; ++i)
        AfdFreeWindow(Buffers[i]);
    assert(Outstanding == 0);
}

int main(void)
{
    AFD_FCB Fcb = {0};
    assert(AfdSetSendWindowSize(&Fcb, 32) == STATUS_SUCCESS);
    for (ULONG i = 0; i < 48; ++i)
        Fcb.Send.Window[i] = (char)i;
    Fcb.Send.BytesUsed = 48;
    Fcb.SendIrp.InFlightRequest = &Fcb;
    TransportWindow = Fcb.Send.Window;

    assert(AfdSetSendWindowSize(&Fcb, 8) == STATUS_SUCCESS);
    assert(Fcb.Send.Window == TransportWindow && Fcb.PendingSendWindowSize == 8);
    assert(AfdSetSendWindowSize(&Fcb, 16) == STATUS_SUCCESS);
    assert(Fcb.Send.Window == TransportWindow && Fcb.PendingSendWindowSize == 16);
    assert(Outstanding == 2);
    FailAllocation = 1;
    assert(AfdSetSendWindowSize(&Fcb, 24) == STATUS_NO_MEMORY);
    assert(Fcb.PendingSendWindowSize == 16 && Fcb.Send.BytesUsed == 48);
    FailAllocation = 0;
    assert(AfdSetSendWindowSize(&Fcb, 32) == STATUS_SUCCESS);
    assert(!Fcb.PendingSendWindow && Outstanding == 1);
    assert(AfdSetSendWindowSize(&Fcb, 8) == STATUS_SUCCESS);

    TransportWindow = NULL;
    Fcb.SendIrp.InFlightRequest = NULL;
    AfdApplySendWindow(&Fcb);
    assert(Fcb.Send.Size == 32 && Fcb.Send.BytesUsed == 48);
    memmove(Fcb.Send.Window, Fcb.Send.Window + 32, 16);
    Fcb.Send.BytesUsed = 16;
    AfdApplySendWindow(&Fcb);
    assert(Fcb.Send.Size == 8 && Fcb.Send.BytesUsed == 16 && !Fcb.PendingSendWindow);
    for (ULONG i = 0; i < 16; ++i)
        assert(Fcb.Send.Window[i] == (char)(32 + i));
    assert(AfdSetSendWindowSize(&Fcb, 128) == STATUS_SUCCESS);
    assert(Fcb.Send.Size == 128 && Fcb.Send.BytesUsed == 16);
    Fcb.Flags = AFD_ENDPOINT_CONNECTIONLESS;
    assert(AfdSetSendWindowSize(&Fcb, 1024 * 1024) == STATUS_SUCCESS);
    assert(LastPool == NonPagedPoolNx);
    assert(Fcb.Send.Size == 128 && Outstanding == 1);
    Fcb.Flags = 0;
    assert(AfdSetSendWindowSize(&Fcb, UINT32_MAX) == STATUS_SUCCESS);
    assert(Fcb.Send.Size == 128 && Outstanding == 1);
    Fcb.SendIrp.InFlightRequest = &Fcb;
    TransportWindow = Fcb.Send.Window;
    assert(AfdSetSendWindowSize(&Fcb, 1024 * 1024) == STATUS_SUCCESS);
    assert(Fcb.Send.Window == TransportWindow && Fcb.PendingSendWindowSize == 1024 * 1024);
    TransportWindow = NULL;
    Fcb.SendIrp.InFlightRequest = NULL;
    AfdApplySendWindow(&Fcb);
    assert(Fcb.Send.Size == 1024 * 1024 && Outstanding == 1);
    for (ULONG i = 0; i < 16; ++i)
        assert(Fcb.Send.Window[i] == (char)(32 + i));
    AfdFreeWindow(Fcb.Send.Window);
    assert(Outstanding == 0);
    CheckResidentLimit();
    return 0;
}
