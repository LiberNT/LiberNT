/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Results, cancellation and cleanup of WSAAsyncGetProtoByName and its relatives
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"

#include <winuser.h>

#define ANSWER       (WM_USER + 5)
#define UNKNOWN_TASK ((HANDLE)(ULONG_PTR)0x7FFFFFF0)
#define UNTOUCHED    0xCC
#define UDP_NUMBER   17
#define FTP_PORT     21
#define REQUESTS     100
#define PATIENCE     10000
#define QUIET        500

typedef enum { ProtocolByName, ProtocolByNumber, ServiceByName, ServiceByPort, HostByName, HostByAddress, LookupCount } LOOKUP;

static const char *const Names[LookupCount] =
{
    "protocol by name", "protocol by number", "service by name", "service by port", "host by name", "host by address"
};
static const char LocalAddress[4] = { 127, 0, 0, 1 };
static HWND Window;
static DECLSPEC_ALIGN(16) char Buffer[4096];
static int (WSAAPI *SetPostRoutine)(PVOID Routine);
static HANDLE Posting, GoOn;
static LONG Hold;

static HANDLE
Ask(LOOKUP Lookup, int Length)
{
    switch (Lookup)
    {
        case ProtocolByName:
            return WSAAsyncGetProtoByName(Window, ANSWER, "udp", Buffer, Length);
        case ProtocolByNumber:
            return WSAAsyncGetProtoByNumber(Window, ANSWER, UDP_NUMBER, Buffer, Length);
        case ServiceByName:
            return WSAAsyncGetServByName(Window, ANSWER, "ftp", "tcp", Buffer, Length);
        case ServiceByPort:
            return WSAAsyncGetServByPort(Window, ANSWER, htons(FTP_PORT), "tcp", Buffer, Length);
        case HostByName:
            return WSAAsyncGetHostByName(Window, ANSWER, "localhost", Buffer, Length);
        default:
            return WSAAsyncGetHostByAddr(Window, ANSWER, LocalAddress, sizeof(LocalAddress), AF_INET, Buffer, Length);
    }
}

static BOOL
WaitForAnswer(MSG *Message, DWORD Milliseconds)
{
    DWORD Start = GetTickCount();

    do
    {
        if (PeekMessageW(Message, Window, ANSWER, ANSWER, PM_REMOVE))
            return TRUE;

        Sleep(1);
    } while (GetTickCount() - Start < Milliseconds);

    return FALSE;
}

static ULONG
SizeOfList(char **List)
{
    ULONG Size = sizeof(*List);

    for (; *List; List++)
        Size += sizeof(*List) + (ULONG)strlen(*List) + 1;

    return Size;
}

/* The size of the structure and of everything it points to, 0 if this system does not know the answer */
static ULONG
SizeOfAnswer(LOOKUP Lookup)
{
    struct protoent *Protocol;
    struct servent *Service;
    struct hostent *Host;
    ULONG Size, Index;

    switch (Lookup)
    {
        case ProtocolByName:
        case ProtocolByNumber:
            Protocol = getprotobynumber(UDP_NUMBER);
            return Protocol ? sizeof(*Protocol) + (ULONG)strlen(Protocol->p_name) + 1 + SizeOfList(Protocol->p_aliases) : 0;

        case ServiceByName:
        case ServiceByPort:
            Service = getservbyport(htons(FTP_PORT), "tcp");
            return Service ? sizeof(*Service) + (ULONG)strlen(Service->s_name) + 1 + (ULONG)strlen(Service->s_proto) + 1 +
                             SizeOfList(Service->s_aliases) : 0;

        default:
            Host = Lookup == HostByName ? gethostbyname("localhost") : gethostbyaddr(LocalAddress, sizeof(LocalAddress), AF_INET);
            if (!Host)
                return 0;

            Size = sizeof(*Host) + (ULONG)strlen(Host->h_name) + 1 + SizeOfList(Host->h_aliases) + sizeof(char *);
            for (Index = 0; Host->h_addr_list[Index]; Index++)
                Size += sizeof(char *) + Host->h_length;

            return (Size + 7) & ~7;
    }
}

static BOOL
IsInside(const void *Pointer, ULONG Size)
{
    return (const char *)Pointer >= Buffer && (const char *)Pointer < Buffer + Size;
}

static void
CheckContents(LOOKUP Lookup, ULONG Size)
{
    struct protoent *Protocol = (PVOID)Buffer, *RealProtocol;
    struct servent *Service = (PVOID)Buffer, *RealService;
    struct hostent *Host = (PVOID)Buffer;

    if (Lookup == ProtocolByName || Lookup == ProtocolByNumber)
    {
        ok(IsInside(Protocol->p_name, Size) && IsInside(Protocol->p_aliases, Size), "%s: pointers out of the buffer\n", Names[Lookup]);
        ok_int(Protocol->p_proto, UDP_NUMBER);
        RealProtocol = getprotobynumber(UDP_NUMBER);
        if (IsInside(Protocol->p_name, Size) && IsInside(Protocol->p_aliases, Size) && RealProtocol)
        {
            ok_str(Protocol->p_name, RealProtocol->p_name);
            ok_long(SizeOfList(Protocol->p_aliases), SizeOfList(RealProtocol->p_aliases));
        }
    }
    else if (Lookup == ServiceByName || Lookup == ServiceByPort)
    {
        ok(IsInside(Service->s_name, Size) && IsInside(Service->s_aliases, Size), "%s: pointers out of the buffer\n", Names[Lookup]);
        ok(IsInside(Service->s_proto, Size), "%s: the protocol is at %p\n", Names[Lookup], Service->s_proto);
        ok_int(Service->s_port, htons(FTP_PORT));
        RealService = getservbyport(htons(FTP_PORT), "tcp");
        if (IsInside(Service->s_name, Size) && RealService)
            ok_str(Service->s_name, RealService->s_name);
        if (IsInside(Service->s_proto, Size))
            ok_str(Service->s_proto, "tcp");
    }
    else
    {
        ok(IsInside(Host->h_name, Size) && IsInside(Host->h_aliases, Size) && IsInside(Host->h_addr_list, Size),
           "%s: pointers out of the buffer\n", Names[Lookup]);
        ok_int(Host->h_addrtype, AF_INET);
        ok_int(Host->h_length, 4);
        if (IsInside(Host->h_addr_list, Size))
            ok(IsInside(Host->h_addr_list[0], Size), "%s: the first address is at %p\n", Names[Lookup], Host->h_addr_list[0]);
    }
}

static void
CheckAnswer(LOOKUP Lookup, int Length, ULONG Size)
{
    ULONG Written = min((ULONG)Length, Size), Index, Changed = 0;
    LPARAM Expected = WSAMAKEASYNCREPLY(Size, (ULONG)Length < Size ? WSAENOBUFS : 0);
    MSG Message;
    HANDLE Task;

    memset(Buffer, UNTOUCHED, sizeof(Buffer));
    Task = Ask(Lookup, Length);
    ok(Task != NULL, "%s, %d bytes: error %d\n", Names[Lookup], Length, WSAGetLastError());
    if (!Task)
        return;

    if (!WaitForAnswer(&Message, PATIENCE))
    {
        ok(FALSE, "%s, %d bytes: no answer\n", Names[Lookup], Length);
        return;
    }

    ok((HANDLE)Message.wParam == Task, "%s, %d bytes: answer for %Ix, not %p\n", Names[Lookup], Length, (size_t)Message.wParam, Task);
    ok(Message.lParam == Expected, "%s, %d bytes: size %u error %u, expected %lu bytes\n", Names[Lookup], Length,
       WSAGETASYNCBUFLEN(Message.lParam), WSAGETASYNCERROR(Message.lParam), Size);

    for (Index = Written; Index < sizeof(Buffer); Index++)
        Changed += (UCHAR)Buffer[Index] != UNTOUCHED;

    ok(!Changed, "%s, %d bytes: %lu bytes changed behind the buffer\n", Names[Lookup], Length, Changed);
    if (Message.lParam == Expected && Written == Size)
        CheckContents(Lookup, Size);
}

static void
TestAnswers(void)
{
    LOOKUP Lookup;
    ULONG Size;

    for (Lookup = 0; Lookup < LookupCount; Lookup++)
    {
        Size = SizeOfAnswer(Lookup);
        if (!Size)
        {
            skip("%s: no answer, error %d\n", Names[Lookup], WSAGetLastError());
            continue;
        }

        CheckAnswer(Lookup, sizeof(Buffer), Size);
        CheckAnswer(Lookup, -1, Size);
        CheckAnswer(Lookup, Size, Size);
        CheckAnswer(Lookup, Size - 1, Size);
        CheckAnswer(Lookup, sizeof(struct hostent) + sizeof(char *), Size);
        CheckAnswer(Lookup, sizeof(struct hostent), Size);
        CheckAnswer(Lookup, sizeof(char *), Size);
        CheckAnswer(Lookup, 1, Size);
        CheckAnswer(Lookup, 0, Size);
    }
}

static void
CheckUnknown(const char *What, HANDLE Task)
{
    MSG Message;

    ok(Task != NULL, "%s: error %d\n", What, WSAGetLastError());
    if (!Task)
        return;

    if (!WaitForAnswer(&Message, PATIENCE))
    {
        ok(FALSE, "%s: no answer\n", What);
        return;
    }

    ok((HANDLE)Message.wParam == Task, "%s: answer for %Ix, not %p\n", What, (size_t)Message.wParam, Task);
    ok(Message.lParam == WSAMAKEASYNCREPLY(0, WSANO_DATA), "%s: size %u error %u\n", What, WSAGETASYNCBUFLEN(Message.lParam),
       WSAGETASYNCERROR(Message.lParam));
    ok((UCHAR)Buffer[0] == UNTOUCHED, "%s: the buffer has changed\n", What);
}

/* A system without the file of the services cannot tell whether it knows one */
static BOOL
HasServices(void)
{
    return getservbyname("ftp", "tcp") || WSAGetLastError() != WSANO_RECOVERY;
}

static void
TestUnknownNames(void)
{
    memset(Buffer, UNTOUCHED, sizeof(Buffer));
    CheckUnknown("no such protocol", WSAAsyncGetProtoByName(Window, ANSWER, "no such protocol", Buffer, sizeof(Buffer)));
    if (HasServices())
    {
        CheckUnknown("no such service", WSAAsyncGetServByName(Window, ANSWER, "nosuchservice", "tcp", Buffer, sizeof(Buffer)));
        CheckUnknown("empty service", WSAAsyncGetServByName(Window, ANSWER, "", "tcp", Buffer, sizeof(Buffer)));

        /* The name of a protocol is no service */
        CheckUnknown("service udp", WSAAsyncGetServByName(Window, ANSWER, "udp", "tcp", Buffer, sizeof(Buffer)));
    }
    else
    {
        skip("No file of services\n");
    }

    WSASetLastError(0);
    ok(!WSAAsyncGetHostByAddr(Window, ANSWER, LocalAddress, -1, AF_INET, Buffer, sizeof(Buffer)), "A length of -1 is accepted\n");
    ok_int(WSAGetLastError(), WSAENOBUFS);
}

/* The name is copied with the call. Without a protocol the first service of that name is found */
static void
TestServiceName(void)
{
    struct servent *Service = (PVOID)Buffer;
    char Name[] = "ftp";
    MSG Message;
    HANDLE Task;

    if (!getservbyname("ftp", NULL))
    {
        skip("ftp is unknown, error %d\n", WSAGetLastError());
        return;
    }

    memset(Buffer, UNTOUCHED, sizeof(Buffer));
    Task = WSAAsyncGetServByName(Window, ANSWER, Name, NULL, Buffer, sizeof(Buffer));
    memset(Name, 'x', sizeof(Name) - 1);
    ok(Task != NULL, "Error %d\n", WSAGetLastError());
    if (!WaitForAnswer(&Message, PATIENCE))
    {
        ok(FALSE, "No answer\n");
        return;
    }

    ok_int(WSAGETASYNCERROR(Message.lParam), 0);
    if (!WSAGETASYNCERROR(Message.lParam))
    {
        ok_str(Service->s_name, "ftp");
        ok_int(Service->s_port, htons(FTP_PORT));
    }
}

static void
CheckCancel(const char *When, HANDLE Task, int Error)
{
    int Result;

    WSASetLastError(0);
    Result = WSACancelAsyncRequest(Task);
    ok(Result == (Error ? SOCKET_ERROR : 0), "%s: %d\n", When, Result);
    if (Error)
        ok(WSAGetLastError() == Error, "%s: error %d\n", When, WSAGetLastError());
}

static BOOL WINAPI
PostAnswer(HWND Target, UINT Message, WPARAM Task, LPARAM Reply)
{
    if (InterlockedExchange(&Hold, FALSE))
    {
        SetEvent(Posting);
        WaitForSingleObject(GoOn, PATIENCE);
    }

    return PostMessageW(Target, Message, Task, Reply);
}

/* The thread stops right before it posts the first answer, so all other requests certainly wait */
static BOOL
AskAndHold(HANDLE *Tasks)
{
    ULONG Index, Asked = 0;

    Hold = TRUE;
    SetPostRoutine(PostAnswer);
    for (Index = 0; Index < REQUESTS; Index++)
    {
        Tasks[Index] = Ask(ProtocolByName, sizeof(Buffer));
        Asked += Tasks[Index] != NULL;
    }

    ok(Asked == REQUESTS, "%lu requests accepted\n", Asked);
    ok(WaitForSingleObject(Posting, PATIENCE) == WAIT_OBJECT_0, "The first answer is not posted\n");
    return Asked == REQUESTS;
}

static void
CheckOneAnswer(const char *When, HANDLE Task)
{
    ULONG Answers = 0;
    HANDLE First = NULL;
    MSG Message;

    while (WaitForAnswer(&Message, QUIET))
    {
        if (!Answers++)
            First = (HANDLE)Message.wParam;
    }

    ok(Answers == 1 && First == Task, "%s: %lu answers, the first for %p, not %p\n", When, Answers, First, Task);
}

static void
TestCancel(void)
{
    static HANDLE Tasks[REQUESTS];
    ULONG Index, Cancelled = 0, Answers = 0, Both = 0;
    MSG Message;

    CheckCancel("Without work, no handle", NULL, 0);
    CheckCancel("Without work, unknown handle", UNKNOWN_TASK, WSAEINVAL);
    Tasks[0] = Ask(ProtocolByName, sizeof(Buffer));
    ok(WaitForAnswer(&Message, PATIENCE), "No answer\n");
    CheckCancel("After the answer", Tasks[0], WSAEINVAL);

    for (Index = 0; Index < REQUESTS; Index++)
        Tasks[Index] = Ask(ProtocolByName, sizeof(Buffer));

    for (Index = REQUESTS; Index-- > 0;)
    {
        if (WSACancelAsyncRequest(Tasks[Index]) == 0)
        {
            Cancelled++;
            Tasks[Index] = NULL;
        }
    }

    while (WaitForAnswer(&Message, QUIET))
    {
        Answers++;
        for (Index = 0; Index < REQUESTS && Tasks[Index] != (HANDLE)Message.wParam; Index++);
        Both += Index == REQUESTS;
    }

    ok(Cancelled + Answers == REQUESTS, "%lu cancelled, %lu answered\n", Cancelled, Answers);
    ok(!Both, "%lu answers for cancelled requests\n", Both);
}

static void
TestCancelWaiting(void)
{
    static HANDLE Tasks[REQUESTS];
    ULONG Index, Cancelled = 0;

    if (AskAndHold(Tasks))
    {
        CheckCancel("While it is posted", Tasks[0], WSAEINVAL);
        for (Index = 1; Index < REQUESTS; Index++)
            Cancelled += WSACancelAsyncRequest(Tasks[Index]) == 0;

        ok(Cancelled == REQUESTS - 1, "%lu cancelled\n", Cancelled);
        CheckCancel("A second time", Tasks[1], WSAEINVAL);
    }

    SetEvent(GoOn);
    CheckOneAnswer("Cancelled", Tasks[0]);
    SetPostRoutine(NULL);
}

static void
WaitForEnd(void)
{
    ULONG Index;
    int Error = 0;

    for (Index = 0; Index < PATIENCE / 10 && Error != WSANOTINITIALISED; Index++)
    {
        Sleep(10);
        WSACancelAsyncRequest(UNKNOWN_TASK);
        Error = WSAGetLastError();
    }

    ok_int(Error, WSANOTINITIALISED);
}

/* A free running thread may be done with all requests before the cleanup, or be in the last lookup */
static void
TestCleanup(void)
{
    ULONG Index, Before = 0, After = 0;
    WSADATA Data;
    MSG Message;

    for (Index = 0; Index < REQUESTS; Index++)
        Ask(ProtocolByName, sizeof(Buffer));

    ok_int(WSACleanup(), 0);
    while (PeekMessageW(&Message, Window, ANSWER, ANSWER, PM_REMOVE))
        Before++;
    while (WaitForAnswer(&Message, QUIET))
        After++;

    ok(After <= 1 && Before + After <= REQUESTS, "%lu answers before the cleanup, %lu after\n", Before, After);
    ok_int(WSAStartup(MAKEWORD(2, 2), &Data), 0);
    ok(Ask(ProtocolByName, sizeof(Buffer)) != NULL, "Error %d\n", WSAGetLastError());
    ok(WaitForAnswer(&Message, PATIENCE), "No answer after a new start\n");
}

static void
TestCleanupWaiting(void)
{
    static HANDLE Tasks[REQUESTS];
    WSADATA Data;
    MSG Message;

    AskAndHold(Tasks);
    ok_int(WSACleanup(), 0);
    ok(!PeekMessageW(&Message, Window, ANSWER, ANSWER, PM_REMOVE), "An answer while the thread is held\n");
    SetEvent(GoOn);
    WaitForEnd();
    CheckOneAnswer("Cleaned up", Tasks[0]);
    SetPostRoutine(NULL);

    ok(!Ask(ProtocolByName, sizeof(Buffer)), "A request without WSAStartup\n");
    ok_int(WSAGetLastError(), WSANOTINITIALISED);
    ok_int(WSAStartup(MAKEWORD(2, 2), &Data), 0);
    ok(Ask(ProtocolByName, sizeof(Buffer)) != NULL, "Error %d\n", WSAGetLastError());
    ok(WaitForAnswer(&Message, PATIENCE), "No answer after a new start\n");
}

START_TEST(AsyncLookups)
{
    WSADATA Data;

    Window = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    ok(Window != NULL, "No window, error %lu\n", GetLastError());
    ok_int(WSAStartup(MAKEWORD(2, 2), &Data), 0);
    SetPostRoutine = (PVOID)GetProcAddress(GetModuleHandleW(L"ws2_32.dll"), "WSApSetPostRoutine");
    Posting = CreateEventW(NULL, FALSE, FALSE, NULL);
    GoOn = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(SetPostRoutine && Posting && GoOn, "No way to hold the thread\n");

    CheckCancel("Without a request before", NULL, WSAEINVAL);
    CheckCancel("Without a request before, unknown handle", UNKNOWN_TASK, WSAEINVAL);
    TestAnswers();
    TestUnknownNames();
    TestServiceName();
    TestCancel();
    if (SetPostRoutine && Posting && GoOn)
    {
        TestCancelWaiting();
        TestCleanupWaiting();
    }
    TestCleanup();

    WSACleanup();
    CloseHandle(Posting);
    CloseHandle(GoOn);
    DestroyWindow(Window);
}
