/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The procedure table for Winsock, start and end of its use, and the entry point
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"

HANDLE GlobalHeap;
WSPUPCALLTABLE Upcalls;
LIST_ENTRY SockHelpersListHead;

static LONG StartupCount;

/* Another thread may close the socket during the call: the reference keeps its memory */
#define REFERENCED_CALL(Type, Function, Parameters, Arguments) \
static Type \
WSPAPI \
Referenced##Function Parameters \
{ \
    PSOCKET_INFORMATION Socket = MsafdReferenceSocket(s); \
    Type Result = Function Arguments; \
\
    if (Socket) \
        SockDereferenceSocket(Socket); \
    return Result; \
}

REFERENCED_CALL(SOCKET, WSPAccept,
                (SOCKET s, struct sockaddr FAR *Name, LPINT NameLength, LPCONDITIONPROC Condition, DWORD_PTR Data, LPINT Error),
                (s, Name, NameLength, Condition, Data, Error))
REFERENCED_CALL(INT, WSPAsyncSelect, (SOCKET s, HWND Window, UINT Message, LONG Events, LPINT Error), (s, Window, Message, Events, Error))
REFERENCED_CALL(INT, WSPBind, (SOCKET s, CONST SOCKADDR *Name, INT NameLength, LPINT Error), (s, Name, NameLength, Error))
REFERENCED_CALL(INT, WSPCloseSocket, (SOCKET s, LPINT Error), (s, Error))
REFERENCED_CALL(INT, WSPConnect,
                (SOCKET s, CONST SOCKADDR *Name, INT NameLength, LPWSABUF CallerData, LPWSABUF CalleeData, LPQOS Qos, LPQOS GroupQos,
                 LPINT Error),
                (s, Name, NameLength, CallerData, CalleeData, Qos, GroupQos, Error))
REFERENCED_CALL(INT, WSPDuplicateSocket, (SOCKET s, DWORD ProcessId, LPWSAPROTOCOL_INFOW Info, LPINT Error), (s, ProcessId, Info, Error))
REFERENCED_CALL(INT, WSPEnumNetworkEvents, (SOCKET s, WSAEVENT Event, LPWSANETWORKEVENTS Events, LPINT Error), (s, Event, Events, Error))
REFERENCED_CALL(INT, WSPEventSelect, (SOCKET s, WSAEVENT Event, LONG Events, LPINT Error), (s, Event, Events, Error))
REFERENCED_CALL(BOOL, WSPGetOverlappedResult,
                (SOCKET s, LPWSAOVERLAPPED Overlapped, LPDWORD Transferred, BOOL Wait, LPDWORD Flags, LPINT Error),
                (s, Overlapped, Transferred, Wait, Flags, Error))
REFERENCED_CALL(INT, WSPGetPeerName, (SOCKET s, LPSOCKADDR Name, LPINT NameLength, LPINT Error), (s, Name, NameLength, Error))
REFERENCED_CALL(INT, WSPGetSockName, (SOCKET s, LPSOCKADDR Name, LPINT NameLength, LPINT Error), (s, Name, NameLength, Error))
REFERENCED_CALL(INT, WSPGetSockOpt, (SOCKET s, INT Level, INT Name, CHAR FAR *Value, LPINT Length, LPINT Error),
                (s, Level, Name, Value, Length, Error))
REFERENCED_CALL(INT, WSPIoctl,
                (SOCKET s, DWORD Code, LPVOID Input, DWORD InputLength, LPVOID Output, DWORD OutputLength, LPDWORD Returned,
                 LPWSAOVERLAPPED Overlapped, LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine, LPWSATHREADID Thread, LPINT Error),
                (s, Code, Input, InputLength, Output, OutputLength, Returned, Overlapped, Routine, Thread, Error))
REFERENCED_CALL(INT, WSPListen, (SOCKET s, INT Backlog, LPINT Error), (s, Backlog, Error))
REFERENCED_CALL(INT, WSPRecv,
                (SOCKET s, LPWSABUF Buffers, DWORD Count, LPDWORD Received, LPDWORD Flags, LPWSAOVERLAPPED Overlapped,
                 LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine, LPWSATHREADID Thread, LPINT Error),
                (s, Buffers, Count, Received, Flags, Overlapped, Routine, Thread, Error))
REFERENCED_CALL(INT, WSPRecvDisconnect, (SOCKET s, LPWSABUF Buffer, LPINT Error), (s, Buffer, Error))
REFERENCED_CALL(INT, WSPRecvFrom,
                (SOCKET s, LPWSABUF Buffers, DWORD Count, LPDWORD Received, LPDWORD Flags, LPSOCKADDR Name, LPINT NameLength,
                 LPWSAOVERLAPPED Overlapped, LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine, LPWSATHREADID Thread, LPINT Error),
                (s, Buffers, Count, Received, Flags, Name, NameLength, Overlapped, Routine, Thread, Error))
REFERENCED_CALL(INT, WSPSend,
                (SOCKET s, LPWSABUF Buffers, DWORD Count, LPDWORD Sent, DWORD Flags, LPWSAOVERLAPPED Overlapped,
                 LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine, LPWSATHREADID Thread, LPINT Error),
                (s, Buffers, Count, Sent, Flags, Overlapped, Routine, Thread, Error))
REFERENCED_CALL(INT, WSPSendDisconnect, (SOCKET s, LPWSABUF Buffer, LPINT Error), (s, Buffer, Error))
REFERENCED_CALL(INT, WSPSendTo,
                (SOCKET s, LPWSABUF Buffers, DWORD Count, LPDWORD Sent, DWORD Flags, CONST SOCKADDR *Name, INT NameLength,
                 LPWSAOVERLAPPED Overlapped, LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine, LPWSATHREADID Thread, LPINT Error),
                (s, Buffers, Count, Sent, Flags, Name, NameLength, Overlapped, Routine, Thread, Error))
REFERENCED_CALL(INT, WSPSetSockOpt, (SOCKET s, INT Level, INT Name, CONST CHAR FAR *Value, INT Length, LPINT Error),
                (s, Level, Name, Value, Length, Error))
REFERENCED_CALL(INT, WSPShutdown, (SOCKET s, INT How, LPINT Error), (s, How, Error))

static const WSPPROC_TABLE Procedures =
{
    .lpWSPAccept = ReferencedWSPAccept,
    .lpWSPAddressToString = WSPAddressToString,
    .lpWSPAsyncSelect = ReferencedWSPAsyncSelect,
    .lpWSPBind = ReferencedWSPBind,
    .lpWSPCancelBlockingCall = WSPCancelBlockingCall,
    .lpWSPCleanup = WSPCleanup,
    .lpWSPCloseSocket = ReferencedWSPCloseSocket,
    .lpWSPConnect = ReferencedWSPConnect,
    .lpWSPDuplicateSocket = ReferencedWSPDuplicateSocket,
    .lpWSPEnumNetworkEvents = ReferencedWSPEnumNetworkEvents,
    .lpWSPEventSelect = ReferencedWSPEventSelect,
    .lpWSPGetOverlappedResult = ReferencedWSPGetOverlappedResult,
    .lpWSPGetPeerName = ReferencedWSPGetPeerName,
    .lpWSPGetQOSByName = WSPGetQOSByName,
    .lpWSPGetSockName = ReferencedWSPGetSockName,
    .lpWSPGetSockOpt = ReferencedWSPGetSockOpt,
    .lpWSPIoctl = ReferencedWSPIoctl,
    .lpWSPJoinLeaf = WSPJoinLeaf,
    .lpWSPListen = ReferencedWSPListen,
    .lpWSPRecv = ReferencedWSPRecv,
    .lpWSPRecvDisconnect = ReferencedWSPRecvDisconnect,
    .lpWSPRecvFrom = ReferencedWSPRecvFrom,
    .lpWSPSelect = WSPSelect,
    .lpWSPSend = ReferencedWSPSend,
    .lpWSPSendDisconnect = ReferencedWSPSendDisconnect,
    .lpWSPSendTo = ReferencedWSPSendTo,
    .lpWSPSetSockOpt = ReferencedWSPSetSockOpt,
    .lpWSPShutdown = ReferencedWSPShutdown,
    .lpWSPSocket = WSPSocket,
    .lpWSPStringToAddress = WSPStringToAddress,
};

_Must_inspect_result_
int
WSPAPI
WSPStartup(
    _In_ WORD wVersionRequested,
    _In_ LPWSPDATA lpWSPData,
    _In_ LPWSAPROTOCOL_INFOW lpProtocolInfo,
    _In_ WSPUPCALLTABLE UpcallTable,
    _Out_ LPWSPPROC_TABLE lpProcTable)
{
    UNREFERENCED_PARAMETER(lpProtocolInfo);

    if (LOBYTE(wVersionRequested) < 2 || (LOBYTE(wVersionRequested) == 2 && HIBYTE(wVersionRequested) < 2))
        return WSAVERNOTSUPPORTED;

    Upcalls = UpcallTable;
    *lpProcTable = Procedures;
    lpWSPData->wVersion = MAKEWORD(2, 2);
    lpWSPData->wHighVersion = MAKEWORD(2, 2);
    InterlockedIncrement(&StartupCount);
    return NO_ERROR;
}

INT
WSPAPI
WSPCleanup(
    _Out_ LPINT lpErrno)
{
    LONG Count = InterlockedDecrement(&StartupCount);

    if (Count < 0)
    {
        InterlockedIncrement(&StartupCount);
        return MsafdReturn(WSANOTINITIALISED, lpErrno);
    }
    if (!Count && !RtlDllShutdownInProgress())
        MsafdCloseAllSockets();
    return MsafdReturn(NO_ERROR, lpErrno);
}

BOOL
WINAPI
DllMain(
    _In_ HANDLE hInstDll,
    _In_ ULONG dwReason,
    _In_opt_ PVOID Reserved)
{
    if (dwReason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hInstDll);
        InitializeListHead(&SockHelpersListHead);
        GlobalHeap = GetProcessHeap();
        MsafdInitializeEvents();
        InitializeCriticalSection(&SocketListLock);
        MsafdInitializeNotifications();
    }
    else if (dwReason == DLL_PROCESS_DETACH && !Reserved)
    {
        MsafdUninitializeNotifications();
        DeleteCriticalSection(&SocketListLock);
        MsafdUninitializeEvents();
    }
    return TRUE;
}
