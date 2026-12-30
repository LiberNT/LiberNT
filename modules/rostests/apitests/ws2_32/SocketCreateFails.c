/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for a socket whose endpoint cannot be opened
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"

typedef BOOL (WINAPI *PFREE)(HANDLE, DWORD, PVOID);

static PFREE RealHeapFree, RealRtlFreeHeap;
static BOOL Failing;
static LONG CreateCalls, FreedTwice;
static PVOID Freed[256];
static ULONG FreedCount;

static NTSTATUS NTAPI
FailCreateFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
               PIO_STATUS_BLOCK IoStatusBlock, PLARGE_INTEGER AllocationSize, ULONG FileAttributes,
               ULONG ShareAccess, ULONG CreateDisposition, ULONG CreateOptions, PVOID EaBuffer, ULONG EaLength)
{
    InterlockedIncrement(&CreateCalls);
    return STATUS_INSUFFICIENT_RESOURCES;
}

static BOOL
Seen(PVOID Pointer)
{
    ULONG i;

    if (!Failing || !Pointer)
        return FALSE;
    for (i = 0; i < FreedCount; i++)
    {
        if (Freed[i] == Pointer)
        {
            InterlockedIncrement(&FreedTwice);
            return TRUE;
        }
    }
    if (FreedCount < ARRAYSIZE(Freed))
        Freed[FreedCount++] = Pointer;
    return FALSE;
}

static BOOL WINAPI
CountHeapFree(HANDLE Heap, DWORD Flags, PVOID Pointer)
{
    return Seen(Pointer) ? TRUE : RealHeapFree(Heap, Flags, Pointer);
}

static BOOL WINAPI
CountRtlFreeHeap(HANDLE Heap, DWORD Flags, PVOID Pointer)
{
    return Seen(Pointer) ? TRUE : RealRtlFreeHeap(Heap, Flags, Pointer);
}

static PVOID *
FindImport(HMODULE Module, PCSTR Name)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)Module;
    PIMAGE_NT_HEADERS Nt = (PIMAGE_NT_HEADERS)((PUCHAR)Module + Dos->e_lfanew);
    PIMAGE_DATA_DIRECTORY Dir = &Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    PIMAGE_IMPORT_DESCRIPTOR Desc;

    if (!Dir->VirtualAddress)
        return NULL;
    for (Desc = (PIMAGE_IMPORT_DESCRIPTOR)((PUCHAR)Module + Dir->VirtualAddress); Desc->Name; Desc++)
    {
        ULONG First = Desc->OriginalFirstThunk ? Desc->OriginalFirstThunk : Desc->FirstThunk;
        PIMAGE_THUNK_DATA Names = (PIMAGE_THUNK_DATA)((PUCHAR)Module + First);
        PIMAGE_THUNK_DATA Slots = (PIMAGE_THUNK_DATA)((PUCHAR)Module + Desc->FirstThunk);

        for (; Names->u1.AddressOfData; Names++, Slots++)
        {
            PIMAGE_IMPORT_BY_NAME ByName;

            if (IMAGE_SNAP_BY_ORDINAL(Names->u1.Ordinal))
                continue;
            ByName = (PIMAGE_IMPORT_BY_NAME)((PUCHAR)Module + Names->u1.AddressOfData);
            if (!strcmp((PCSTR)ByName->Name, Name))
                return (PVOID *)&Slots->u1.Function;
        }
    }
    return NULL;
}

static PVOID
Swap(PVOID *Slot, PVOID Value)
{
    DWORD Old;
    PVOID Previous;

    VirtualProtect(Slot, sizeof(*Slot), PAGE_READWRITE, &Old);
    Previous = *Slot;
    *Slot = Value;
    VirtualProtect(Slot, sizeof(*Slot), Old, &Old);
    return Previous;
}

START_TEST(SocketCreateFails)
{
    WSADATA Data;
    SOCKET Socket;
    HMODULE Provider;
    PVOID *CreateSlot, *HeapFreeSlot, *RtlFreeHeapSlot;
    PVOID RealCreate;
    int Error;

    ok_int(WSAStartup(MAKEWORD(2, 2), &Data), 0);
    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Socket != INVALID_SOCKET, "socket failed with %d\n", WSAGetLastError());
    if (Socket != INVALID_SOCKET)
        closesocket(Socket);

    Provider = GetModuleHandleA("msafd.dll");
    if (!Provider)
        Provider = GetModuleHandleA("mswsock.dll");
    ok(Provider != NULL, "no socket provider is loaded\n");
    CreateSlot = Provider ? FindImport(Provider, "NtCreateFile") : NULL;
    ok(CreateSlot != NULL, "the provider does not import NtCreateFile\n");
    if (!CreateSlot)
    {
        WSACleanup();
        return;
    }
    HeapFreeSlot = FindImport(Provider, "HeapFree");
    RtlFreeHeapSlot = FindImport(Provider, "RtlFreeHeap");

    RealCreate = Swap(CreateSlot, (PVOID)FailCreateFile);
    if (HeapFreeSlot)
        RealHeapFree = (PFREE)Swap(HeapFreeSlot, (PVOID)CountHeapFree);
    if (RtlFreeHeapSlot)
        RealRtlFreeHeap = (PFREE)Swap(RtlFreeHeapSlot, (PVOID)CountRtlFreeHeap);
    Failing = TRUE;

    WSASetLastError(0);
    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Error = WSAGetLastError();

    Failing = FALSE;
    Swap(CreateSlot, RealCreate);
    if (HeapFreeSlot)
        Swap(HeapFreeSlot, (PVOID)RealHeapFree);
    if (RtlFreeHeapSlot)
        Swap(RtlFreeHeapSlot, (PVOID)RealRtlFreeHeap);

    ok(Socket == INVALID_SOCKET, "socket succeeded without its endpoint\n");
    ok_int(Error, WSAENOBUFS);
    ok(CreateCalls >= 1, "NtCreateFile was called %ld times\n", CreateCalls);
    ok_long(FreedTwice, 0);
    ok(HeapValidate(GetProcessHeap(), 0, NULL), "the process heap is damaged\n");

    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Socket != INVALID_SOCKET, "socket failed afterwards with %d\n", WSAGetLastError());
    if (Socket != INVALID_SOCKET)
        closesocket(Socket);
    WSACleanup();
}
