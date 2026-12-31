/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep the socket send side open when AFD rejects TransmitPackets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/msafd/sources.h"
#include <hostcheck.h>

#define SOCKET_HANDLE 0x400
#define EVENT_HANDLE ((HANDLE)0x500)

static PEB Peb;
static TEB Teb = {.ProcessEnvironmentBlock = &Peb};
static SOCK_SHARED_INFO Shared;
static SOCKET_INFORMATION Sock;
static NTSTATUS Submission, Completion;
static BOOLEAN Held;
static ULONG Submits, Waits, Events;
static LONG Memory;
static DWORD LastError;

VOID HostUseProcessorBlock(PVOID Block);

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Lock) { HOST_CHECK(!Held); Held = TRUE; }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Lock) { HOST_CHECK(Held); Held = FALSE; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }
ULONG NTAPI RtlNtStatusToDosError(NTSTATUS Status) { return ERROR_GEN_FAILURE; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { Memory++; return calloc(1, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { Memory--; free(Block); return TRUE; }
PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size) { Memory++; return malloc(Size); }
LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Block) { Memory--; free(Block); return TRUE; }
NTSTATUS NTAPI NtClose(HANDLE Handle) { HOST_CHECK(Handle == EVENT_HANDLE); Events--; return STATUS_SUCCESS; }

int __cdecl ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                        const char *Function, int Line, const char *Format, ...)
{
    return 0;
}

NTSTATUS NTAPI
NtCreateEvent(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, EVENT_TYPE Type, BOOLEAN State)
{
    Events++;
    *Handle = EVENT_HANDLE;
    return STATUS_SUCCESS;
}

DWORD WINAPI
WaitForSingleObjectEx(HANDLE Handle, DWORD Milliseconds, BOOL Alertable)
{
    HOST_CHECK(Handle == EVENT_HANDLE && !Held);
    Waits++;
    return WAIT_OBJECT_0;
}

NTSTATUS NTAPI
NtDeviceIoControlFile(HANDLE File, HANDLE Event, PIO_APC_ROUTINE Routine, PVOID Context, PIO_STATUS_BLOCK Iosb, ULONG Code,
                      PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    PAFD_TRANSMIT_PACKETS_INFO Info = Input;

    HOST_CHECK(File == (HANDLE)SOCKET_HANDLE && Event == EVENT_HANDLE && Code == IOCTL_AFD_TRANSMIT_PACKETS);
    HOST_CHECK(InputLength == sizeof(*Info) && Info->ElementCount == 1 && Sock.RefCount == 2);
    HOST_CHECK(Context == NULL || Context == Iosb);
    Submits++;
    Iosb->Status = Completion;
    return Submission;
}

static VOID
Check(DWORD Flags, BOOL Async, NTSTATUS Initial, NTSTATUS Final, BOOL AlreadyClosed, BOOL Expected)
{
    TRANSMIT_PACKETS_ELEMENT Element = {0};
    OVERLAPPED Overlap = {0};

    Element.dwElFlags = TP_ELEMENT_MEMORY;
    Element.cLength = 1;
    Element.pBuffer = &Element;
    Overlap.hEvent = EVENT_HANDLE;
    memset(&Shared, 0, sizeof(Shared));
    Shared.State = SocketConnected;
    Shared.SocketType = SOCK_STREAM;
    Shared.SendShutdown = AlreadyClosed;
    Shared.RefCount = 1;
    Sock.Handle = SOCKET_HANDLE;
    Sock.SharedData = &Shared;
    Sock.SharedDataHandle = INVALID_HANDLE_VALUE;
    Sock.RefCount = 1;
    SocketListHead = &Sock;
    Submission = Initial;
    Completion = Final;
    Submits = Waits = 0;
    LastError = 0;

    HOST_CHECK(WSPTransmitPackets(SOCKET_HANDLE, &Element, 1, 0, Async ? &Overlap : NULL, Flags) ==
               (!Async && Final == STATUS_SUCCESS));
    HOST_CHECK(Submits == 1 && Waits == (!Async && Initial == STATUS_PENDING));
    HOST_CHECK(Shared.SendShutdown == Expected);
    HOST_CHECK((LastError == WSA_IO_PENDING) == (Async && NT_SUCCESS(Initial)));
    HOST_CHECK(Sock.RefCount == 1 && !Memory && !Events && !Held);
}

int main(void)
{
    Teb.NtTib.Self = &Teb.NtTib;
    HostUseProcessorBlock(&Teb);
    Check(TP_DISCONNECT, FALSE, STATUS_INVALID_PARAMETER, STATUS_INVALID_PARAMETER, FALSE, FALSE);
    Check(TP_DISCONNECT, TRUE, STATUS_INVALID_PARAMETER, STATUS_INVALID_PARAMETER, FALSE, FALSE);
    Check(TP_DISCONNECT, FALSE, STATUS_PENDING, STATUS_END_OF_FILE, FALSE, FALSE);
    Check(TP_DISCONNECT, FALSE, STATUS_PENDING, STATUS_SUCCESS, FALSE, TRUE);
    Check(TP_DISCONNECT, TRUE, STATUS_SUCCESS, STATUS_SUCCESS, FALSE, TRUE);
    Check(TP_DISCONNECT, TRUE, STATUS_PENDING, STATUS_PENDING, FALSE, FALSE);
    Check(TP_DISCONNECT, FALSE, STATUS_ACCESS_DENIED, STATUS_ACCESS_DENIED, TRUE, TRUE);
    Check(0, FALSE, STATUS_SUCCESS, STATUS_SUCCESS, FALSE, FALSE);
    return HOST_CHECK_DONE();
}
