/*
 * PROJECT:     LiberNT RPC runtime
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     RpcSs/RpcSm stub memory management environments
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "rpc.h"
#include "rpcndr.h"

#include "wine/debug.h"
#include "wine/exception.h"
#include "wine/list.h"

#include "rpcss_alloc.h"

WINE_DEFAULT_DEBUG_CHANNEL(rpc);

#define SS_ENV_SIGNATURE 0x56455353

struct ss_block
{
    struct list entry;
    struct ss_env *env;
    SIZE_T size;
    double data[1];
};

struct ss_env
{
    ULONG signature;
    LONG refs;
    CRITICAL_SECTION cs;
    struct list blocks;
};

struct ss_thread
{
    struct ss_env *env;
    RPC_CLIENT_ALLOC *client_alloc;
    RPC_CLIENT_FREE *client_free;
    BOOL stub_owned;
    LONG enables;
};

static DWORD ss_tls = TLS_OUT_OF_INDEXES;

void RPCRT4_SsProcessAttach(void)
{
    ss_tls = TlsAlloc();
}

static struct ss_thread *ss_get_thread(BOOL create)
{
    struct ss_thread *thread;

    if (ss_tls == TLS_OUT_OF_INDEXES) return NULL;
    thread = TlsGetValue(ss_tls);
    if (!thread && create)
    {
        thread = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*thread));
        if (thread) TlsSetValue(ss_tls, thread);
    }
    return thread;
}

static struct ss_env *ss_env_create(void)
{
    struct ss_env *env = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*env));

    if (!env) return NULL;
    env->signature = SS_ENV_SIGNATURE;
    env->refs = 1;
    InitializeCriticalSection(&env->cs);
    list_init(&env->blocks);
    return env;
}

static void ss_env_release(struct ss_env *env)
{
    struct ss_block *block, *next;

    if (InterlockedDecrement(&env->refs)) return;
    LIST_FOR_EACH_ENTRY_SAFE(block, next, &env->blocks, struct ss_block, entry)
        HeapFree(GetProcessHeap(), 0, block);
    DeleteCriticalSection(&env->cs);
    env->signature = 0;
    HeapFree(GetProcessHeap(), 0, env);
}

static BOOL ss_env_valid(const struct ss_env *env)
{
    BOOL valid = FALSE;

    __TRY
    {
        valid = env->signature == SS_ENV_SIGNATURE && env->refs > 0;
    }
    __EXCEPT_ALL
    {
        valid = FALSE;
    }
    __ENDTRY
    return valid;
}

void RPCRT4_SsThreadDetach(void)
{
    struct ss_thread *thread = ss_get_thread(FALSE);

    if (!thread) return;
    if (thread->env) ss_env_release(thread->env);
    TlsSetValue(ss_tls, NULL);
    HeapFree(GetProcessHeap(), 0, thread);
}

/* TODO: free the environments of the other threads */
void RPCRT4_SsProcessDetach(void)
{
    if (ss_tls == TLS_OUT_OF_INDEXES) return;
    RPCRT4_SsThreadDetach();
    TlsFree(ss_tls);
    ss_tls = TLS_OUT_OF_INDEXES;
}

static RPC_STATUS ss_enable(BOOL from_stub)
{
    struct ss_thread *thread = ss_get_thread(TRUE);

    if (!thread) return RPC_S_OUT_OF_MEMORY;
    if (thread->env)
    {
        thread->enables++;
        return RPC_S_OK;
    }
    if (!(thread->env = ss_env_create())) return RPC_S_OUT_OF_MEMORY;
    thread->stub_owned = from_stub;
    thread->enables = 1;
    return RPC_S_OK;
}

static RPC_STATUS ss_disable(void)
{
    struct ss_thread *thread = ss_get_thread(FALSE);
    struct ss_env *env;

    if (!thread || !(env = thread->env)) return RPC_S_OK;
    if (thread->enables > 1)
    {
        thread->enables--;
        return RPC_S_OK;
    }
    thread->env = NULL;
    thread->stub_owned = FALSE;
    thread->enables = 0;
    ss_env_release(env);
    return RPC_S_OK;
}

static void *ss_allocate(SIZE_T size, RPC_STATUS *status)
{
    struct ss_thread *thread = ss_get_thread(FALSE);
    struct ss_block *block;
    struct ss_env *env;

    if (!thread || !(env = thread->env))
    {
        *status = RPC_S_INVALID_ARG;
        return NULL;
    }
    if (size > ((SIZE_T)~0 >> 1) - FIELD_OFFSET(struct ss_block, data))
    {
        *status = RPC_S_OUT_OF_MEMORY;
        return NULL;
    }
    block = HeapAlloc(GetProcessHeap(), 0, FIELD_OFFSET(struct ss_block, data) + (size ? size : 1));
    if (!block)
    {
        *status = RPC_S_OUT_OF_MEMORY;
        return NULL;
    }
    block->env = env;
    block->size = size;
    EnterCriticalSection(&env->cs);
    list_add_tail(&env->blocks, &block->entry);
    LeaveCriticalSection(&env->cs);
    *status = RPC_S_OK;
    return block->data;
}

static RPC_STATUS ss_free(void *node)
{
    struct ss_thread *thread = ss_get_thread(FALSE);
    struct ss_block *block, *found = NULL;
    struct ss_env *env;

    if (!node) return RPC_S_OK;
    if (!thread || !(env = thread->env)) return RPC_S_INVALID_ARG;
    EnterCriticalSection(&env->cs);
    LIST_FOR_EACH_ENTRY(block, &env->blocks, struct ss_block, entry)
    {
        if (block->data == node)
        {
            found = block;
            list_remove(&block->entry);
            break;
        }
    }
    LeaveCriticalSection(&env->cs);
    if (!found) return RPC_S_OK;
    HeapFree(GetProcessHeap(), 0, found);
    return RPC_S_OK;
}

static RPC_SS_THREAD_HANDLE ss_get_handle(void)
{
    struct ss_thread *thread = ss_get_thread(FALSE);

    return thread ? thread->env : NULL;
}

static RPC_STATUS ss_set_handle(RPC_SS_THREAD_HANDLE handle)
{
    struct ss_env *env = handle;
    struct ss_thread *thread;

    if (env && !ss_env_valid(env)) return RPC_S_INVALID_ARG;
    if (!(thread = ss_get_thread(env != NULL))) return env ? RPC_S_OUT_OF_MEMORY : RPC_S_OK;
    if (thread->env == env) return RPC_S_OK;
    if (env) InterlockedIncrement(&env->refs);
    if (thread->env) ss_env_release(thread->env);
    thread->env = env;
    thread->stub_owned = FALSE;
    return RPC_S_OK;
}

static RPC_STATUS ss_set_client(RPC_CLIENT_ALLOC *alloc, RPC_CLIENT_FREE *free_fn,
                                RPC_CLIENT_ALLOC **old_alloc, RPC_CLIENT_FREE **old_free)
{
    struct ss_thread *thread;

    if (!alloc || !free_fn) return RPC_S_INVALID_ARG;
    if (!(thread = ss_get_thread(TRUE))) return RPC_S_OUT_OF_MEMORY;
    if (old_alloc) *old_alloc = thread->client_alloc ? thread->client_alloc : (RPC_CLIENT_ALLOC *)NdrRpcSsDefaultAllocate;
    if (old_free) *old_free = thread->client_free ? thread->client_free : (RPC_CLIENT_FREE *)NdrRpcSsDefaultFree;
    thread->client_alloc = alloc;
    thread->client_free = free_fn;
    return RPC_S_OK;
}

static void ss_raise(RPC_STATUS status)
{
    if (status != RPC_S_OK) RpcRaiseException(status);
}

void * RPC_ENTRY RpcSmAllocate(size_t Size, RPC_STATUS *pStatus)
{
    RPC_STATUS status;
    void *ret = ss_allocate(Size, &status);

    if (pStatus) *pStatus = status;
    return ret;
}

RPC_STATUS RPC_ENTRY RpcSmFree(void *NodeToFree)
{
    return ss_free(NodeToFree);
}

RPC_STATUS RPC_ENTRY RpcSmEnableAllocate(void)
{
    return ss_enable(FALSE);
}

RPC_STATUS RPC_ENTRY RpcSmDisableAllocate(void)
{
    return ss_disable();
}

RPC_SS_THREAD_HANDLE RPC_ENTRY RpcSmGetThreadHandle(RPC_STATUS *pStatus)
{
    if (pStatus) *pStatus = RPC_S_OK;
    return ss_get_handle();
}

RPC_STATUS RPC_ENTRY RpcSmSetThreadHandle(RPC_SS_THREAD_HANDLE Id)
{
    return ss_set_handle(Id);
}

RPC_STATUS RPC_ENTRY RpcSmSetClientAllocFree(RPC_CLIENT_ALLOC *ClientAlloc, RPC_CLIENT_FREE *ClientFree)
{
    return ss_set_client(ClientAlloc, ClientFree, NULL, NULL);
}

RPC_STATUS RPC_ENTRY RpcSmSwapClientAllocFree(RPC_CLIENT_ALLOC *ClientAlloc, RPC_CLIENT_FREE *ClientFree,
                                              RPC_CLIENT_ALLOC **OldClientAlloc, RPC_CLIENT_FREE **OldClientFree)
{
    if (!OldClientAlloc || !OldClientFree) return RPC_S_INVALID_ARG;
    return ss_set_client(ClientAlloc, ClientFree, OldClientAlloc, OldClientFree);
}

RPC_STATUS RPC_ENTRY RpcSmClientFree(void *pNodeToFree)
{
    NdrRpcSmClientFree(pNodeToFree);
    return RPC_S_OK;
}

void * RPC_ENTRY RpcSsAllocate(size_t Size)
{
    RPC_STATUS status;
    void *ret = ss_allocate(Size, &status);

    ss_raise(status);
    return ret;
}

void RPC_ENTRY RpcSsFree(void *NodeToFree)
{
    ss_free(NodeToFree);
}

void RPC_ENTRY RpcSsEnableAllocate(void)
{
    ss_raise(ss_enable(FALSE));
}

void RPC_ENTRY RpcSsDisableAllocate(void)
{
    ss_disable();
}

RPC_SS_THREAD_HANDLE RPC_ENTRY RpcSsGetThreadHandle(void)
{
    return ss_get_handle();
}

void RPC_ENTRY RpcSsSetThreadHandle(RPC_SS_THREAD_HANDLE Id)
{
    ss_raise(ss_set_handle(Id));
}

void RPC_ENTRY RpcSsSetClientAllocFree(RPC_CLIENT_ALLOC *ClientAlloc, RPC_CLIENT_FREE *ClientFree)
{
    ss_raise(ss_set_client(ClientAlloc, ClientFree, NULL, NULL));
}

void RPC_ENTRY RpcSsSwapClientAllocFree(RPC_CLIENT_ALLOC *ClientAlloc, RPC_CLIENT_FREE *ClientFree,
                                        RPC_CLIENT_ALLOC **OldClientAlloc, RPC_CLIENT_FREE **OldClientFree)
{
    if (!OldClientAlloc || !OldClientFree) RpcRaiseException(RPC_S_INVALID_ARG);
    ss_raise(ss_set_client(ClientAlloc, ClientFree, OldClientAlloc, OldClientFree));
}

void * RPC_ENTRY NdrRpcSsDefaultAllocate(SIZE_T Size)
{
    return I_RpcAllocate((unsigned int)Size);
}

void RPC_ENTRY NdrRpcSsDefaultFree(void *NodeToFree)
{
    I_RpcFree(NodeToFree);
}

void * RPC_ENTRY NdrRpcSmClientAllocate(SIZE_T Size)
{
    struct ss_thread *thread = ss_get_thread(FALSE);

    if (thread && thread->client_alloc) return thread->client_alloc(Size);
    return NdrRpcSsDefaultAllocate(Size);
}

void RPC_ENTRY NdrRpcSmClientFree(void *NodeToFree)
{
    struct ss_thread *thread = ss_get_thread(FALSE);

    if (thread && thread->client_free) thread->client_free(NodeToFree);
    else NdrRpcSsDefaultFree(NodeToFree);
}

static void * __RPC_USER ndr_ss_stub_allocate(SIZE_T Size)
{
    return RpcSsAllocate(Size);
}

static void __RPC_USER ndr_ss_stub_free(void *NodeToFree)
{
    RpcSsFree(NodeToFree);
}

void RPC_ENTRY NdrRpcSsEnableAllocate(PMIDL_STUB_MESSAGE pMessage)
{
    struct ss_thread *thread;

    ss_raise(ss_enable(TRUE));
    thread = ss_get_thread(FALSE);
    pMessage->pfnAllocate = ndr_ss_stub_allocate;
    pMessage->pfnFree = ndr_ss_stub_free;
    if (thread && !thread->stub_owned)
        TRACE("using the caller's allocation environment %p\n", thread->env);
}

void RPC_ENTRY NdrRpcSsDisableAllocate(PMIDL_STUB_MESSAGE pMessage)
{
    struct ss_thread *thread = ss_get_thread(FALSE);

    pMessage->pfnAllocate = NdrRpcSsDefaultAllocate;
    pMessage->pfnFree = NdrRpcSsDefaultFree;
    if (thread && thread->env && thread->stub_owned) ss_disable();
}
