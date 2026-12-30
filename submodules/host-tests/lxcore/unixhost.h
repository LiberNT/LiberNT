/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A process with local sockets of the Linux subsystem, used by two threads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "subsystems/linux/lxcore/socket.c"
#include "waithost.h"

static LX_INSTANCE Instance;
static LX_NS NetNs;
static LX_PROCESS Process;

NTSTATUS WINAPI
BCryptGenRandom(BCRYPT_ALG_HANDLE Algorithm, PUCHAR Buffer, ULONG Length, ULONG Flags)
{
    memset(Buffer, 0x5A, Length);
    return STATUS_SUCCESS;
}

BOOLEAN
LxInetIsFile(PLX_FILE File)
{
    return FALSE;
}

BOOLEAN
LxNetlinkIsFile(PLX_FILE File)
{
    return FALSE;
}

VOID
LxInstanceReference(PLX_INSTANCE Target)
{
    InterlockedIncrement(&Target->RefCount);
}

VOID
LxInstanceDereference(PLX_INSTANCE Target)
{
    InterlockedDecrement(&Target->RefCount);
}

PSTR
LxStrPrintf(PCSTR Format, ...)
{
    return LxStrDup("socket");
}

PLX_CLIENT
LxCurrentClient(VOID)
{
    return NULL;
}

static void
PrepareProcess(void)
{
    Instance.RefCount = 1;
    NetNs.RefCount = 1;
    Process.Instance = &Instance;
    Process.Ns[LxNsNet] = &NetNs;
    Process.Limits[LX_RLIMIT_NOFILE].Cur = 16;
}
