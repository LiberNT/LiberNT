/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start of the async select thread and helper: two first callers at once, and every failure on the way
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define fd_set HostFdSet
#define select HostSelect
#define timeval HostTimeval
#define u_long HostULong
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#undef FD_CLR
#undef FD_ISSET
#undef FD_SET
#undef FD_SETSIZE
#undef FD_ZERO
#undef fd_set
#undef htonl
#undef htons
#undef ntohl
#undef ntohs
#undef select
#undef timeval
#undef u_long

#include "dll/win32/msafd/misc/dllmain.c"
#include "dll/win32/msafd/misc/error.c"
#include "dll/win32/msafd/misc/sndrcv.c"

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("line %d: check failed: %s\n", __LINE__, #e); } } while (0)
#define PORT ((HANDLE)0x100)
#define HELPER ((HANDLE)0x200)
#define THREAD ((HANDLE)0x300)
#define SOCKET_HANDLE 0x400
#define REFUSED ((NTSTATUS)0xC000009A)

typedef enum { Nothing, Port, Thread, Open, Associate, Post } STEP;

static unsigned Checks, Failures;
static STEP Failing, RaceAt;
static VOID (*Race)(VOID);
static BOOLEAN RaceWaiting;
static PCRITICAL_SECTION Held;
static LONG Ports, Threads, Opens, Closes, Posts, Allocations, HelperFlags;
static HANDLE Associated;
static PVOID Posted;
static SOCK_SHARED_INFO Shared;
static SOCKET_INFORMATION Sock;

static VOID RunRace(VOID)
{
    VOID (*Routine)(VOID) = Race;

    RaceWaiting = FALSE;
    Race = NULL;
    Routine();
}

/* A second caller arrives here. With the lock held it runs as soon as the lock is free. */
static NTSTATUS At(STEP Step)
{
    if (Race && RaceAt == Step)
    {
        if (Held)
            RaceWaiting = TRUE;
        else
            RunRace();
    }
    return Failing == Step ? REFUSED : STATUS_SUCCESS;
}

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Lock) { CHECK(!Held); Held = Lock; }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Lock)
{
    CHECK(Held == Lock);
    Held = NULL;
    if (RaceWaiting)
        RunRace();
}

int __cdecl ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                        const char *Function, int Line, const char *Format, ...)
{
    return 0;
}

HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { Allocations++; return calloc(1, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    Allocations -= Memory != NULL;
    free(Memory);
    return TRUE;
}

NTSTATUS NTAPI NtCreateIoCompletion(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG Concurrent)
{
    NTSTATUS Status = At(Port);

    if (NT_SUCCESS(Status))
    {
        Ports++;
        *Handle = PORT;
    }
    return Status;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, LPVOID Parameter,
                           DWORD Flags, LPDWORD Id)
{
    if (!NT_SUCCESS(At(Thread)))
        return NULL;
    CHECK(Start == (LPTHREAD_START_ROUTINE)SockAsyncThread);
    Threads++;
    return THREAD;
}

NTSTATUS NTAPI NtCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Iosb,
                            PLARGE_INTEGER Size, ULONG FileAttributes, ULONG Share, ULONG Disposition, ULONG Options,
                            PVOID Ea, ULONG EaLength)
{
    NTSTATUS Status = At(Open);

    if (NT_SUCCESS(Status))
    {
        Opens++;
        *Handle = HELPER;
    }
    return Status;
}

NTSTATUS NTAPI NtSetInformationFile(HANDLE File, PIO_STATUS_BLOCK Iosb, PVOID Information, ULONG Length,
                                    FILE_INFORMATION_CLASS Class)
{
    PFILE_COMPLETION_INFORMATION Completion = Information;
    NTSTATUS Status = At(Associate);

    CHECK(File == HELPER && Class == FileCompletionInformation && Completion->Port == PORT);
    if (NT_SUCCESS(Status))
        Associated = File;
    return Status;
}

NTSTATUS NTAPI NtSetInformationObject(HANDLE Handle, OBJECT_INFORMATION_CLASS Class, PVOID Information, ULONG Length)
{
    POBJECT_HANDLE_ATTRIBUTE_INFORMATION Flags = Information;

    if (Handle == HELPER && Flags->ProtectFromClose && !Flags->Inherit)
        HelperFlags++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    Closes += Handle == HELPER;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtSetIoCompletion(HANDLE Handle, PVOID Key, PVOID Context, NTSTATUS Completion, ULONG_PTR Information)
{
    NTSTATUS Status = At(Post);

    CHECK(Handle == PORT && Key == (PVOID)SockProcessQueuedAsyncSelect);
    if (NT_SUCCESS(Status))
    {
        Posts++;
        Posted = Context;
    }
    return Status;
}

NTSTATUS NTAPI NtCreateEvent(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, EVENT_TYPE Type, BOOLEAN State)
{
    *Handle = (HANDLE)0x500;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtDeviceIoControlFile(HANDLE File, HANDLE Event, PIO_APC_ROUTINE Routine, PVOID Context, PIO_STATUS_BLOCK Iosb,
                                     ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    Iosb->Status = STATUS_SUCCESS;
    return STATUS_SUCCESS;
}

INT WSPAPI WSPEventSelect(SOCKET Handle, WSAEVENT Event, LONG Events, LPINT Error)
{
    Shared.AsyncEvents = 0;
    return 0;
}

static VOID Reset(VOID)
{
    CHECK(!Held && !RaceWaiting);
    SockAsyncThreadRefCount = 0;
    SockAsyncCompletionPort = SockAsyncHelperAfdHandle = Associated = NULL;
    Failing = RaceAt = Nothing;
    Race = NULL;
    Ports = Threads = Opens = Closes = Posts = Allocations = HelperFlags = 0;
    memset(&Shared, 0, sizeof(Shared));
    memset(&Sock, 0, sizeof(Sock));
    Shared.State = SocketConnected;
    Shared.RefCount = 1;
    Sock.Handle = SOCKET_HANDLE;
    Sock.SharedData = &Shared;
    Sock.SharedDataHandle = INVALID_HANDLE_VALUE;
    Sock.RefCount = 1;
    SocketListHead = &Sock;
}

static INT Select(LONG Events, PINT Error)
{
    *Error = 0;
    return WSPAsyncSelect(SOCKET_HANDLE, (HWND)(ULONG_PTR)0x600, WM_USER, Events, Error);
}

static VOID FinishPosted(VOID)
{
    if (Posted)
        SockFreeAsyncData(Posted);
    Posted = NULL;
}

static VOID SecondThreadStart(VOID) { CHECK(SockCreateOrReferenceAsyncThread()); }
static VOID SecondHelperOpen(VOID) { CHECK(SockGetAsyncSelectHelperAfdHandle()); }

static VOID TestRaces(VOID)
{
    static const STEP Steps[] = { Port, Thread };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Steps); i++)
    {
        Reset();
        RaceAt = Steps[i];
        Race = SecondThreadStart;
        CHECK(SockCreateOrReferenceAsyncThread());
        CHECK(!Race);
        CHECK(Ports == 1);
        CHECK(Threads == 1);
    }

    Reset();
    CHECK(SockCreateOrReferenceAsyncThread());
    RaceAt = Open;
    Race = SecondHelperOpen;
    CHECK(SockGetAsyncSelectHelperAfdHandle());
    CHECK(!Race);
    CHECK(Opens == 1);
}

static VOID TestSelectFailures(VOID)
{
    STEP Step;
    INT Error;

    for (Step = Port; Step <= Post; Step++)
    {
        Reset();
        Failing = Step;
        CHECK(Select(FD_READ | FD_CLOSE, &Error) == SOCKET_ERROR);
        CHECK(Error == WSAENOBUFS);
        CHECK(!Posts && !Allocations);
        CHECK(Sock.RefCount == 1);
        CHECK(!Shared.AsyncEvents);
        CHECK(!SockAsyncHelperAfdHandle || Associated == SockAsyncHelperAfdHandle);
        CHECK(Opens - Closes == (SockAsyncHelperAfdHandle != NULL));

        Failing = Nothing;
        CHECK(Select(FD_READ | FD_CLOSE, &Error) == 0);
        CHECK(Posts == 1 && Threads == 1 && Ports == 1);
        CHECK(Associated == HELPER && SockAsyncHelperAfdHandle == HELPER);
        CHECK(HelperFlags == 1);
        CHECK(Sock.RefCount == 2 && Shared.AsyncEvents == (FD_READ | FD_CLOSE));
        FinishPosted();
        CHECK(Sock.RefCount == 1 && !Allocations);
    }

    Reset();
    Failing = Thread;
    CHECK(Select(0, &Error) == 0);
    CHECK(!Posts && !Allocations && !Shared.AsyncEvents);
}

static VOID TestRearmFailures(VOID)
{
    static const STEP Steps[] = { Port, Thread, Post };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Steps); i++)
    {
        Reset();
        Shared.AsyncEvents = FD_READ | FD_CLOSE;
        Shared.AsyncDisabledEvents = FD_READ;
        Failing = Steps[i];
        SockReenableAsyncSelectEvent(&Sock, FD_READ);
        CHECK(!Posts && !Allocations);
        CHECK(Sock.RefCount == 1);

        Failing = Nothing;
        SockReenableAsyncSelectEvent(&Sock, FD_READ);
        CHECK(Posts == 1);
        CHECK(!Shared.AsyncDisabledEvents);
        FinishPosted();
        CHECK(Sock.RefCount == 1 && !Allocations);
    }
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    TestRaces();
    TestSelectFailures();
    TestRearmFailures();
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
