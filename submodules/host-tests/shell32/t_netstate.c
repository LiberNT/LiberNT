/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Network folder never waits for a server, and does not log on to ask for its state
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <hostcheck.h>
#include <setjmp.h>
#include "dll/win32/shell32/netstate.c"

#define THREAD ((HANDLE)(ULONG_PTR)0x30)
#define MODULE ((HMODULE)(ULONG_PTR)0x40)

typedef enum { Refused, Silent, Accepts, AcceptsLate } HOST;

static jmp_buf ThreadEnd;
static ULONG Threads, Handles, Modules, Notices, Asked, Sockets, Lists, Started;
static BOOL InThread, NoThread, NoModule, NoWinsock, Locked, NoSpace;
static HOST Server = Accepts;
static ULONGLONG Now = 1000, FreeSpace = 40;
static PCWSTR KnownAddress, AnsweringHost;
static WCHAR LastHost[4][64];
static ULONG Hosts, NonBlockingSockets;
static ADDRINFOW Found;
static VOID (*WhileAsking)(VOID);

VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { HOST_CHECK(!Locked); Locked = TRUE; }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { HOST_CHECK(Locked); Locked = FALSE; }
ULONGLONG WINAPI GetTickCount64(VOID) { return Now; }
BOOL WINAPI CloseHandle(HANDLE Handle) { HOST_CHECK(Handle == THREAD); Handles--; return TRUE; }
BOOL WINAPI FreeLibrary(HMODULE Module) { HOST_CHECK(Module == MODULE); Modules--; return TRUE; }
VOID WINAPI FreeLibraryAndExitThread(HMODULE Module, DWORD Code) { HOST_CHECK(InThread); FreeLibrary(Module); longjmp(ThreadEnd, 1); }

BOOL WINAPI GetModuleHandleExW(DWORD Flags, LPCWSTR Name, HMODULE *Module)
{
    HOST_CHECK(Flags == GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS && !Locked);
    if (NoModule)
        return FALSE;
    Modules++;
    *Module = MODULE;
    return TRUE;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, LPVOID Context,
                           DWORD Flags, LPDWORD Id)
{
    HOST_CHECK(!Locked && Start == NetStateThread && Context == MODULE);
    if (NoThread)
        return NULL;
    Threads++;
    Started++;
    Handles++;
    return THREAD;
}

static VOID Ask(VOID)
{
    HOST_CHECK(!Locked);
    HOST_CHECK_MSG(InThread, "the caller waits for the server");
}

BOOL SmbcServersAddress(const WCHAR *Name, WCHAR *Address, ULONG Chars, PBOOL ByHand)
{
    Ask();
    if (KnownAddress == NULL)
        return FALSE;
    wcscpy(Address, KnownAddress);
    return TRUE;
}

int WSAAPI WSAStartup(WORD Version, LPWSADATA Data) { Ask(); return NoWinsock ? WSASYSNOTREADY : 0; }
int WSAAPI WSACleanup(VOID) { HOST_CHECK(Sockets == 0 && Lists == 0); return 0; }
int WSAAPI WSAGetLastError(VOID) { return Server == Refused ? WSAECONNREFUSED : WSAEWOULDBLOCK; }

INT WSAAPI GetAddrInfoW(PCWSTR Name, PCWSTR Service, const ADDRINFOW *Hints, PADDRINFOW *Result)
{
    Ask();
    HOST_CHECK(!wcscmp(Service, L"445") && Hints->ai_family == AF_UNSPEC && Hints->ai_socktype == SOCK_STREAM);
    wcscpy(LastHost[Hosts++ % 4], Name);
    if (AnsweringHost != NULL && wcscmp(AnsweringHost, Name) != 0)
        return WSAHOST_NOT_FOUND;
    Lists++;
    *Result = &Found;
    return 0;
}

VOID WSAAPI FreeAddrInfoW(PADDRINFOW Info) { HOST_CHECK(Info == &Found); Lists--; }
SOCKET WSAAPI socket(int Family, int Type, int Protocol) { Sockets++; return 5; }
int WSAAPI closesocket(SOCKET Socket) { HOST_CHECK(Socket == 5); Sockets--; return 0; }
int WSAAPI ioctlsocket(SOCKET Socket, LONG Command, u_long *Value) { NonBlockingSockets += Command == FIONBIO && *Value; return 0; }
int WSAAPI connect(SOCKET Socket, const struct sockaddr *Name, int Length) { Ask(); Asked++; if (WhileAsking) WhileAsking(); return Server == Accepts ? 0 : SOCKET_ERROR; }
int WSAAPI __WSAFDIsSet(SOCKET Socket, fd_set *Set) { return Set->fd_count == 1 && Set->fd_array[0] == Socket; }

int WSAAPI select(int Count, fd_set *Read, fd_set *Write, fd_set *Except, const struct timeval *Timeout)
{
    HOST_CHECK(Timeout->tv_sec == 3 && Timeout->tv_usec == 0);
    if (Server == Silent)
        return 0;
    if (Server == AcceptsLate)
        Except->fd_count = 0;
    else
        Write->fd_count = 0;
    return 1;
}

BOOL WINAPI GetDiskFreeSpaceExW(LPCWSTR Root, PULARGE_INTEGER Free, PULARGE_INTEGER Total, PULARGE_INTEGER AllFree)
{
    Ask();
    Asked++;
    HOST_CHECK(!wcscmp(Root, L"\\\\nas\\data\\"));
    if (NoSpace)
        return FALSE;
    Free->QuadPart = FreeSpace;
    Total->QuadPart = 100;
    return TRUE;
}

VOID WINAPI SHChangeNotify(LONG Event, UINT Flags, LPCVOID First, LPCVOID Second)
{
    HOST_CHECK(!Locked && Event == SHCNE_FREESPACE && Flags == SHCNF_DWORD && First == NULL && Second == NULL);
    Notices++;
}

static VOID Run(VOID)
{
    HOST_CHECK(Threads != 0);
    InThread = TRUE;
    if (!setjmp(ThreadEnd))
        NetStateThread(MODULE);
    InThread = FALSE;
    Threads--;
}

static VOID Check(int Line, PCWSTR Name, BOOL Known, NET_REACH Reach, ULONGLONG Free, ULONG ExpectedThreads)
{
    NET_STATE State;
    BOOL Result;

    memset(&State, 0xCC, sizeof(State));
    Result = NetGetState(Name, &State);
    HOST_CHECK_MSG(Result == Known && State.Reach == Reach && State.FreeBytes == Free &&
                   State.TotalBytes == (Free != 0 ? 100 : 0), "line %d: known %d, reach %d, %u free of %u", Line, Result,
                   State.Reach, (unsigned)State.FreeBytes, (unsigned)State.TotalBytes);
    HOST_CHECK_MSG(Threads == ExpectedThreads, "line %d: %u threads", Line, (unsigned)Threads);
    HOST_CHECK(Handles == 0 && Modules == Threads && NetThreads == Threads && !Locked);
}

static VOID AskAgain(VOID)
{
    NET_STATE State;

    /* a view that draws while the server is asked gets the old answer, and no second question */
    HOST_CHECK(NetGetState(L"\\\\NAS", &State) && State.Reach == NetReachOnline);
    HOST_CHECK(NetThreads == 1);
}

static VOID TestServer(VOID)
{
    Check(__LINE__, L"\\\\nas", FALSE, NetReachUnknown, 0, 1);
    Check(__LINE__, L"\\\\NAS", FALSE, NetReachUnknown, 0, 1);
    HOST_CHECK(Notices == 0 && Asked == 0);
    Run();
    HOST_CHECK(Notices == 1 && Asked == 1 && NonBlockingSockets == 1);
    HOST_CHECK(!wcscmp(LastHost[0], L"nas"));
    Check(__LINE__, L"\\\\nas", TRUE, NetReachOnline, 0, 0);

    /* asked again after the lifetime; the same answer is not announced */
    Now += NET_STATE_LIFETIME_MS - 1;
    Check(__LINE__, L"\\\\nas", TRUE, NetReachOnline, 0, 0);
    Now++;
    Check(__LINE__, L"\\\\nas", TRUE, NetReachOnline, 0, 1);
    WhileAsking = AskAgain;
    Run();
    WhileAsking = NULL;
    HOST_CHECK(Notices == 1 && Asked == 2);

    /* the three ways a server is not there or answers late */
    Now += NET_STATE_LIFETIME_MS;
    Server = Refused;
    Check(__LINE__, L"\\\\nas", TRUE, NetReachOnline, 0, 1);
    Run();
    HOST_CHECK(Notices == 2);
    Check(__LINE__, L"\\\\nas", TRUE, NetReachOffline, 0, 0);
    Now += NET_STATE_LIFETIME_MS;
    Server = AcceptsLate;
    Check(__LINE__, L"\\\\nas", TRUE, NetReachOffline, 0, 1);
    Run();
    HOST_CHECK(Notices == 3);
    Check(__LINE__, L"\\\\nas", TRUE, NetReachOnline, 0, 0);
    Now += NET_STATE_LIFETIME_MS;
    Server = Silent;
    Check(__LINE__, L"\\\\nas", TRUE, NetReachOnline, 0, 1);
    Run();
    Check(__LINE__, L"\\\\nas", TRUE, NetReachOffline, 0, 0);
    Server = Accepts;
}

static VOID TestAddress(VOID)
{
    /* the address that the client learned comes first, and the name where the server has moved */
    KnownAddress = L"192.0.2.9";
    Hosts = 0;
    Check(__LINE__, L"\\\\known", FALSE, NetReachUnknown, 0, 1);
    Run();
    HOST_CHECK(Hosts == 1 && !wcscmp(LastHost[0], L"192.0.2.9"));
    Check(__LINE__, L"\\\\known", TRUE, NetReachOnline, 0, 0);
    AnsweringHost = L"moved";
    Hosts = 0;
    Check(__LINE__, L"\\\\moved", FALSE, NetReachUnknown, 0, 1);
    Run();
    HOST_CHECK(Hosts == 2 && !wcscmp(LastHost[1], L"moved"));
    Check(__LINE__, L"\\\\moved", TRUE, NetReachOnline, 0, 0);
    AnsweringHost = KnownAddress = NULL;
    NoWinsock = TRUE;
    Check(__LINE__, L"\\\\nowinsock", FALSE, NetReachUnknown, 0, 1);
    Run();
    Check(__LINE__, L"\\\\nowinsock", TRUE, NetReachOffline, 0, 0);
    NoWinsock = FALSE;
}

static VOID TestShare(VOID)
{
    Check(__LINE__, L"\\\\nas\\data", FALSE, NetReachUnknown, 0, 1);
    Run();
    Check(__LINE__, L"\\\\nas\\data", TRUE, NetReachOnline, 40, 0);
    Now += NET_STATE_LIFETIME_MS;
    NoSpace = TRUE;
    Check(__LINE__, L"\\\\nas\\data", TRUE, NetReachOnline, 40, 1);
    Run();
    Check(__LINE__, L"\\\\nas\\data", TRUE, NetReachUnknown, 0, 0);
    NoSpace = FALSE;
}

static VOID TestNoThread(VOID)
{
    NoThread = TRUE;
    Check(__LINE__, L"\\\\later", FALSE, NetReachUnknown, 0, 0);
    NoThread = FALSE;
    NoModule = TRUE;
    Check(__LINE__, L"\\\\later", FALSE, NetReachUnknown, 0, 0);
    NoModule = FALSE;
    Check(__LINE__, L"\\\\later", FALSE, NetReachUnknown, 0, 1);

    /* a thread that runs takes the question of the one that did not start */
    NoThread = TRUE;
    Check(__LINE__, L"\\\\later2", FALSE, NetReachUnknown, 0, 1);
    NoThread = FALSE;
    Run();
    Check(__LINE__, L"\\\\later", TRUE, NetReachOnline, 0, 0);
    Check(__LINE__, L"\\\\later2", TRUE, NetReachOnline, 0, 0);
}

static VOID TestMany(VOID)
{
    WCHAR Name[32];
    ULONG i, Before = Asked;

    Now += NET_STATE_LIFETIME_MS;
    for (i = 0; i < NET_STATE_NAMES; i++)
    {
        StringCchPrintfW(Name, ARRAYSIZE(Name), L"\\\\s%u", (unsigned)i);
        Check(__LINE__, Name, FALSE, NetReachUnknown, 0, min(i + 1, NET_STATE_THREADS));
    }
    /* no room while every name is waiting */
    Check(__LINE__, L"\\\\more", FALSE, NetReachUnknown, 0, NET_STATE_THREADS);
    Run();
    HOST_CHECK(Asked == Before + NET_STATE_NAMES);
    while (Threads != 0)
        Run();
    HOST_CHECK(Asked == Before + NET_STATE_NAMES && NetThreads == 0);
    Now++;
    Check(__LINE__, L"\\\\s0", TRUE, NetReachOnline, 0, 0);

    /* the name that was not used for the longest time makes room */
    Now++;
    Check(__LINE__, L"\\\\more", FALSE, NetReachUnknown, 0, 1);
    Run();
    Check(__LINE__, L"\\\\s0", TRUE, NetReachOnline, 0, 0);
    Check(__LINE__, L"\\\\more", TRUE, NetReachOnline, 0, 0);
}

static VOID TestWrongNames(VOID)
{
    WCHAR Long[MAX_PATH + 8];
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Long) - 1; i++)
        Long[i] = i < 2 ? L'\\' : L'a';
    Long[i] = 0;
    Check(__LINE__, L"", FALSE, NetReachUnknown, 0, 0);
    Check(__LINE__, L"C:\\", FALSE, NetReachUnknown, 0, 0);
    Check(__LINE__, L"\\\\", FALSE, NetReachUnknown, 0, 0);
    Check(__LINE__, Long, FALSE, NetReachUnknown, 0, 0);
}

int main(void)
{
    TestServer();
    TestAddress();
    TestShare();
    TestNoThread();
    TestMany();
    TestWrongNames();
    HOST_CHECK(Threads == 0 && Handles == 0 && Modules == 0);
    return HOST_CHECK_DONE();
}
