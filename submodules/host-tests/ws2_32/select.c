/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Choosing the provider for a set of sockets, and polling an array of them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/ws2_32/library.h"

static fd_set One = { 1, { FIRST } }, Other = { 2, { SECOND, FIRST } }, Empty, None = { 1, { 0x4444 } };

static VOID Sets(VOID)
{
    struct timeval Timeout = { 0 };

    Lib.Result = 3;
    HOST_CHECK(select(0, &Empty, &One, &Other, &Timeout) == 3);
    HOST_CHECK(Lib.Pointers[0] == &Empty && Lib.Pointers[1] == &One && Lib.Pointers[2] == &Other && Lib.Pointers[3] == &Timeout);
    EXPECT(0, select(0, &One, NULL, NULL, NULL) < 0);
    EXPECT(0, select(0, NULL, NULL, &Other, NULL) < 0);
    HOST_CHECK(Lib.Calls[SelectCall] == 3 && !Lib.LastError);
    EXPECT(WSAEINVAL, select(0, NULL, NULL, NULL, NULL) < 0);
    EXPECT(WSAEINVAL, select(0, &Empty, NULL, &Empty, &Timeout) < 0);
    EXPECT(WSAENOTSOCK, select(0, &None, &One, NULL, NULL) < 0);
    HOST_CHECK(Lib.Calls[SelectCall] == 3);
    Fail(WSAEFAULT);
    EXPECT(WSAEFAULT, select(0, &One, NULL, NULL, NULL) < 0);
    Fail(0);
    EXPECT(WSASYSCALLFAILURE, select(0, &One, NULL, NULL, NULL) < 0);
    CurrentWsProcess = NULL;
    EXPECT(WSANOTINITIALISED, select(0, NULL, NULL, NULL, NULL) < 0);
    CurrentWsProcess = &Process;
}
static VOID BadSet(VOID)
{
    EXPECT(WSAEFAULT, select(0, BAD, NULL, NULL, NULL) < 0);
    EXPECT(WSAEFAULT, select(0, &Empty, NULL, BAD, NULL) < 0);
    HOST_CHECK(!Lib.Calls[SelectCall]);
}

static VOID IsSet(VOID)
{
    HOST_CHECK(__WSAFDIsSet(FIRST, &Other) == TRUE && __WSAFDIsSet(SECOND, &Other) == TRUE);
    HOST_CHECK(!__WSAFDIsSet(SECOND, &One) && !__WSAFDIsSet(FIRST, &Empty));
}
static VOID ProviderIsSet(VOID)
{
    HOST_CHECK(WPUFDIsSet(FIRST, &Other) == TRUE && !WPUFDIsSet(SECOND, &One));
}

static INT Poll(PWSAPOLLFD Entries, ULONG Count, INT Timeout)
{
    Lib.LastError = 77;
    return WSAPoll(Entries, Count, Timeout);
}

static VOID PollEvents(VOID)
{
    static const struct { ULONG Events; SHORT Asked, Returned; } Cases[] =
    {
        { AFD_EVENT_RECEIVE, POLLIN, POLLRDNORM }, { AFD_EVENT_ACCEPT, POLLRDNORM, POLLRDNORM },
        { AFD_EVENT_OOB_RECEIVE, POLLIN, POLLRDBAND }, { AFD_EVENT_SEND, POLLOUT, POLLWRNORM },
        { AFD_EVENT_RECEIVE | AFD_EVENT_SEND, POLLIN | POLLOUT, POLLRDNORM | POLLWRNORM },
        { AFD_EVENT_DISCONNECT, 0, POLLHUP }, { AFD_EVENT_ABORT, POLLIN, POLLHUP | POLLERR },
        { AFD_EVENT_RECEIVE | AFD_EVENT_DISCONNECT, POLLIN, POLLRDNORM | POLLHUP },
        { AFD_EVENT_CONNECT_FAIL, POLLOUT, POLLWRNORM | POLLHUP | POLLERR }, { AFD_EVENT_CLOSE, 0, POLLNVAL },
    };
    WSAPOLLFD Entry;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Entry.fd = FIRST;
        Entry.events = Cases[i].Asked;
        Entry.revents = 0x7777;
        Lib.PollEvents[0] = Cases[i].Events;
        Lib.PollPends = i & 1;
        Lib.Alerts = i;
        HOST_CHECK(Poll(&Entry, 1, 250) == 1 && !Lib.LastError);
        HOST_CHECK_MSG(Entry.revents == Cases[i].Returned, "events %#x: %#x", Cases[i].Events, Entry.revents);
        HOST_CHECK(Lib.PollHandle == (HANDLE)FIRST && Lib.PollTimeout == -2500000 && Entry.events == Cases[i].Asked);
    }
    HOST_CHECK(Lib.Polled[0].Events == (AFD_EVENT_DISCONNECT | AFD_EVENT_ABORT));
    Entry.events = POLLIN | POLLOUT;
    Poll(&Entry, 1, -1);
    HOST_CHECK(Lib.PollTimeout == MAXLONGLONG);
    HOST_CHECK_MSG(Lib.Polled[0].Events == (AFD_EVENT_DISCONNECT | AFD_EVENT_ABORT | AFD_EVENT_RECEIVE | AFD_EVENT_ACCEPT
                   | AFD_EVENT_OOB_RECEIVE | AFD_EVENT_SEND | AFD_EVENT_CONNECT_FAIL), "asked %#x", Lib.Polled[0].Events);
}

static VOID PollMany(VOID)
{
    WSAPOLLFD Entries[4] = { { FIRST, POLLIN, 5 }, { INVALID_SOCKET, POLLIN, 5 }, { 0x4444, POLLIN, 5 }, { SECOND, POLLOUT, 5 } };

    Lib.PollEvents[1] = AFD_EVENT_SEND;
    HOST_CHECK(Poll(Entries, 4, 0) == 1 && Lib.PollCount == 2 && !Lib.PollTimeout);
    HOST_CHECK(!Entries[0].revents && Entries[1].revents == POLLNVAL && Entries[2].revents == POLLNVAL && Entries[3].revents == POLLWRNORM);
    Lib.PollStatus = STATUS_TIMEOUT;
    Lib.PollPends = TRUE;
    HOST_CHECK(Poll(Entries, 4, 5) == 0 && !Lib.LastError);
    HOST_CHECK(!Entries[0].revents && Entries[1].revents == POLLNVAL && !Entries[3].revents);
}

/* A socket that is named twice counts once, and each entry gets what it has asked for */
static VOID PollTwice(VOID)
{
    WSAPOLLFD Entries[3] = { { FIRST, POLLRDNORM }, { SECOND, POLLRDNORM }, { FIRST, POLLWRNORM } };

    Lib.PollEvents[0] = AFD_EVENT_RECEIVE | AFD_EVENT_SEND;
    HOST_CHECK(Poll(Entries, 3, 0) == 1 && Lib.PollCount == 2);
    HOST_CHECK_MSG(Entries[0].revents == POLLRDNORM && !Entries[1].revents && Entries[2].revents == POLLWRNORM, "%#x, %#x, %#x",
                   Entries[0].revents, Entries[1].revents, Entries[2].revents);
}

static VOID PollRefusals(VOID)
{
    static const SHORT Refused[] = { POLLERR, POLLHUP, POLLNVAL, POLLWRBAND, POLLPRI, POLLIN | POLLERR };
    WSAPOLLFD Entry = { FIRST, POLLIN };
    ULONG i;

    EXPECT(WSAEINVAL, WSAPoll(&Entry, 0, 0) < 0);
    EXPECT(WSAEFAULT, WSAPoll(NULL, 1, 0) < 0);
    EXPECT(ERROR_ARITHMETIC_OVERFLOW, WSAPoll(&Entry, 0x10000000, 0) < 0);
    for (i = 0; i < ARRAYSIZE(Refused); i++)
    {
        INT Error;

        Entry.events = Refused[i];
        Error = ERROR_OF(WSAPoll(&Entry, 1, 0) < 0);
        HOST_CHECK_MSG(Error == WSAEINVAL, "events %#x: error %d", Refused[i], Error);
    }
    Entry.events = POLLIN;
    Lib.NoMemory = TRUE;
    EXPECT(WSAENOBUFS, WSAPoll(&Entry, 1, 0) < 0);
    Lib.NoMemory = FALSE;
    Lib.NoEvent = TRUE;
    EXPECT(WSAENOBUFS, WSAPoll(&Entry, 1, 0) < 0);
    Lib.NoEvent = FALSE;
    Lib.PollStatus = STATUS_CANCELLED;
    EXPECT(WSA_OPERATION_ABORTED, WSAPoll(&Entry, 1, 0) < 0);
    Lib.PollStatus = STATUS_INVALID_HANDLE;
    EXPECT(WSAENOTSOCK, WSAPoll(&Entry, 1, 0) < 0);
    Lib.PollStatus = STATUS_INSUFFICIENT_RESOURCES;
    EXPECT(WSAENOBUFS, WSAPoll(&Entry, 1, 0) < 0);
    Entry.fd = INVALID_SOCKET;
    EXPECT(WSAENOTSOCK, WSAPoll(&Entry, 1, 0) < 0);
    HOST_CHECK(Entry.revents == POLLNVAL);
    CurrentWsProcess = NULL;
    EXPECT(WSANOTINITIALISED, WSAPoll(NULL, 0, 0) < 0);
    CurrentWsProcess = &Process;
}
static VOID BadArray(VOID)
{
    EXPECT(WSAEFAULT, WSAPoll(BAD, 1, 0) < 0);
}
static VOID ReadOnlyArray(VOID)
{
    PWSAPOLLFD Entry = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    Entry->fd = FIRST;
    Entry->events = POLLIN;
    Lib.PollEvents[0] = AFD_EVENT_RECEIVE;
    mprotect(Entry, 4096, PROT_READ);
    EXPECT(WSAEFAULT, WSAPoll(Entry, 1, 0) < 0);
}

int main(void)
{
    RUN(Sets);
    RUN(BadSet);
    RUN(IsSet);
    RUN(ProviderIsSet);
    RUN(PollEvents);
    RUN(PollMany);
    RUN(PollTwice);
    RUN(PollRefusals);
    RUN(BadArray);
    RUN(ReadOnlyArray);
    return HOST_CHECK_DONE();
}
