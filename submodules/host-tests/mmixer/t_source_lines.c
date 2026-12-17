/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MMixerAddMixerSourceLines checks and frees its node and pin arrays
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/drivers/sound/mmixer/controls.c"
#include <hostrt.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#define NODES 8

static int Outstanding, FailNodeArray, FailPinArray, NodeArrays, PinArrays;
static ULONG PinCount = 2;
static MIXERLINE_EXT DstLine;

static PVOID CountedAlloc(ULONG Size)
{
    Outstanding++;
    return calloc(1, Size);
}

static VOID CountedFree(PVOID Block)
{
    Outstanding--;
    free(Block);
}

static VOID Copy(PVOID Dst, PVOID Src, ULONG Length)
{
    memcpy(Dst, Src, Length);
}

static MIXER_STATUS Control(HANDLE hMixer, ULONG dwIoControlCode, PVOID lpInBuffer, ULONG nInBufferSize, PVOID lpOutBuffer,
                            ULONG nOutBufferSize, PULONG lpBytesReturned)
{
    return MM_STATUS_UNSUCCESSFUL;
}

LPMIXERLINE_EXT MMixerGetSourceMixerLineByLineId(LPMIXER_INFO MixerInfo, DWORD dwLineID)
{
    return &DstLine;
}

MIXER_STATUS MMixerAllocateTopologyNodeArray(IN PMIXER_CONTEXT MixerContext, IN PTOPOLOGY Topology, OUT PULONG *OutPins)
{
    ULONG i;

    if (++NodeArrays == FailNodeArray)
        return MM_STATUS_NO_MEMORY;
    *OutPins = MixerContext->Alloc(NODES * sizeof(ULONG));
    for (i = 0; i < NODES; i++)
        (*OutPins)[i] = MAXULONG;
    return MM_STATUS_SUCCESS;
}

MIXER_STATUS MMixerAllocateTopologyPinArray(IN PMIXER_CONTEXT MixerContext, IN PTOPOLOGY Topology, OUT PULONG *OutPins)
{
    if (++PinArrays == FailPinArray)
        return MM_STATUS_NO_MEMORY;
    *OutPins = MixerContext->Alloc(NODES * sizeof(ULONG));
    return MM_STATUS_SUCCESS;
}

MIXER_STATUS MMixerGetAllUpOrDownstreamNodesFromNodeIndex(IN PMIXER_CONTEXT MixerContext, IN PTOPOLOGY Topology,
                                                          IN ULONG NodeIndex, IN ULONG bUpStream, OUT PULONG OutNodesCount,
                                                          OUT PULONG OutNodes)
{
    ULONG i;

    for (i = 0; i < 3; i++)
        OutNodes[(*OutNodesCount)++] = i + 1;
    return MM_STATUS_SUCCESS;
}

VOID MMixerGetAllUpOrDownstreamPinsFromNodeIndex(IN PMIXER_CONTEXT MixerContext, IN PTOPOLOGY Topology, IN ULONG NodeIndex,
                                                 IN ULONG bUpStream, OUT PULONG OutPinsCount, OUT PULONG OutPins)
{
    ULONG i;

    for (i = 0; i < PinCount; i++)
        OutPins[(*OutPinsCount)++] = i + 10;
}

MIXER_STATUS MMixerIsNodeConnectedToPin(IN PMIXER_CONTEXT MixerContext, IN PTOPOLOGY Topology, IN ULONG NodeIndex,
                                        IN ULONG PinId, IN ULONG bUpStream, OUT PULONG bConnected)
{
    /* No node joins a pin, so no source line is built and only the arrays are left to free */
    *bConnected = FALSE;
    return MM_STATUS_SUCCESS;
}

static int Child(int Case)
{
    MIXER_CONTEXT Context;
    MIXER_INFO Info;
    TOPOLOGY Topology;
    MIXER_STATUS Status;

    RtlZeroMemory(&Context, sizeof(Context));
    RtlZeroMemory(&Info, sizeof(Info));
    RtlZeroMemory(&Topology, sizeof(Topology));
    Context.Alloc = CountedAlloc;
    Context.Free = CountedFree;
    Context.Copy = Copy;
    Context.Control = Control;
    InitializeListHead(&Info.LineList);
    if (Case == 0)
        FailNodeArray = 2;
    else if (Case == 1)
        FailPinArray = 1;
    else if (Case == 3)
        PinCount = 0;
    Status = MMixerAddMixerSourceLines(&Context, &Info, NULL, &Topology, 1, 5);
    if (Case <= 1)
        return Status == MM_STATUS_NO_MEMORY && Outstanding == 0 ? 0 : 2;
    return Status == MM_STATUS_SUCCESS && Outstanding == 0 ? 0 : 3;
}

int main(void)
{
    static const char *What[] =
    {
        "a node array that could not be allocated was used",
        "the node arrays were not freed when the pin array could not be allocated",
        "the node and pin arrays were not freed after the source lines were looked for",
        "a line terminator with no pin upstream was not handled",
    };
    int Case;

    for (Case = 0; Case < 4; Case++)
    {
        pid_t Pid = fork();
        int Status;

        if (!Pid)
            _exit(Child(Case));
        waitpid(Pid, &Status, 0);
        HOST_CHECK_MSG(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, "%s", What[Case]);
    }
    return HOST_CHECK_DONE();
}
