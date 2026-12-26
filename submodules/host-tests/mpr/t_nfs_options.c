/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the size of the connection buffer of the NFS network provider
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windef.h>
#include <winbase.h>
#include <winnetwk.h>
#include <hostcheck.h>

#include "dll/np/nfs/options.c"

static SIZE_T Allocated;

HLOCAL WINAPI LocalAlloc(UINT Flags, SIZE_T Bytes)
{
    HOST_CHECK(Flags == LMEM_ZEROINIT);
    Allocated = Bytes;
    return calloc(1, Bytes);
}

HLOCAL WINAPI LocalFree(HLOCAL Memory)
{
    free(Memory);
    return NULL;
}

int
main(void)
{
    union
    {
        MOUNT_OPTION_BUFFER Options;
        BYTE Bytes[64];
    } Mount = { { 0 } };
    CONNECTION_INFO Connection;
    WCHAR *Name = NULL;
    SIZE_T NameEnd;

    HOST_CHECK(InitializeConnectionInfo(&Connection, NULL, &Name) == WN_SUCCESS);
    NameEnd = (SIZE_T)((PBYTE)(Name + MAX_PATH) - (PBYTE)Connection.Buffer);
    HOST_CHECK(NameEnd <= Allocated);
    FreeConnectionInfo(&Connection);

    Mount.Options.Secret = MOUNT_OPTION_BUFFER_SECRET;
    Mount.Options.Length = 40;
    HOST_CHECK(InitializeConnectionInfo(&Connection, &Mount.Options, &Name) == WN_SUCCESS);
    HOST_CHECK(NameEnd + sizeof(ULONG) - 1 + Mount.Options.Length <= Allocated);
    FreeConnectionInfo(&Connection);
    return HOST_CHECK_DONE();
}
