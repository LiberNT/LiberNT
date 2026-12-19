/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     QDC_ALL_PATHS offers every target of a card to every source of it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "subsystems/win/win32k/user/user32/wine/sysparams.c"

/* The kernel objects of hostrt.h, which user-mode code does not declare */
typedef struct _KDPC *PRKDPC;
typedef struct _KTIMER *PKTIMER;
typedef struct _IRP *PIRP;
#include <hostrt.h>

static const D3DKMT_ADAPTERINFO Cards[2] = { { .hAdapter = 1, .AdapterLuid = { 10, 0 }, .NumOfSources = 4 },
                                             { .hAdapter = 2, .AdapterLuid = { 20, 0 }, .NumOfSources = 1 } };
static const UINT32 Targets[2] = { 20, 1 };
static LONG OpenAdapters;

NTSTATUS APIENTRY D3DKMTEnumAdapters2(const D3DKMT_ENUMADAPTERS2 *Enum)
{
    ((D3DKMT_ENUMADAPTERS2 *)Enum)->NumAdapters = 2;
    if (Enum->pAdapters != NULL)
    {
        memcpy(Enum->pAdapters, Cards, sizeof(Cards));
        OpenAdapters = 2;
    }
    return 0;
}

NTSTATUS APIENTRY D3DKMTCloseAdapter(const D3DKMT_CLOSEADAPTER *Close)
{
    OpenAdapters--;
    return 0;
}

NTSTATUS APIENTRY D3DKMTEscape(const D3DKMT_ESCAPE *Escape)
{
    RXGK_TARGET_ENUM_PACKET *Packet = Escape->pPrivateDriverData;

    if (Escape->Type != (D3DKMT_ESCAPETYPE)RXGK_ESCAPE_TARGET_ENUM || Packet->Index >= Targets[Escape->hAdapter - 1])
        return -1;
    Packet->VidPnTargetId = Packet->Index;
    Packet->Flags = Packet->Index < 2;
    return 0;
}

HANDLE WINAPI GetProcessHeap(VOID) { return &OpenAdapters; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { free(Block); return TRUE; }

static UINT32 CountPaths(const DISPLAYCONFIG_LOCAL_PATH *Paths, UINT32 Total, UINT32 Card, UINT32 Source, UINT32 Target)
{
    UINT32 i, Found = 0;

    for (i = 0; i < Total; i++)
        Found += Paths[i].AdapterId.LowPart == Card && Paths[i].SourceId == Source && Paths[i].TargetId == Target;
    return Found;
}

int main(void)
{
    DISPLAYCONFIG_LOCAL_PATH *Paths = calloc(DISPLAYCONFIG_MAX_ALL_PATHS, sizeof(*Paths));
    UINT32 Total, Source, Target, Free = 0;

    Paths[0].AdapterId.LowPart = Paths[1].AdapterId.LowPart = 10;
    Paths[0].TargetId = 1;
    Paths[1].SourceId = 2;
    Paths[0].Active = Paths[1].Active = TRUE;
    Total = DisplayConfigCollectInactivePaths(Paths, 2, DISPLAYCONFIG_MAX_ALL_PATHS, TRUE);
    HOST_CHECK_MSG(Paths[0].Active && Paths[0].TargetId == 1 && Paths[1].Active && Paths[1].SourceId == 2, "the active paths stay first");
    for (Source = 0; Source < Cards[0].NumOfSources; Source++)
    {
        for (Target = 0; Target < Targets[0]; Target++)
            HOST_CHECK_MSG(CountPaths(Paths, Total, 10, Source, Target) == 1, "source %u, target %u", Source, Target);
    }
    HOST_CHECK_MSG(CountPaths(Paths, Total, 20, 0, 0) == 1, "the second card is listed");
    HOST_CHECK_MSG(Total == Cards[0].NumOfSources * Targets[0] + 1, "%u paths are listed", Total);
    for (Source = 2; Source < Total; Source++)
        HOST_CHECK(!Paths[Source].Active);
    HOST_CHECK(OpenAdapters == 0);

    memset(&Paths[2], 0, (DISPLAYCONFIG_MAX_ALL_PATHS - 2) * sizeof(*Paths));
    Total = DisplayConfigCollectInactivePaths(Paths, 2, DISPLAYCONFIG_MAX_ALL_PATHS, FALSE);
    for (Source = 0; Source < Cards[0].NumOfSources; Source++)
        Free += CountPaths(Paths, Total, 10, Source, 1) + CountPaths(Paths, Total, 10, Source, 0);
    HOST_CHECK_MSG(Free == 2, "SetDisplayConfig still chooses among the targets that are free");
    HOST_CHECK_MSG(DisplayConfigCollectInactivePaths(Paths, 2, 5, TRUE) == 5, "a full list stops");
    HOST_CHECK(OpenAdapters == 0);
    free(Paths);
    return HOST_CHECK_DONE();
}
