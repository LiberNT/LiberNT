/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A local RPC endpoint maps to a pipe name WaitNamedPipe can find
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The host C library declares its own socket types */
#define fd_set host_fd_set
#define select host_select
#define u_long host_u_long
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#undef fd_set
#undef select
#undef u_long
#undef FD_CLR
#undef FD_ISSET
#undef FD_SET
#undef FD_SETSIZE
#undef FD_ZERO

/* The host C library has its own timeval, a swprintf that takes a size and no stricmp */
#define timeval rpcrt4_timeval
#define swprintf rpcrt4_swprintf
int rpcrt4_swprintf(wchar_t *Buffer, const wchar_t *Format, ...) { (void)Format; Buffer[0] = 0; return 0; }
int stricmp(const char *a, const char *b) { return strcasecmp(a, b); }
#include "dll/win32/rpcrt4/rpc_transport.c"
#undef swprintf
#undef timeval

static unsigned Checks, Failures;

void * RPC_ENTRY I_RpcAllocate(unsigned int Size) { return malloc(Size); }
void RPC_ENTRY I_RpcFree(void *Object) { free(Object); }

static void CheckName(const char *Endpoint, const char *Expected, const char *What)
{
    char *Name = ncalrpc_pipe_name(Endpoint);
    Checks++;
    if (!Name || strcmp(Name, Expected))
    {
        Failures++;
        printf("check failed: %s: %s\n", What, Name ? Name : "(null)");
    }
    I_RpcFree(Name);
}

int main(void)
{
    CheckName("irpcss", "\\\\.\\pipe\\lrpc\\irpcss", "a plain endpoint keeps its name");
    CheckName("\\pipe\\OLE_00000210", "\\\\.\\pipe\\lrpc\\pipe\\OLE_00000210",
              "a COM apartment endpoint maps to a pipe name with no empty component");
    CheckName("a\\\\b", "\\\\.\\pipe\\lrpc\\a\\b", "repeated separators inside an endpoint collapse");
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
