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

BOOL APIENTRY Ws2HelpDllMain(HANDLE Module, DWORD Reason, LPVOID Reserved);

typedef VOID (WSAAPI *PART_ROUTINE)(VOID);

/* The parts of the library that work for the whole process, in the order they start. They stop the other way round */
static const struct
{
    PART_ROUTINE Start, EndThread, Stop;
} Parts[] =
{
    { WsCreateStartupSynchronization, NULL, WsDestroyStartupSynchronization },
    { WsAsyncGlobalInitialize, NULL, WsAsyncGlobalTerminate },
    { WsRasInitializeAutodial, NULL, WsRasUninitializeAutodial },
    { NULL, NULL, WsSockCleanup },
    { NULL, WsThreadDestroyCurrentThread, WsThreadCleanup },
};

static void
EndThread(void)
{
    DWORD Index;

    for (Index = 0; Index < _countof(Parts); ++Index)
    {
        if (Parts[Index].EndThread)
            Parts[Index].EndThread();
    }
}

static BOOL
Attach(HANDLE Module)
{
    DWORD Index = TlsAlloc();

    if (Index == TLS_OUT_OF_INDEXES)
        return FALSE;

    GlobalTlsIndex = Index;
    WsSockHeap = GetProcessHeap();
    Ws2HelpDllMain(Module, DLL_PROCESS_ATTACH, NULL);
    for (Index = 0; Index < _countof(Parts); ++Index)
    {
        if (Parts[Index].Start)
            Parts[Index].Start();
    }

    WsDllHandle = Module;
    return TRUE;
}

/* The program lets the library go: nobody else gives back what it holds */
static void
Unload(HANDLE Module)
{
    PWSPROCESS Process;
    DWORD Index;

    /* TODO: free the thread objects of the other threads */
    EndThread();

    Process = WsGetProcess();
    if (Process)
        WsProcDelete(Process);

    for (Index = _countof(Parts); Index > 0; --Index)
        Parts[Index - 1].Stop();

    Index = GlobalTlsIndex;
    GlobalTlsIndex = TLS_OUT_OF_INDEXES;
    TlsFree(Index);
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
            EndThread();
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
            InterlockedExchangePointer((PVOID *)&CurrentWsProcess, NULL);
            InterlockedExchangePointer((PVOID *)&WsDllHandle, NULL);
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
