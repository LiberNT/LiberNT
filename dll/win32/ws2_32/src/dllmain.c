/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS WinSock 2 API
 * FILE:        dll/win32/ws2_32/src/dllmain.c
 * PURPOSE:     DLL Entrypoint
 * PROGRAMMER:  Alex Ionescu (alex@relsoft.net)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ws2_32.h>

HANDLE WsSockHeap;
HINSTANCE WsDllHandle;
DWORD GlobalTlsIndex = TLS_OUT_OF_INDEXES;

BOOL
APIENTRY
Ws2HelpDllMain(HANDLE Module, DWORD Reason, LPVOID Reserved);

static BOOL
Attach(HANDLE Module)
{
    GlobalTlsIndex = TlsAlloc();
    if (GlobalTlsIndex == TLS_OUT_OF_INDEXES)
        return FALSE;

    Ws2HelpDllMain(Module, DLL_PROCESS_ATTACH, NULL);
    WsSockHeap = GetProcessHeap();
    WsCreateStartupSynchronization();
    WsAsyncGlobalInitialize();
    WsRasInitializeAutodial();
    WsDllHandle = Module;
    return TRUE;
}

/* The program lets the library go: nobody else gives back what it holds */
static void
Unload(HANDLE Module)
{
    PWSPROCESS Process;

    /* TODO: free the thread objects of the other threads */
    WsThreadDestroyCurrentThread();

    Process = WsGetProcess();
    if (Process)
        WsProcDelete(Process);

    WsThreadCleanup();
    WsSockCleanup();
    WsAsyncGlobalTerminate();
    WsDestroyStartupSynchronization();
    TlsFree(GlobalTlsIndex);
    GlobalTlsIndex = TLS_OUT_OF_INDEXES;
    WsRasUninitializeAutodial();
    Ws2HelpDllMain(Module, DLL_PROCESS_DETACH, NULL);
}

BOOL
APIENTRY
DllMain(HANDLE Module, DWORD Reason, LPVOID Reserved)
{
    switch (Reason)
    {
        case DLL_PROCESS_ATTACH:
            return Attach(Module);

        case DLL_THREAD_DETACH:
            WsThreadDestroyCurrentThread();
            break;

        case DLL_PROCESS_DETACH:
            if (!WsDllHandle)
                break;

            /*
             * With Reserved the process ends. Its other threads are gone, maybe in the middle of a call and with a lock,
             * and the system takes everything back: only make the calls of the libraries that go later fail.
             */
            if (!Reserved)
                Unload(Module);

            /* FIXME: the calls fail with WSANOTINITIALISED instead of WSASYSNOTREADY */
            CurrentWsProcess = NULL;
            WsDllHandle = NULL;
            break;

        default:
            break;
    }

    return TRUE;
}

INT
WSAAPI
WSAGetLastError(VOID)
{
    return GetLastError();
}

VOID
WSAAPI
WSASetLastError(IN INT iError)
{
    SetLastError(iError);
}
