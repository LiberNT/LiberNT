/*
 * PROJECT:     LiberNT netapi32.dll API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the workstation service answers to a caller of NetrUseEnum that sends no container
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <apitest.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <rpc.h>
#include <lmcons.h>
#include <lmerr.h>
#include <lmapibuf.h>
#include <wkssvc_c.h>

handle_t __RPC_USER
WKSSVC_IDENTIFY_HANDLE_bind(WKSSVC_IDENTIFY_HANDLE Server)
{
    static WCHAR Protocol[] = L"ncacn_np", Pipe[] = L"\\pipe\\wkssvc";
    RPC_WSTR Text;
    handle_t Binding = NULL;

    if (RpcStringBindingComposeW(NULL, Protocol, Server, Pipe, NULL, &Text) == RPC_S_OK)
    {
        RpcBindingFromStringBindingW(Text, &Binding);
        RpcStringFreeW(&Text);
    }
    return Binding;
}

void __RPC_USER
WKSSVC_IDENTIFY_HANDLE_unbind(WKSSVC_IDENTIFY_HANDLE Server, handle_t Binding)
{
    RpcBindingFree(&Binding);
}

handle_t __RPC_USER
WKSSVC_IMPERSONATE_HANDLE_bind(WKSSVC_IMPERSONATE_HANDLE Server)
{
    return WKSSVC_IDENTIFY_HANDLE_bind(Server);
}

void __RPC_USER
WKSSVC_IMPERSONATE_HANDLE_unbind(WKSSVC_IMPERSONATE_HANDLE Server, handle_t Binding)
{
    RpcBindingFree(&Binding);
}

void __RPC_FAR * __RPC_USER
midl_user_allocate(SIZE_T Size)
{
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
}

void __RPC_USER
midl_user_free(void __RPC_FAR *Memory)
{
    HeapFree(GetProcessHeap(), 0, Memory);
}

static DWORD
Enumerate(DWORD Level, PVOID Container)
{
    USE_ENUM_STRUCT Info;
    DWORD Total = 0, Resume = 0, Error;

    Info.Level = Level;
    Info.UseInfo.Level0 = Container;
    RpcTryExcept
    {
        Error = NetrUseEnum(NULL, &Info, MAX_PREFERRED_LENGTH, &Total, &Resume);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = 0x80000000 | RpcExceptionCode();
    }
    RpcEndExcept;
    return Error;
}

START_TEST(NetrUseEnum)
{
    USE_INFO_0_CONTAINER Container;
    DWORD Level, Error;

    for (Level = 0; Level <= 2; Level++)
    {
        Error = Enumerate(Level, NULL);
        ok(Error == ERROR_INVALID_PARAMETER, "level %lu: 0x%lx\n", Level, Error);
        /* the service is still there */
        ZeroMemory(&Container, sizeof(Container));
        Error = Enumerate(0, &Container);
        ok(Error == NERR_Success, "after level %lu: 0x%lx\n", Level, Error);
    }
}
