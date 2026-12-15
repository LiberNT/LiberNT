/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deterministic request-cleanup ownership tests for tftpd
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <stdio.h>
#include <stdarg.h>
#include <winsock2.h>
#include <process.h>
#include <time.h>
#include <tchar.h>
#include <ws2tcpip.h>
#include <limits.h>
#include <iphlpapi.h>
#include <math.h>
#include <strsafe.h>

#define TRACKED_POINTERS 8

typedef struct _TRACKED_POINTER
{
    void *Pointer;
    UINT CloseCalls;
    BOOL Released;
} TRACKED_POINTER;

static TRACKED_POINTER FilePointers[TRACKED_POINTERS];
static TRACKED_POINTER MallocPointers[TRACKED_POINTERS];
static TRACKED_POINTER SocketPointers[TRACKED_POINTERS];
static UINT FileCloseCalls;
static UINT MallocFreeCalls;
static UINT SocketCloseCalls;
static UINT FileDoubleCloseCalls;
static UINT MallocDoubleFreeCalls;
static UINT SocketDoubleCloseCalls;

static void *RealMalloc(size_t Size)
{
    return malloc(Size);
}

static void RealFree(void *Pointer)
{
    free(Pointer);
}

static int RealFclose(FILE *File)
{
    return fclose(File);
}

static int (WINAPI *RealCloseSocket)(SOCKET) = closesocket;

static TRACKED_POINTER *FindOrAddPointer(TRACKED_POINTER *Entries, void *Pointer, BOOL *Known)
{
    UINT Index;
    TRACKED_POINTER *Empty = NULL;

    for (Index = 0; Index < TRACKED_POINTERS; Index++)
    {
        if (Entries[Index].Pointer == Pointer)
        {
            *Known = TRUE;
            return &Entries[Index];
        }
        if (!Entries[Index].Pointer && !Empty)
            Empty = &Entries[Index];
    }
    if (Empty)
    {
        Empty->Pointer = Pointer;
        *Known = FALSE;
        return Empty;
    }
    *Known = TRUE;
    return NULL;
}

static void TrackClose(TRACKED_POINTER *Entries, void *Pointer, UINT *CloseCount,
                       UINT *DoubleCloseCount, BOOL *Release)
{
    BOOL Known = FALSE;
    TRACKED_POINTER *Entry = FindOrAddPointer(Entries, Pointer, &Known);

    (*CloseCount)++;
    if (!Entry)
    {
        *Release = FALSE;
        return;
    }
    Entry->CloseCalls++;
    if (Entry->Released)
    {
        (*DoubleCloseCount)++;
        *Release = FALSE;
        return;
    }
    Entry->Released = TRUE;
    *Release = TRUE;
}

static int TestFclose(FILE *File)
{
    BOOL Release = FALSE;

    TrackClose(FilePointers, File, &FileCloseCalls, &FileDoubleCloseCalls, &Release);
    return Release ? RealFclose(File) : 0;
}

static void TestFree(void *Pointer)
{
    BOOL Release = FALSE;

    if (!Pointer)
        return;
    TrackClose(MallocPointers, Pointer, &MallocFreeCalls, &MallocDoubleFreeCalls, &Release);
    if (Release)
        RealFree(Pointer);
}

static int WINAPI TestCloseSocket(SOCKET Socket)
{
    BOOL Release = FALSE;

    TrackClose(SocketPointers, (void *)Socket, &SocketCloseCalls, &SocketDoubleCloseCalls, &Release);
    return Release ? RealCloseSocket(Socket) : 0;
}

static HLOCAL FormatMessageBuffer;
static BOOL FormatMessageShouldSucceed;
static UINT FormatMessageCalls;
static UINT LocalFreeCalls;
static UINT GetCharCalls;
static UINT PrintfCalls;
static BOOL FreedFormatMessageBuffer;
static char PrintedOutput[512];

static DWORD WINAPI TestFormatMessage(DWORD Flags, LPCVOID Source, DWORD MessageId,
                                      DWORD LanguageId, LPTSTR Buffer, DWORD Size,
                                      va_list *Arguments)
{
    (void)Source;
    (void)MessageId;
    (void)LanguageId;
    (void)Size;
    (void)Arguments;
    FormatMessageCalls++;
    if (!(Flags & FORMAT_MESSAGE_ALLOCATE_BUFFER) || !FormatMessageShouldSucceed)
    {
        *(LPVOID *)Buffer = (LPVOID)"unexpected error";
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    FormatMessageBuffer = LocalAlloc(LMEM_FIXED, 32);
    if (!FormatMessageBuffer)
    {
        SetLastError(ERROR_OUTOFMEMORY);
        return 0;
    }
    strcpy((LPSTR)FormatMessageBuffer, "test error");
    *(LPVOID *)Buffer = FormatMessageBuffer;
    return 10;
}

static HLOCAL WINAPI TestLocalFree(HLOCAL Memory)
{
    LocalFreeCalls++;
    if (Memory == FormatMessageBuffer)
        FreedFormatMessageBuffer = TRUE;
    return LocalFree(Memory);
}

static int TestPrintf(const char *Format, ...)
{
    va_list Args;
    int Written;

    va_start(Args, Format);
    Written = vsnprintf(PrintedOutput, sizeof(PrintedOutput), Format, Args);
    va_end(Args);
    PrintedOutput[sizeof(PrintedOutput) - 1] = '\0';
    PrintfCalls++;
    return Written;
}

static int TestGetChar(void)
{
    GetCharCalls++;
    return EOF;
}

#undef FormatMessage
#define main tftpd_service_main
#define fclose TestFclose
#define free TestFree
#define closesocket TestCloseSocket
#define FormatMessage TestFormatMessage
#define LocalFree TestLocalFree
#define getchar TestGetChar
#define printf TestPrintf
#include "tftpd.cpp"
#undef printf
#undef getchar
#undef LocalFree
#undef FormatMessage
#undef closesocket
#undef free
#undef fclose
#undef main

static void ResetTracking(void)
{
    ZeroMemory(FilePointers, sizeof(FilePointers));
    ZeroMemory(MallocPointers, sizeof(MallocPointers));
    ZeroMemory(SocketPointers, sizeof(SocketPointers));
    FileCloseCalls = 0;
    MallocFreeCalls = 0;
    SocketCloseCalls = 0;
    FileDoubleCloseCalls = 0;
    MallocDoubleFreeCalls = 0;
    SocketDoubleCloseCalls = 0;
}

static SOCKET CreateUdpSocket(void)
{
    SOCKET Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Socket != INVALID_SOCKET, "failed to create UDP socket for cleanup test\n");
    return Socket;
}

START_TEST(CleanReq)
{
    WSADATA WsaData;
    request Req;
    BOOL Result;

    if (WSAStartup(MAKEWORD(2, 2), &WsaData) != 0)
    {
        skip("WSAStartup failed\n");
        return;
    }

    cEvent = CreateEventA(NULL, FALSE, TRUE, NULL);
    ok(cEvent != NULL, "failed to create cleanup synchronization event\n");
    if (!cEvent)
    {
        WSACleanup();
        return;
    }

    ResetTracking();
    ZeroMemory(&Req, sizeof(Req));
    Req.sock = INVALID_SOCKET;
    totalThreads = 1;
    minThreads = 1;
    activeThreads = 1;
    Result = cleanReq(&Req);
    ok(Result == TRUE, "empty cleanup result %d\n", Result);
    ok(FileCloseCalls == 0, "empty cleanup closed %u files\n", FileCloseCalls);
    ok(SocketCloseCalls == 0, "empty cleanup closed %u sockets\n", SocketCloseCalls);
    ok(MallocFreeCalls == 0, "empty cleanup freed %u packets\n", MallocFreeCalls);

    ResetTracking();
    ZeroMemory(&Req, sizeof(Req));
    Req.file = tmpfile();
    Req.sock = CreateUdpSocket();
    Req.pkt[0] = (packet *)RealMalloc(32);
    Req.pkt[1] = (packet *)RealMalloc(32);
    ok(Req.file != NULL, "failed to allocate request file\n");
    ok(Req.sock != INVALID_SOCKET, "failed to allocate request socket\n");
    ok(Req.pkt[0] != NULL && Req.pkt[1] != NULL, "failed to allocate request packets\n");
    if (!Req.file || Req.sock == INVALID_SOCKET || !Req.pkt[0] || !Req.pkt[1])
        goto out;

    totalThreads = 1;
    minThreads = 1;
    activeThreads = 1;
    cleanReq(&Req);
    ok(Req.file == NULL, "file pointer not cleared after first cleanup\n");
    ok(Req.sock == INVALID_SOCKET, "socket value not reset after first cleanup\n");
    ok(Req.pkt[0] == NULL && Req.pkt[1] == NULL,
       "packet pointers not cleared after first cleanup\n");
    ok(FileCloseCalls == 1, "first cleanup file closes %u\n", FileCloseCalls);
    ok(SocketCloseCalls == 1, "first cleanup socket closes %u\n", SocketCloseCalls);
    ok(MallocFreeCalls == 2, "first cleanup packet frees %u\n", MallocFreeCalls);

    activeThreads = 1;
    cleanReq(&Req);
    ok(FileCloseCalls == 1, "second cleanup file closes %u\n", FileCloseCalls);
    ok(SocketCloseCalls == 1, "second cleanup socket closes %u\n", SocketCloseCalls);
    ok(MallocFreeCalls == 2, "second cleanup packet frees %u\n", MallocFreeCalls);
    ok(FileDoubleCloseCalls == 0, "file double closes %u\n", FileDoubleCloseCalls);
    ok(SocketDoubleCloseCalls == 0, "socket double closes %u\n", SocketDoubleCloseCalls);
    ok(MallocDoubleFreeCalls == 0, "packet double frees %u\n", MallocDoubleFreeCalls);

    FormatMessageBuffer = NULL;
    FormatMessageShouldSucceed = TRUE;
    FormatMessageCalls = 0;
    LocalFreeCalls = 0;
    GetCharCalls = 0;
    PrintfCalls = 0;
    FreedFormatMessageBuffer = FALSE;
    PrintedOutput[0] = '\0';
    SetLastError(ERROR_ACCESS_DENIED);
    (void)TestLocalFree;
    printWindowsError();
    ok(FormatMessageCalls == 1, "FormatMessage calls %u\n", FormatMessageCalls);
    ok(LocalFreeCalls == 1, "FormatMessage buffer frees %u\n", LocalFreeCalls);
    ok(FreedFormatMessageBuffer, "FormatMessage buffer was not freed\n");
    ok(GetCharCalls == 1, "diagnostic input calls %u\n", GetCharCalls);
    ok(PrintfCalls == 1, "diagnostic output calls %u\n", PrintfCalls);
    ok(strcmp(PrintedOutput, "Error: test error\nPress Enter..\n") == 0,
       "diagnostic output is %s\n", PrintedOutput);

    FormatMessageBuffer = NULL;
    FormatMessageShouldSucceed = FALSE;
    FormatMessageCalls = 0;
    LocalFreeCalls = 0;
    GetCharCalls = 0;
    PrintfCalls = 0;
    FreedFormatMessageBuffer = FALSE;
    PrintedOutput[0] = '\0';
    SetLastError(ERROR_ACCESS_DENIED);
    printWindowsError();
    ok(FormatMessageCalls == 1, "failed FormatMessage calls %u\n", FormatMessageCalls);
    ok(LocalFreeCalls == 0, "failed FormatMessage buffer frees %u\n", LocalFreeCalls);
    ok(GetCharCalls == 1, "failed diagnostic input calls %u\n", GetCharCalls);
    ok(PrintfCalls == 1, "failed diagnostic output calls %u\n", PrintfCalls);
    ok(strcmp(PrintedOutput, "Error: 5\nPress Enter..\n") == 0,
       "failed diagnostic output is %s\n", PrintedOutput);

out:
    CloseHandle(cEvent);
    cEvent = NULL;
    WSACleanup();
}
