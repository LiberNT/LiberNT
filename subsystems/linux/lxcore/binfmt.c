/*
 * PROJECT:     LiberNT Linux subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Per-instance WSL interpreter controls and process eligibility
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "lxcore.h"
#include "../include/lxinterop.h"
#include <debug.h>

LX_FORMAT
LxFormatSnapshot(PLX_INSTANCE Instance)
{
    LX_FORMAT Format;

    ExAcquireFastMutex(&Instance->Lock);
    Format = Instance->Format;
    ExReleaseFastMutex(&Instance->Lock);
    return Format;
}

BOOLEAN
LxInteropAllowed(PLX_THREAD Thread, PSTR *Directory)
{
    PLX_PROCESS Process = Thread->Process;
    PLX_NS *Initial = Process->Instance->RootNs;
    PLX_FS_STATE Fs;
    PCSTR Root;
    BOOLEAN Allowed;

    ExAcquireFastMutex(&Process->Lock);
    Fs = Thread->Fs;
    if (Fs)
        ExAcquireFastMutex(&Fs->Lock);
    Root = Fs ? Fs->Root : Process->Root;
    Allowed = LxAllowed(LxProcessNs(Process, LxNsMnt) == Initial[LxNsMnt],
                        Process->PidNs == Initial[LxNsPid] && LxProcessNs(Process, LxNsPid) == Initial[LxNsPid],
                        LxCredUserNs(Process) == Initial[LxNsUser] && LxProcessNs(Process, LxNsUser) == Initial[LxNsUser],
                        !Root || !strcmp(Root, "/"), Thread->SeccompMode, Thread->NoNewPrivs);
    if (Directory)
        *Directory = Allowed ? LxStrDup(Fs ? Fs->Cwd : Process->Cwd) : NULL;
    if (Fs)
        ExReleaseFastMutex(&Fs->Lock);
    ExReleaseFastMutex(&Process->Lock);
    return Allowed;
}

LONG
LxFormatWrite(PLX_FILE File, PCSTR Data, ULONG Length)
{
    PLX_THREAD Thread = LxCurrentThread();
    PLX_INSTANCE Instance;
    ULONG Index = (ULONG)(ULONG_PTR)File->HandlerContext;
    LONG Result = 0;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Thread || !LxInteropAllowed(Thread, NULL) || !LxCapable(Thread->Process, LX_CAP_SYS_ADMIN))
        return -LX_EPERM;
    Instance = Thread->Process->Instance;
    if (!File->Mount || File->Mount->Instance != Instance || !(Instance->InteropFlags & LX_ENABLE_INTEROP))
        return -LX_EPERM;
    ExAcquireFastMutex(&Instance->Lock);
    ASSERT(Index <= LxFormatEntry);
    if (Index == LxFormatRegister)
    {
        if (Instance->Format.Registered)
            Result = -LX_EEXIST;
        else if (!LxRegister(&Instance->Format, Data, Length))
            Result = -LX_EINVAL;
    }
    else if (!LxControl(&Instance->Format, Index == LxFormatStatus, Data, Length))
        Result = -LX_EINVAL;
    ExReleaseFastMutex(&Instance->Lock);
    return Result;
}
