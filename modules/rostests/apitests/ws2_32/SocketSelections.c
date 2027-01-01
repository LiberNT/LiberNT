/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which events and pointers the event, window, set and poll selections take, and how one ends another
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"
#include <winuser.h>

#define BAD ((PVOID)(ULONG_PTR)0x10)
#define NOTICE (WM_USER + 5)
#define CHECK(Expected, Call) \
    do \
    { \
        int Seen = (Call) ? WSAGetLastError() : NO_ERROR; \
        ok(Seen == (Expected), "%s: error %d, expected %d\n", #Call, Seen, (int)(Expected)); \
    } while (0)

static BOOL
Blocks(
    _In_ SOCKET Socket)
{
    DWORD Timeout = 50;
    CHAR Byte;

    setsockopt(Socket, SOL_SOCKET, SO_RCVTIMEO, (PCHAR)&Timeout, sizeof(Timeout));
    return recv(Socket, &Byte, 1, 0) < 0 && WSAGetLastError() == WSAETIMEDOUT;
}

static VOID
Events(VOID)
{
    struct sockaddr_in Name;
    SOCKET Listener = LoopbackListener(&Name), Socket = ConnectLoopback(&Name), Server = accept(Listener, NULL, NULL);
    HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    WSANETWORKEVENTS Found;

    ok(Blocks(Socket), "a new socket does not block\n");
    CHECK(WSAENOTSOCK, WSAEventSelect(INVALID_SOCKET, Event, FD_READ));
    CHECK(WSAEINVAL, WSAEventSelect(Socket, Event, 0x400));
    ok(!Blocks(Socket), "the refused selection left the socket blocking\n");
    CHECK(WSAEINVAL, WSAEventSelect(Socket, NULL, FD_READ));
    CHECK(WSAENOTSOCK, WSAEventSelect(Socket, (HANDLE)(ULONG_PTR)0xABC0, FD_READ));
    CHECK(NO_ERROR, WSAEventSelect(Socket, Event, FD_READ | FD_WRITE | FD_CLOSE | FD_ROUTING_INTERFACE_CHANGE));
    ok(WaitForSingleObject(Event, 1000) == WAIT_OBJECT_0, "no event for writing\n");
    CHECK(WSAEINVAL, WSAEnumNetworkEvents(Socket, Event, NULL));
    ok(WaitForSingleObject(Event, 0) == WAIT_OBJECT_0, "the refused call reset the event\n");
    CHECK(WSAENOTSOCK, WSAEnumNetworkEvents(INVALID_SOCKET, Event, &Found));
    FillMemory(&Found, sizeof(Found), 0xCC);
    CHECK(NO_ERROR, WSAEnumNetworkEvents(Socket, Event, &Found));
    ok(Found.lNetworkEvents == FD_WRITE && Found.iErrorCode[FD_WRITE_BIT] == 0, "events %#lx, error %d\n", Found.lNetworkEvents,
       Found.iErrorCode[FD_WRITE_BIT]);
    ok(WaitForSingleObject(Event, 0) == WAIT_TIMEOUT, "the event is still set\n");
    CHECK(NO_ERROR, WSAEnumNetworkEvents(Socket, NULL, &Found));
    ok(Found.lNetworkEvents == 0, "events %#lx\n", Found.lNetworkEvents);

    closesocket(Server);
    ok(WaitForSingleObject(Event, 1000) == WAIT_OBJECT_0, "no event for the end\n");
    CHECK(NO_ERROR, WSAEnumNetworkEvents(Socket, Event, &Found));
    ok(Found.lNetworkEvents == FD_CLOSE && Found.iErrorCode[FD_CLOSE_BIT] == 0, "events %#lx, error %d\n", Found.lNetworkEvents,
       Found.iErrorCode[FD_CLOSE_BIT]);
    CloseHandle(Event);
    closesocket(Socket);
    closesocket(Listener);
}

static LONG
NextNotice(
    _In_ HWND Window,
    _In_ DWORD Milliseconds)
{
    ULONGLONG End = GetTickCount64() + Milliseconds;
    MSG Message;

    do
    {
        if (PeekMessageW(&Message, Window, NOTICE, NOTICE, PM_REMOVE))
            return (LONG)Message.lParam;
        Sleep(10);
    } while (GetTickCount64() < End);
    return -1;
}

static VOID
Windows(VOID)
{
    struct sockaddr_in Name;
    SOCKET Listener = LoopbackListener(&Name), Socket = ConnectLoopback(&Name), Server = accept(Listener, NULL, NULL);
    HWND Window = CreateWindowW(L"STATIC", L"", 0, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    LONG Notice;

    ok(Window != NULL, "no window: %lu\n", GetLastError());
    CHECK(WSAEINVAL, WSAAsyncSelect(Socket, NULL, NOTICE, FD_READ));
    CHECK(WSAEINVAL, WSAAsyncSelect(Socket, NULL, 0, 0));
    CHECK(WSAEINVAL, WSAAsyncSelect(Socket, (HWND)(ULONG_PTR)0x7FFF0, NOTICE, FD_READ));
    CHECK(WSAEINVAL, WSAAsyncSelect(Socket, Window, NOTICE, 0x400));
    CHECK(WSAENOTSOCK, WSAAsyncSelect(INVALID_SOCKET, Window, NOTICE, FD_READ));
    ok(Blocks(Socket), "a refused selection made the socket nonblocking\n");

    CHECK(NO_ERROR, WSAAsyncSelect(Socket, Window, NOTICE, FD_READ));
    ok(!Blocks(Socket), "the socket still blocks\n");
    send(Server, "a", 1, 0);
    Notice = NextNotice(Window, 1000);
    ok(Notice == FD_READ, "message %#lx\n", Notice);

    /* The last selection counts */
    CHECK(NO_ERROR, WSAEventSelect(Socket, Event, FD_READ));
    ok(WaitForSingleObject(Event, 1000) == WAIT_OBJECT_0, "no event\n");
    recv(Socket, (PCHAR)&Notice, 1, 0);
    ResetEvent(Event);
    send(Server, "b", 1, 0);
    ok(WaitForSingleObject(Event, 1000) == WAIT_OBJECT_0, "no event\n");
    Notice = NextNotice(Window, 100);
    ok(Notice == -1, "message %#lx\n", Notice);
    recv(Socket, (PCHAR)&Notice, 1, 0);

    ResetEvent(Event);
    CHECK(NO_ERROR, WSAAsyncSelect(Socket, Window, NOTICE, FD_READ));
    send(Server, "c", 1, 0);
    Notice = NextNotice(Window, 1000);
    ok(Notice == FD_READ, "message %#lx\n", Notice);
    ok(WaitForSingleObject(Event, 0) == WAIT_TIMEOUT, "the event was set\n");
    CHECK(NO_ERROR, WSAAsyncSelect(Socket, Window, 0, 0));
    CloseHandle(Event);
    DestroyWindow(Window);
    closesocket(Server);
    closesocket(Socket);
    closesocket(Listener);
}

static VOID
Sets(VOID)
{
    struct sockaddr_in Name;
    SOCKET Listener = LoopbackListener(&Name);
    struct timeval Now = { 0, 0 };
    fd_set Set, Empty;

    FD_ZERO(&Empty);
    FD_ZERO(&Set);
    FD_SET(Listener, &Set);
    CHECK(WSAEINVAL, select(0, NULL, NULL, NULL, &Now) < 0);
    CHECK(WSAEINVAL, select(0, &Empty, &Empty, &Empty, &Now) < 0);
    CHECK(WSAEFAULT, select(0, BAD, NULL, NULL, &Now) < 0);
    CHECK(WSAEFAULT, select(0, NULL, BAD, NULL, &Now) < 0);
    CHECK(WSAEFAULT, select(0, NULL, &Empty, BAD, &Now) < 0);
    CHECK(WSAEFAULT, select(0, &Set, BAD, NULL, &Now) < 0);
    ok(select(0, &Empty, &Set, NULL, &Now) == 0, "select failed %d\n", WSAGetLastError());
    closesocket(Listener);
}

/* 'l' is an idle listener, 'w' can be written, 'r' and 's' can be read and written */
static const char Letters[] = "lwrs";
static SOCKET Known[4];

static VOID
FillSet(
    _Out_ fd_set *Set,
    _In_ const char *Names)
{
    for (Set->fd_count = 0; *Names; Names++)
        Set->fd_array[Set->fd_count++] = Known[strchr(Letters, *Names) - Letters];
}

static VOID
CheckSet(
    _In_ int Line,
    _In_ const fd_set *Set,
    _In_ const char *Expected)
{
    char Names[FD_SETSIZE + 1];
    ULONG Index, Which;

    for (Index = 0; Index < Set->fd_count && Index < FD_SETSIZE; Index++)
    {
        Names[Index] = '?';
        for (Which = 0; Which < RTL_NUMBER_OF(Known); Which++)
        {
            if (Known[Which] == Set->fd_array[Index])
                Names[Index] = Letters[Which];
        }
    }
    Names[Index] = 0;
    ok_(__FILE__, Line)(!strcmp(Names, Expected), "the set holds \"%s\", expected \"%s\"\n", Names, Expected);
}

static VOID
SharedSets(VOID)
{
    static const struct { const char *Names, *Read, *Write; } Cases[] =
    {
        { "w", "", "w" }, { "r", "r", "r" }, { "l", "", "" }, { "wr", "r", "wr" }, { "rw", "r", "rw" }, { "lwr", "r", "wr" },
        { "rlw", "r", "rw" }, { "wrs", "rs", "wrs" }, { "ww", "", "w" }, { "rr", "r", "r" }, { "lrlwr", "r", "rw" },
    };
    static const struct { const char *Read, *Write; int Ready; const char *Readable, *Writable; } Pairs[] =
    {
        { "rw", "wr", 3, "r", "wr" }, { "wr", "rw", 3, "r", "rw" }, { "rs", "sr", 4, "rs", "sr" }, { "sr", "wrs", 5, "sr", "rws" },
        { "rr", "rr", 2, "r", "r" }, { "rsr", "", 2, "rs", "" }, { "l", "l", 0, "", "" },
    };
    struct timeval Now = { 0, 0 };
    struct sockaddr_in Name;
    SOCKET Servers[RTL_NUMBER_OF(Known)];
    fd_set Read, Write;
    ULONG Index;
    int Ready;

    Known[0] = LoopbackListener(&Name);
    for (Index = 1; Index < RTL_NUMBER_OF(Known); Index++)
    {
        Known[Index] = ConnectLoopback(&Name);
        Servers[Index] = accept(Known[0], NULL, NULL);
    }
    for (Index = 2; Index < RTL_NUMBER_OF(Known); Index++)
    {
        struct timeval Second = { 1, 0 };

        send(Servers[Index], "a", 1, 0);
        FD_ZERO(&Read);
        FD_SET(Known[Index], &Read);
        ok(select(0, &Read, NULL, NULL, &Second) == 1, "nothing arrived\n");
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        winetest_push_context("\"%s\"", Cases[Index].Names);
        FillSet(&Read, Cases[Index].Names);
        Ready = select(0, &Read, NULL, &Read, &Now);
        ok(Ready == (int)strlen(Cases[Index].Read), "%d sockets for reading and exceptions\n", Ready);
        CheckSet(__LINE__, &Read, Cases[Index].Read);
        FillSet(&Read, Cases[Index].Names);
        Ready = select(0, &Read, &Read, NULL, &Now);
        ok(Ready == (int)strlen(Cases[Index].Write), "%d sockets for reading and writing\n", Ready);
        CheckSet(__LINE__, &Read, Cases[Index].Write);
        FillSet(&Read, Cases[Index].Names);
        Ready = select(0, &Read, &Read, &Read, &Now);
        ok(Ready == (int)strlen(Cases[Index].Write), "%d sockets for all three\n", Ready);
        CheckSet(__LINE__, &Read, Cases[Index].Write);
        winetest_pop_context();
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Pairs); Index++)
    {
        winetest_push_context("\"%s\" and \"%s\"", Pairs[Index].Read, Pairs[Index].Write);
        FillSet(&Read, Pairs[Index].Read);
        FillSet(&Write, Pairs[Index].Write);
        Ready = select(0, &Read, &Write, NULL, &Now);
        ok(Ready == Pairs[Index].Ready, "%d sockets\n", Ready);
        CheckSet(__LINE__, &Read, Pairs[Index].Readable);
        CheckSet(__LINE__, &Write, Pairs[Index].Writable);
        winetest_pop_context();
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Known); Index++)
    {
        closesocket(Known[Index]);
        if (Index)
            closesocket(Servers[Index]);
    }
}

static DWORD
WINAPI
CloseSoon(
    _In_ PVOID Socket)
{
    Sleep(100);
    closesocket((SOCKET)Socket);
    return 0;
}

/* A socket that is closed during the wait goes to the read set, whoever named it. 'w' is closed here. */
static VOID
ClosedSets(VOID)
{
    static const struct { const char *Read, *Write, *Except; BOOL Found; } Cases[] =
    {
        { "w", "", "", TRUE }, { NULL, "w", "", FALSE }, { NULL, "", "w", FALSE }, { "l", "w", "", TRUE }, { "l", "lw", "", TRUE },
        { "l", "", "w", TRUE }, { "w", "w", "w", TRUE }, { "lw", "lw", "", TRUE }, { "", "w", "", TRUE },
    };
    struct timeval Wait = { 5, 0 };
    fd_set Read, Write, Except;
    struct sockaddr_in Name;
    HANDLE Thread;
    ULONG Index;
    int Ready, Error;

    Known[0] = LoopbackListener(&Name);
    Known[2] = Known[3] = INVALID_SOCKET;
    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        winetest_push_context("case %lu", Index);
        Known[1] = LoopbackListener(&Name);
        FillSet(&Read, Cases[Index].Read ? Cases[Index].Read : "");
        FillSet(&Write, Cases[Index].Write);
        FillSet(&Except, Cases[Index].Except);
        Thread = CreateThread(NULL, 0, CloseSoon, (PVOID)Known[1], 0, NULL);
        Ready = select(0, Cases[Index].Read ? &Read : NULL, &Write, &Except, &Wait);
        Error = Ready < 0 ? WSAGetLastError() : NO_ERROR;
        ok(Ready == (Cases[Index].Found ? 1 : SOCKET_ERROR), "%d sockets\n", Ready);
        ok(Error == (Cases[Index].Found ? NO_ERROR : WSAENOTSOCK), "error %d\n", Error);
        CheckSet(__LINE__, &Read, Cases[Index].Found ? "w" : "");
        CheckSet(__LINE__, &Write, "");
        CheckSet(__LINE__, &Except, "");
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        winetest_pop_context();
    }
    closesocket(Known[0]);
}

static VOID
Polls(VOID)
{
    struct sockaddr_in Name;
    SOCKET Listener = LoopbackListener(&Name), Socket = ConnectLoopback(&Name), Server = accept(Listener, NULL, NULL);
    static const SHORT Refused[] = { POLLERR, POLLHUP, POLLNVAL, POLLWRBAND, POLLPRI };
    WSAPOLLFD Entries[3];
    int Index, Result;
    CHAR Byte;

    CHECK(WSAEFAULT, WSAPoll(NULL, 1, 0) < 0);
    CHECK(WSAEFAULT, WSAPoll(BAD, 1, 0) < 0);
    CHECK(WSAEINVAL, WSAPoll(Entries, 0, 0) < 0);
    for (Index = 0; Index < RTL_NUMBER_OF(Refused); Index++)
    {
        Entries[0].fd = Socket;
        Entries[0].events = Refused[Index];
        Entries[0].revents = 0;
        Result = WSAPoll(Entries, 1, 0) < 0 ? WSAGetLastError() : 0;
        ok(Result == WSAEINVAL, "events %#x: error %d\n", Refused[Index], Result);
    }
    Entries[0].fd = Entries[1].fd = INVALID_SOCKET;
    Entries[0].events = Entries[1].events = POLLIN;
    Entries[0].revents = Entries[1].revents = 0x77;
    CHECK(WSAENOTSOCK, WSAPoll(Entries, 2, 0) < 0);
    ok(Entries[0].revents == POLLNVAL, "events %#x\n", Entries[0].revents);

    /* One socket twice counts once */
    send(Server, "a", 1, 0);
    Sleep(50);
    Entries[1].fd = Entries[2].fd = Socket;
    Entries[1].events = POLLRDNORM;
    Entries[2].events = POLLWRNORM;
    Result = WSAPoll(Entries, 3, 1000);
    ok(Result == 1, "%d sockets, error %d\n", Result, WSAGetLastError());
    ok(Entries[0].revents == POLLNVAL && Entries[1].revents == POLLRDNORM && Entries[2].revents == POLLWRNORM, "events %#x, %#x, %#x\n",
       Entries[0].revents, Entries[1].revents, Entries[2].revents);

    Entries[0].fd = Listener;
    Entries[0].events = 0;
    Result = WSAPoll(Entries, 1, 0);
    ok(Result == 0 && Entries[0].revents == 0, "%d sockets, events %#x\n", Result, Entries[0].revents);
    Entries[0].fd = Socket;
    ok(recv(Socket, &Byte, 1, 0) == 1, "nothing arrived\n");
    closesocket(Server);
    Result = WSAPoll(Entries, 1, 1000);
    ok(Result == 1 && Entries[0].revents == POLLHUP, "%d sockets, events %#x\n", Result, Entries[0].revents);
    closesocket(Socket);
    closesocket(Listener);
}

START_TEST(SocketSelections)
{
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Events();
    Windows();
    Sets();
    SharedSets();
    ClosedSets();
    Polls();
    WSACleanup();
}
