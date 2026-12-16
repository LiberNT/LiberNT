/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the shared ticket built for each shell change notification
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>

using DWORD = std::uint32_t;
using UINT = std::uint32_t;
using LONG = std::int32_t;
using ULONGLONG = std::uint64_t;
using BYTE = unsigned char;
using LPBYTE = BYTE *;
using LPCITEMIDLIST = const BYTE *;
using HANDLE = void *;
#define TRUE 1
#define ERR(...)
#define MAXDWORD UINT32_MAX

#include "ticket_layout.h"

static const BYTE First[] = { 5, 0, 1, 2, 3, 0, 0 };
static const BYTE Second[] = { 4, 0, 4, 5, 0, 0 };
static DWORD FirstSize = sizeof(First);
static DWORD Requested;
static unsigned Allocations, Locks, Unlocks, Frees;
static bool FailLock;
static struct
{
    DELITICKET Ticket;
    BYTE Items[16];
} Storage;

static UINT ILGetSize(LPCITEMIDLIST Item)
{
    assert(Item == First || Item == Second);
    return Item == First ? FirstSize : sizeof(Second);
}

static HANDLE SHAllocShared(const void *Data, DWORD Size, DWORD Owner)
{
    assert(!Data && Owner == 42);
    Requested = Size;
    ++Allocations;
    if (FirstSize != sizeof(First))
        return nullptr;

    Storage = {};
    return &Storage;
}

static void *SHLockSharedEx(HANDLE Handle, DWORD Owner, int WriteAccess)
{
    assert(Handle == &Storage && Owner == 42 && WriteAccess);
    ++Locks;
    return FailLock ? nullptr : Handle;
}

static int SHFreeShared(HANDLE Handle, DWORD Owner)
{
    assert(Handle == &Storage && Owner == 42);
    ++Frees;
    return TRUE;
}

static int SHUnlockShared(void *Data)
{
    assert(Data == &Storage);
    ++Unlocks;
    return TRUE;
}

#include "create_notification_param.h"

static int CheckTicket(LPCITEMIDLIST A, LPCITEMIDLIST B)
{
    const DWORD Offset1 = A ? sizeof(DELITICKET) : 0;
    const DWORD Offset2 = B ? sizeof(DELITICKET) + (A ? 8 : 0) : 0;
    const DWORD Size = B ? Offset2 + sizeof(Second) : sizeof(DELITICKET) + (A ? sizeof(First) : 0);
    const DELITICKET &Ticket = Storage.Ticket;
    const BYTE *Bytes = reinterpret_cast<const BYTE *>(&Storage);

    Allocations = Locks = Unlocks = Frees = 0;
    HANDLE Handle = CreateNotificationParam(2, 1, A, B, 42, 1234);
    if (Handle != &Storage || Allocations != 1 || Locks != 1 || Unlocks != 1 || Frees || Requested != Size ||
        Ticket.dwMagic != DELITICKET_MAGIC || Ticket.wEventId != 2 || Ticket.uFlags != 1 ||
        Ticket.dwTick != 1234 || Ticket.ibOffset1 != Offset1 || Ticket.ibOffset2 != Offset2 ||
        (A && std::memcmp(Bytes + Offset1, First, sizeof(First)) != 0) ||
        (B && std::memcmp(Bytes + Offset2, Second, sizeof(Second)) != 0))
    {
        std::fprintf(stderr, "PIDLs %d/%d: size %u (need %u), offsets %u/%u, tick %u\n",
                     !!A, !!B, Requested, Size, Ticket.ibOffset1, Ticket.ibOffset2, Ticket.dwTick);
        return 1;
    }
    return 0;
}

static int CheckLimit(DWORD Size, LPCITEMIDLIST B, bool Fits)
{
    FirstSize = Size;
    Allocations = Locks = Unlocks = Frees = 0;
    HANDLE Handle = CreateNotificationParam(2, 1, First, B, 42, 1234);
    if (Handle || Locks || Unlocks || Frees || Allocations != (Fits ? 1u : 0u) ||
        (Fits && Requested != MAXDWORD - sizeof(DWORD)))
    {
        std::fprintf(stderr, "first PIDL size %u: %u allocations, requested %u\n", Size, Allocations, Requested);
        return 1;
    }
    return 0;
}

int main()
{
    int Failures = CheckTicket(nullptr, nullptr);
    Failures += CheckTicket(First, nullptr);
    Failures += CheckTicket(nullptr, Second);
    Failures += CheckTicket(First, Second);

    FailLock = true;
    Allocations = Locks = Unlocks = Frees = 0;
    HANDLE Handle = CreateNotificationParam(2, 1, First, Second, 42, 1234);
    assert(!Handle && Allocations == 1 && Locks == 1 && Frees == 1 && !Unlocks);
    FailLock = false;

    const DWORD Limit = MAXDWORD - sizeof(DWORD) - sizeof(DELITICKET);
    Failures += CheckLimit(Limit, nullptr, true);
    Failures += CheckLimit(Limit + 1, nullptr, false);
    Failures += CheckLimit(MAXDWORD, Second, false);
    return Failures != 0;
}
