/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ws2_32 gives everything back when it is unloaded and touches nothing when the process ends
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define fd_set HostFdSet
#define select HostSelect
#define timeval HostTimeval
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#undef fd_set
#undef select
#undef timeval

#include <ws2_32.h>
#include "dll/win32/ws2_32/src/dllmain.c"
#include "dll/win32/ws2_32/src/dprocess.c"
#include "dll/win32/ws2_32/src/dsocket.c"
#include "dll/win32/ws2_32/src/dthread.c"
#include "dll/win32/ws2_32/src/rasdial.c"
#include "dll/win32/ws2_32/src/startup.c"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat"
#include "dll/win32/ws2_32/src/wsautil.c"
#pragma GCC diagnostic pop
#undef INCL_WINSOCK_API_TYPEDEFS
#undef SO_OPENTYPE
#include "dll/win32/ws2help/apc.c"
#include "dll/win32/ws2help/context.c"
#include "dll/win32/ws2help/dllmain.c"
#include "dll/win32/ws2help/notify.c"
#include <hostcheck.h>

#define LIBRARY       ((HANDLE)(ULONG_PTR)0x18000000)
#define HELPER        ((HMODULE)(ULONG_PTR)0x19000000)
#define ROOT_KEY      ((HKEY)(ULONG_PTR)0x4E1)
#define HANDLE_HELPER ((HANDLE)(ULONG_PTR)0x4E2)
#define UNLOADED      NULL
#define PROCESS_END   ((PVOID)(ULONG_PTR)1)
#define SOCKET_HANDLE ((SOCKET)0x100)
#define NO_LIMIT      (-1)
#define SLOTS         64
#define THREADS       3
#define USED_SLOTS    2
#define READY         ((PRTL_CRITICAL_SECTION_DEBUG)(ULONG_PTR)0x4EAD1)

/* What the library holds of the system, and what it did to it */
static struct
{
    LONG Blocks, Handles, Locks, Slots, Libraries, SocketHandles;
    LONG BadLocks, Entered, Waits, Frees, ProviderCleanups;
} Held;

static LONG AllocationsLeft = NO_LIMIT, EventsLeft = NO_LIMIT, SlotLimit = SLOTS;
static PVOID SlotValues[THREADS][SLOTS], Blocks[512];
static BOOL SlotUsed[SLOTS];
static ULONG Me;
static DWORD LastError;
/* The thread is gone before it lets the table of sockets go */
static BOOL GoneInLookup;
static INT NamespaceError;
static PWSPROCESS SeenWhileStarting;
static DWORD Processors = 4, BucketValue, SpinValue;
static BOOL HasBuckets, HasSpin;
static NT_PRODUCT_TYPE Product = NtProductWinNt;
static TPROVIDER Provider;
static TCATALOG_ENTRY Entry;

static BOOL
Take(LONG *Left)
{
    if (*Left == 0)
        return FALSE;
    if (*Left > 0)
        --*Left;

    return TRUE;
}

HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)(ULONG_PTR)0x4EA9; }
DWORD WINAPI GetLastError(VOID) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }
HANDLE WINAPI GetCurrentProcess(VOID) { return (HANDLE)(LONG_PTR)-1; }
HANDLE WINAPI GetCurrentThread(VOID) { return (HANDLE)(LONG_PTR)-2; }
BOOL WINAPI DisableThreadLibraryCalls(HMODULE Module) { return TRUE; }
DWORD WINAPI WaitForSingleObject(HANDLE Object, DWORD Milliseconds) { return WAIT_TIMEOUT; }
LPSTR WINAPI lstrcpyA(LPSTR To, LPCSTR From) { return strcpy(To, From); }

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    ULONG Index = 0;

    if (!Take(&AllocationsLeft))
        return NULL;

    while (Index < ARRAYSIZE(Blocks) - 1 && Blocks[Index])
        Index++;

    HOST_CHECK(!Blocks[Index]);
    Blocks[Index] = malloc(Size);
    memset(Blocks[Index], (Flags & HEAP_ZERO_MEMORY) ? 0 : 0xCC, Size);
    Held.Blocks++;
    return Blocks[Index];
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Blocks); Index++)
    {
        if (Memory && Blocks[Index] == Memory)
        {
            Blocks[Index] = NULL;
            Held.Blocks--;
        }
    }

    Held.Frees++;
    free(Memory);
    return TRUE;
}

DWORD WINAPI TlsAlloc(VOID)
{
    LONG Index;

    for (Index = 0; Index < SlotLimit; Index++)
    {
        if (!SlotUsed[Index])
        {
            SlotUsed[Index] = TRUE;
            Held.Slots++;
            return Index;
        }
    }

    LastError = ERROR_NO_MORE_ITEMS;
    return TLS_OUT_OF_INDEXES;
}

BOOL WINAPI TlsFree(DWORD Index)
{
    ULONG Thread;

    if (Index >= SLOTS || !SlotUsed[Index])
        return FALSE;

    for (Thread = 0; Thread < THREADS; Thread++)
        SlotValues[Thread][Index] = NULL;

    SlotUsed[Index] = FALSE;
    Held.Slots--;
    return TRUE;
}

LPVOID WINAPI TlsGetValue(DWORD Index) { return Index < SLOTS ? SlotValues[Me][Index] : NULL; }

BOOL WINAPI TlsSetValue(DWORD Index, LPVOID Value)
{
    if (Index >= SLOTS)
        return FALSE;

    SlotValues[Me][Index] = Value;
    return TRUE;
}

VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section)
{
    memset(Section, 0, sizeof(*Section));
    Section->DebugInfo = READY;
    Held.Locks++;
}

BOOL WINAPI InitializeCriticalSectionAndSpinCount(LPCRITICAL_SECTION Section, DWORD SpinCount)
{
    InitializeCriticalSection(Section);
    return TRUE;
}

VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section)
{
    if (Section->DebugInfo != READY)
        Held.BadLocks++;
    else
        Held.Locks--;

    memset(Section, 0, sizeof(*Section));
}

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section)
{
    Held.Entered++;
    if (Section->DebugInfo != READY)
        Held.BadLocks++;
}

VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { }

VOID WINAPI InitializeSRWLock(PSRWLOCK Lock) { Lock->Ptr = NULL; }
VOID WINAPI AcquireSRWLockShared(PSRWLOCK Lock) { Lock->Ptr = (PCHAR)Lock->Ptr + 1; }

VOID WINAPI ReleaseSRWLockShared(PSRWLOCK Lock)
{
    if (!GoneInLookup)
        Lock->Ptr = (PCHAR)Lock->Ptr - 1;
}

VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock)
{
    Held.Entered++;
    if (Lock->Ptr)
        Held.Waits++;
}

VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { }

static HANDLE
NewHandle(void)
{
    Held.Handles++;
    return (HANDLE)(ULONG_PTR)0x40;
}

HANDLE WINAPI CreateEventA(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL State, LPCSTR Name)
{
    if (Take(&EventsLeft))
        return NewHandle();

    LastError = ERROR_NO_SYSTEM_RESOURCES;
    return NULL;
}

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL State, LPCWSTR Name)
{
    return CreateEventA(Attributes, Manual, State, NULL);
}

BOOL WINAPI DuplicateHandle(HANDLE From, HANDLE Handle, HANDLE To, LPHANDLE Copy, DWORD Access, BOOL Inherit, DWORD Options)
{
    *Copy = NewHandle();
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    Held.Handles--;
    return TRUE;
}

BOOL WINAPI FreeLibrary(HMODULE Module)
{
    Held.Libraries--;
    return TRUE;
}

LONG WINAPI RegOpenKeyExA(HKEY Key, LPCSTR Name, DWORD Options, REGSAM Access, PHKEY Result)
{
    *Result = ROOT_KEY;
    Held.Handles++;
    return ERROR_SUCCESS;
}

LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR Name, DWORD Options, REGSAM Access, PHKEY Result)
{
    return RegOpenKeyExA(Key, NULL, Options, Access, Result);
}

LONG WINAPI RegQueryValueExA(HKEY Key, LPCSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    BOOL Buckets = !strcmp(Name, "Ws2_32NumHandleBuckets"), Spin = !strcmp(Name, "Ws2_32SpinCount");

    if ((Buckets && !HasBuckets) || (Spin && !HasSpin) || (!Buckets && !Spin))
        return ERROR_FILE_NOT_FOUND;

    HOST_CHECK(*Size == sizeof(DWORD));
    memcpy(Data, Buckets ? &BucketValue : &SpinValue, sizeof(DWORD));
    if (Type)
        *Type = REG_DWORD;

    return ERROR_SUCCESS;
}

LONG WINAPI RegCloseKey(HKEY Key)
{
    if (Key)
        Held.Handles--;

    return ERROR_SUCCESS;
}

VOID WINAPI GetSystemInfo(LPSYSTEM_INFO Info)
{
    memset(Info, 0, sizeof(*Info));
    Info->dwNumberOfProcessors = Processors;
}

BOOLEAN NTAPI RtlGetNtProductType(PNT_PRODUCT_TYPE Type)
{
    *Type = Product;
    return TRUE;
}

BOOLEAN WsAsyncThreadInitialized;
static CRITICAL_SECTION AsyncLock;
VOID WSAAPI WsAsyncGlobalInitialize(VOID) { InitializeCriticalSection(&AsyncLock); }
VOID WSAAPI WsAsyncGlobalTerminate(VOID) { DeleteCriticalSection(&AsyncLock); }
VOID WSAAPI WsAsyncTerminateThread(VOID) { }

PTCATALOG WSAAPI WsTcAllocate(VOID) { return HeapAlloc(WsSockHeap, HEAP_ZERO_MEMORY, sizeof(TCATALOG)); }
VOID WSAAPI WsTcDelete(PTCATALOG Catalog) { HeapFree(WsSockHeap, 0, Catalog); }
PNSCATALOG WSAAPI WsNcAllocate(VOID) { return HeapAlloc(WsSockHeap, HEAP_ZERO_MEMORY, sizeof(NSCATALOG)); }
VOID WSAAPI WsNcDelete(PNSCATALOG Catalog) { HeapFree(WsSockHeap, 0, Catalog); }
DWORD WSAAPI WsTcRefreshFromRegistry(PTCATALOG Catalog, HANDLE Event) { return ERROR_SUCCESS; }
INT WSAAPI WsNcRefreshFromRegistry(PNSCATALOG Catalog, HANDLE Event) { return ERROR_SUCCESS; }
DWORD WSAAPI WsTcFindIfsProviderForSocket(PTCATALOG Catalog, SOCKET Handle) { return WSAENOTSOCK; }
VOID WSAAPI WsTcEntryDereference(PTCATALOG_ENTRY Item) { Item->RefCount--; }

DWORD WSAAPI WsTcInitializeFromRegistry(PTCATALOG Catalog, HKEY Root, HANDLE Event)
{
    SeenWhileStarting = WsGetProcess();
    HOST_CHECK(Catalog && Root == ROOT_KEY && Event);
    return ERROR_SUCCESS;
}

INT WSAAPI WsNcInitializeFromRegistry(PNSCATALOG Catalog, HKEY Root, HANDLE Event)
{
    HOST_CHECK(Catalog && Root == ROOT_KEY && Event);
    return NamespaceError;
}

VOID WSAAPI WsTcEnumerateCatalogItems(PTCATALOG Catalog, PTCATALOG_ENUMERATE_PROC Callback, PVOID Context)
{
    HOST_CHECK(Callback(Context, &Entry));
}

VOID WSAAPI WsNcEnumerateCatalogItems(PNSCATALOG Catalog, PNSCATALOG_ENUMERATE_PROC Callback, PVOID Context)
{
    NSCATALOG_ENTRY Item = { 0 };

    HOST_CHECK(Callback(Context, &Item));
}

DWORD WSAAPI WsTpWSPCleanup(PTPROVIDER Item, LPINT Error)
{
    HOST_CHECK(Item == &Provider);
    Held.ProviderCleanups++;
    return ERROR_SUCCESS;
}

DWORD WSAAPI WsNpNSPCleanup(PNS_PROVIDER Item) { return ERROR_SUCCESS; }

DWORD WINAPI WahCloseSocketHandle(HANDLE Helper, SOCKET Socket)
{
    HOST_CHECK(Helper == HANDLE_HELPER && Socket == SOCKET_HANDLE);
    Held.SocketHandles--;
    return ERROR_SUCCESS;
}

DWORD WINAPI WahCloseHandleHelper(HANDLE Helper) { return ERROR_SUCCESS; }

/* A library that was just mapped: the image brings these values */
static BOOL
Map(void)
{
    WsDllHandle = NULL;
    GlobalTlsIndex = TLS_OUT_OF_INDEXES;
    CurrentWsProcess = NULL;
    WsSockHandleTable = NULL;
    Ws2helpInitialized = FALSE;
    WsRasDllHandle = NULL;
    memset(&WsStartupLock, 0, sizeof(WsStartupLock));
    memset(&WsRasHelperLock, 0, sizeof(WsRasHelperLock));
    return DllMain(LIBRARY, DLL_PROCESS_ATTACH, NULL);
}

/* The system starts a new process, the memory of the last one is gone */
static void
Begin(void)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Blocks); Index++)
    {
        free(Blocks[Index]);
        Blocks[Index] = NULL;
    }

    memset(&Held, 0, sizeof(Held));
    memset(SlotValues, 0, sizeof(SlotValues));
    memset(SlotUsed, 0, sizeof(SlotUsed));
    for (Index = 0; Index < USED_SLOTS; Index++)
        SlotUsed[Index] = TRUE;

    Me = 0;
    Provider.DllHandle = HELPER;
    Entry.Provider = &Provider;
    Entry.RefCount = 1;
}

#define CHECK_NOTHING_HELD(What) do { \
    HOST_CHECK_MSG(Held.Slots == 0, "%s: %d TLS slots stay", What, (int)Held.Slots); \
    HOST_CHECK_MSG(Held.Locks == 0, "%s: %d critical sections stay", What, (int)Held.Locks); \
    HOST_CHECK_MSG(Held.Handles == 0, "%s: %d handles stay", What, (int)Held.Handles); \
    HOST_CHECK_MSG(Held.Blocks == 0, "%s: %d blocks stay", What, (int)Held.Blocks); \
    HOST_CHECK_MSG(Held.BadLocks == 0, "%s: %d uses of a lock that is not there", What, (int)Held.BadLocks); } while (0)

static void
TestLoadAndUnload(void)
{
    int Round, Failed = 0;

    Begin();
    for (Round = 0; Round < 2 * SLOTS; Round++)
    {
        Failed += !Map();
        DllMain(LIBRARY, DLL_PROCESS_DETACH, UNLOADED);
    }

    HOST_CHECK_MSG(!Failed, "%d of %d loads failed", Failed, Round);
    CHECK_NOTHING_HELD("loaded only");
    HOST_CHECK(WsDllHandle == NULL);
}

static void
TestStartAndUnload(void)
{
    PWSSOCKET Socket;
    WSADATA Data;

    Begin();
    HOST_CHECK(Map());
    HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
    HOST_CHECK(WSACleanup() == 0);
    HOST_CHECK(Held.ProviderCleanups == 1);
    DllMain(LIBRARY, DLL_PROCESS_DETACH, UNLOADED);
    CHECK_NOTHING_HELD("started and cleaned up");

    Begin();
    HOST_CHECK(Map());
    HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
    HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
    HOST_CHECK(WsSlowProlog() == 0);
    Socket = WsSockAllocate();
    HOST_CHECK(WsSockInitialize(Socket, &Entry) == 0);
    HOST_CHECK(WsSockAssociateHandle(Socket, SOCKET_HANDLE, TRUE) == 0);
    WsSockDereference(Socket);
    DllMain(LIBRARY, DLL_PROCESS_DETACH, UNLOADED);
    HOST_CHECK(Held.ProviderCleanups == 1);
    HOST_CHECK(Entry.RefCount == 1);
    CHECK_NOTHING_HELD("in use");
    HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == WSASYSNOTREADY);
}

static void
TestThreadEnd(void)
{
    WSADATA Data;
    LONG Handles, Blocks;

    Begin();
    HOST_CHECK(Map());
    HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
    Handles = Held.Handles;
    Blocks = Held.Blocks;

    Me = 1;
    DllMain(LIBRARY, DLL_THREAD_ATTACH, NULL);
    HOST_CHECK(WsSlowProlog() == 0);
    HOST_CHECK(Held.Handles == Handles + 1 && Held.Blocks == Blocks + 1);
    DllMain(LIBRARY, DLL_THREAD_DETACH, NULL);
    HOST_CHECK(Held.Handles == Handles && Held.Blocks == Blocks);
    DllMain(LIBRARY, DLL_THREAD_DETACH, NULL);
    HOST_CHECK(Held.Handles == Handles && Held.Blocks == Blocks);

    Me = 0;
    DllMain(LIBRARY, DLL_PROCESS_DETACH, UNLOADED);
    CHECK_NOTHING_HELD("a thread came and went");
}

static void
TestPairs(void)
{
    LONG Handles = 0, Blocks = 0, Locks = 0;
    WSADATA Data;
    int Round;

    Begin();
    HOST_CHECK(Map());
    for (Round = 0; Round < 10; Round++)
    {
        HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
        HOST_CHECK(WSACleanup() == 0);
        if (Round == 0)
        {
            Handles = Held.Handles;
            Blocks = Held.Blocks;
            Locks = Held.Locks;
        }
    }

    HOST_CHECK_MSG(Held.Handles == Handles, "%d handles more", (int)(Held.Handles - Handles));
    HOST_CHECK(Held.Blocks == Blocks && Held.Locks == Locks);
    DllMain(LIBRARY, DLL_PROCESS_DETACH, UNLOADED);
    CHECK_NOTHING_HELD("ten pairs");
}

static void
TestProcessEnd(void)
{
    PWSSOCKET Socket;
    WSADATA Data;

    Begin();
    HOST_CHECK(Map());
    HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
    HOST_CHECK(WsSlowProlog() == 0);
    Socket = WsSockAllocate();
    HOST_CHECK(WsSockInitialize(Socket, &Entry) == 0);
    HOST_CHECK(WsSockAssociateHandle(Socket, SOCKET_HANDLE, TRUE) == 0);

    GoneInLookup = TRUE;
    HOST_CHECK(WsSockGetSocket(SOCKET_HANDLE) == Socket);
    GoneInLookup = FALSE;

    Held.Entered = Held.Frees = Held.Waits = 0;
    DllMain(LIBRARY, DLL_PROCESS_DETACH, PROCESS_END);
    HOST_CHECK_MSG(Held.Waits == 0, "waits for a thread that is gone");
    HOST_CHECK_MSG(Held.Entered == 0, "%d locks taken", (int)Held.Entered);
    HOST_CHECK_MSG(Held.Frees == 0, "%d blocks freed", (int)Held.Frees);
    HOST_CHECK_MSG(Held.ProviderCleanups == 0, "the provider is called");
    HOST_CHECK(Held.BadLocks == 0);

    /* The libraries that go after this one may still call */
    HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == WSASYSNOTREADY);
    HOST_CHECK(WSACleanup() == SOCKET_ERROR);
    HOST_CHECK(WsSlowProlog() != 0);
    HOST_CHECK_MSG(Held.BadLocks == 0, "%d uses of a lock that is not there", (int)Held.BadLocks);
}

static void
TestFailures(void)
{
    WSADATA Data;
    LONG Left, Blocks, Handles, Locks;
    INT Error;

    Begin();
    SlotLimit = USED_SLOTS;
    HOST_CHECK(!Map());
    HOST_CHECK_MSG(Held.Locks == 0, "%d critical sections stay", (int)Held.Locks);
    /* The loader calls a library that did not want to be loaded once more */
    DllMain(LIBRARY, DLL_PROCESS_DETACH, UNLOADED);
    CHECK_NOTHING_HELD("no TLS slot");
    SlotLimit = SLOTS;

    Begin();
    HOST_CHECK(Map());
    HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
    HOST_CHECK_MSG(!SeenWhileStarting, "other threads see a process without its catalogs");
    HOST_CHECK(WSACleanup() == 0);
    Blocks = Held.Blocks;
    Handles = Held.Handles;
    Locks = Held.Locks;

    NamespaceError = WSASYSCALLFAILURE;
    HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == WSASYSCALLFAILURE);
    HOST_CHECK(WsGetProcess() == NULL);
    HOST_CHECK_MSG(Held.Handles == Handles, "%d handles more", (int)(Held.Handles - Handles));
    NamespaceError = 0;

    for (Left = 0; Left < 2; Left++)
    {
        EventsLeft = Left;
        Error = WSAStartup(MAKEWORD(2, 2), &Data);
        EventsLeft = NO_LIMIT;
        HOST_CHECK_MSG(Error == ERROR_NO_SYSTEM_RESOURCES, "%d events: %d", (int)Left, Error);
        HOST_CHECK(WsGetProcess() == NULL);
        HOST_CHECK_MSG(Held.Handles == Handles, "%d handles more", (int)(Held.Handles - Handles));
    }

    WsSockCleanup();
    for (Left = 1; Left < 4; Left++)
    {
        AllocationsLeft = Left;
        Error = WSAStartup(MAKEWORD(2, 2), &Data);
        AllocationsLeft = NO_LIMIT;
        HOST_CHECK_MSG(Error == WSA_NOT_ENOUGH_MEMORY, "%d allocations: %d", (int)Left, Error);
        HOST_CHECK(WsGetProcess() == NULL);
        WsSockCleanup();
    }

    HOST_CHECK_MSG(Held.Handles == Handles, "%d handles more", (int)(Held.Handles - Handles));
    HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
    HOST_CHECK(WSACleanup() == 0);
    HOST_CHECK(Held.Blocks == Blocks && Held.Locks == Locks);
    DllMain(LIBRARY, DLL_PROCESS_DETACH, UNLOADED);
    CHECK_NOTHING_HELD("failed starts");
}

static void
TestSocketHandles(void)
{
    static const struct { BOOLEAN IsProvider; BOOL Helper; LONG Closed; } Cases[] =
    {
        { FALSE, TRUE, 1 }, { TRUE, TRUE, 0 }, { FALSE, FALSE, 0 }, { TRUE, FALSE, 0 }
    };
    PWSSOCKET Socket;
    WSADATA Data;
    int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Begin();
        HOST_CHECK(Map());
        HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
        Socket = WsSockAllocate();
        HOST_CHECK(WsSockInitialize(Socket, &Entry) == 0);
        HOST_CHECK(WsSockAssociateHandle(Socket, SOCKET_HANDLE, Cases[Index].IsProvider) == 0);
        WsSockDereference(Socket);
        WsGetProcess()->HandleHelper = Cases[Index].Helper ? HANDLE_HELPER : NULL;
        HOST_CHECK(WSACleanup() == 0);
        HOST_CHECK_MSG(Held.SocketHandles == -Cases[Index].Closed, "case %d: %d", Index, (int)Held.SocketHandles);
        DllMain(LIBRARY, DLL_PROCESS_DETACH, UNLOADED);
        CHECK_NOTHING_HELD("a socket");
    }
}

static void
TestVersion(void)
{
    static const struct { WORD First, Second, Result; } Cases[] =
    {
        { MAKEWORD(2, 2), MAKEWORD(2, 2), MAKEWORD(2, 2) }, { MAKEWORD(2, 2), MAKEWORD(1, 1), MAKEWORD(1, 1) },
        { MAKEWORD(1, 1), MAKEWORD(2, 2), MAKEWORD(1, 1) }, { MAKEWORD(2, 1), MAKEWORD(2, 0), MAKEWORD(2, 0) },
        { MAKEWORD(1, 1), MAKEWORD(1, 0), MAKEWORD(1, 0) }, { MAKEWORD(1, 1), MAKEWORD(2, 0), MAKEWORD(1, 1) }
    };
    WSADATA Data;
    int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Begin();
        HOST_CHECK(Map());
        HOST_CHECK(WSAStartup(Cases[Index].First, &Data) == 0);
        HOST_CHECK(WSAStartup(Cases[Index].Second, &Data) == 0);
        HOST_CHECK_MSG(WsGetProcess()->Version == Cases[Index].Result, "case %d: %x", Index, (int)WsGetProcess()->Version);
        DllMain(LIBRARY, DLL_PROCESS_DETACH, UNLOADED);
    }
}

static void
TestTableSettings(void)
{
    static const struct { NT_PRODUCT_TYPE Product; DWORD Processors; LONG Buckets, Spin; DWORD Mask, SpinCount; } Cases[] =
    {
        { NtProductWinNt, 1, -1, -1, 7, 0 }, { NtProductWinNt, 2, -1, -1, 7, 2000 },
        { NtProductServer, 2, -1, -1, 31, 2000 }, { NtProductLanManNt, 1, -1, -1, 31, 0 },
        { NtProductWinNt, 2, 16, 100, 15, 100 }, { NtProductWinNt, 2, 31, 8000, 15, 8000 },
        { NtProductWinNt, 2, 64, 8001, 31, 8000 }, { NtProductWinNt, 2, 1, 0, 7, 0 },
        { NtProductWinNt, 1, 16, 100, 15, 0 }, { NtProductServer, 2, 128, -1, 127, 2000 },
        { NtProductServer, 2, 300, -1, 255, 2000 }, { NtProductServer, 2, 8, -1, 31, 2000 },
        { NtProductWinNt, 2, 512, -1, 7, 2000 }, { NtProductServer, 2, 0, -1, 31, 2000 }
    };
    PWAH_HANDLE_TABLE Table;
    int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Begin();
        Product = Cases[Index].Product;
        Processors = Cases[Index].Processors;
        HasBuckets = Cases[Index].Buckets >= 0;
        HasSpin = Cases[Index].Spin >= 0;
        BucketValue = Cases[Index].Buckets;
        SpinValue = Cases[Index].Spin;
        gdwSpinCount = 0;
        HOST_CHECK(Map());
        HOST_CHECK(WahCreateHandleContextTable(&Table) == ERROR_SUCCESS);
        HOST_CHECK_MSG(gHandleToIndexMask == Cases[Index].Mask, "case %d: mask %u", Index, (unsigned)gHandleToIndexMask);
        HOST_CHECK_MSG(gdwSpinCount == Cases[Index].SpinCount, "case %d: spin %u", Index, (unsigned)gdwSpinCount);
        WahDestroyHandleContextTable(Table);
        DllMain(LIBRARY, DLL_PROCESS_DETACH, UNLOADED);
        CHECK_NOTHING_HELD("a table");
    }

    HasBuckets = HasSpin = FALSE;
}

int
main(void)
{
    WSASetLastError(WSAEFAULT);
    HOST_CHECK(WSAGetLastError() == WSAEFAULT && LastError == WSAEFAULT);

    TestLoadAndUnload();
    TestStartAndUnload();
    TestThreadEnd();
    TestPairs();
    TestProcessEnd();
    TestFailures();
    TestSocketHandles();
    TestVersion();
    TestTableSettings();
    Begin();
    return HOST_CHECK_DONE();
}
