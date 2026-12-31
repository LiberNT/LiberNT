/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A network card without an address gets one that is stable on a machine and differs between machines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bootloader/net/uefinet_hw.c"
#include <hostrt.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define ADDRESS_SIZE 6
#define TABLE_SIZE 64

/* A BIOS information structure with one string, then the system information structure */
static UCHAR *Table;
static UCHAR Entry[31];
static const UCHAR *EntryPoint;
static UINT8 *Given;
static const UINT8 *Programmed;

PVOID FwGetSmbiosEntryPoint(VOID)
{
    return (PVOID)EntryPoint;
}

static EFI_STATUS EFIAPI SetStationAddress(EFI_SIMPLE_NETWORK_PROTOCOL *This, BOOLEAN Reset, EFI_MAC_ADDRESS *New)
{
    memcpy(Given, New->Addr, ADDRESS_SIZE);
    return EFI_SUCCESS;
}

static void DescribeMachine(BOOLEAN Entry32, UCHAR Fill, UCHAR Last)
{
    ULONGLONG Address = (ULONGLONG)(ULONG_PTR)Table;
    ULONG Size;

    memset(Table, 0, TABLE_SIZE);
    Table[0] = 0;
    Table[1] = 5;
    memcpy(&Table[5], "AMI", 4);
    Table[10] = 1;
    Table[11] = 27;
    memset(&Table[18], Fill, 16);
    Table[33] = Last;
    Size = 10 + 27 + 2;
    memset(Entry, 0, sizeof(Entry));
    if (Entry32)
    {
        memcpy(Entry, "_SM_", 4);
        memcpy(&Entry[0x16], &Size, sizeof(USHORT));
        memcpy(&Entry[0x18], &Address, sizeof(ULONG));
    }
    else
    {
        memcpy(Entry, "_SM3_", 5);
        memcpy(&Entry[0x0C], &Size, sizeof(Size));
        memcpy(&Entry[0x10], &Address, sizeof(Address));
    }
    EntryPoint = Entry;
}

/* The loader chooses the address once, so each start is a process of its own */
static void Start(UINT8 Address[ADDRESS_SIZE])
{
    EFI_SIMPLE_NETWORK_PROTOCOL Snp;
    EFI_SIMPLE_NETWORK_MODE Mode;
    int Status;
    pid_t Pid;

    memset(Given, 0, ADDRESS_SIZE);
    Pid = fork();
    if (!Pid)
    {
        memset(&Snp, 0, sizeof(Snp));
        memset(&Mode, 0, sizeof(Mode));
        Mode.HwAddressSize = ADDRESS_SIZE;
        if (Programmed)
            memcpy(Mode.CurrentAddress.Addr, Programmed, ADDRESS_SIZE);
        Snp.Mode = &Mode;
        Snp.StationAddress = SetStationAddress;
        UefiLattePandaFixMac(&Snp);
        _exit(0);
    }
    waitpid(Pid, &Status, 0);
    HOST_CHECK(WIFEXITED(Status) && WEXITSTATUS(Status) == 0);
    memcpy(Address, Given, ADDRESS_SIZE);
}

int main(void)
{
    static const UINT8 None[ADDRESS_SIZE];
    static const UINT8 Own[ADDRESS_SIZE] = { 0x00, 0x11, 0x22, 0x33, 0x44, 0x55 };
    UINT8 Old[ADDRESS_SIZE], OldOther[ADDRESS_SIZE], Kept[ADDRESS_SIZE];
    BOOLEAN Low;
    UINT8 First[ADDRESS_SIZE], Again[ADDRESS_SIZE], Other[ADDRESS_SIZE], Unset[ADDRESS_SIZE], Blank[ADDRESS_SIZE], NoTable[ADDRESS_SIZE];

    Given = mmap(NULL, ADDRESS_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(Given != MAP_FAILED);
    /* The first entry point holds the table's address in 32 bits; macOS maps nothing there */
    Table = mmap((PVOID)(ULONG_PTR)0x10000000, TABLE_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(Table != MAP_FAILED);
    Low = (ULONG_PTR)Table <= MAXULONG;
#ifndef __APPLE__
    HOST_CHECK(Low);
#endif

    DescribeMachine(FALSE, 0x11, 0x01);
    Start(First);
    Start(Again);
    DescribeMachine(FALSE, 0x11, 0x02);
    Start(Other);
    DescribeMachine(FALSE, 0x00, 0x00);
    Start(Unset);
    DescribeMachine(FALSE, 0xff, 0xff);
    Start(Blank);
    EntryPoint = NULL;
    Start(NoTable);
    if (Low)
    {
        DescribeMachine(TRUE, 0x11, 0x01);
        Start(Old);
        DescribeMachine(TRUE, 0x11, 0x02);
        Start(OldOther);
        HOST_CHECK(memcmp(Old, First, ADDRESS_SIZE) == 0);
        HOST_CHECK(memcmp(Old, OldOther, ADDRESS_SIZE) != 0);
    }
    Programmed = Own;
    Start(Kept);

    HOST_CHECK(memcmp(First, None, ADDRESS_SIZE) != 0);
    HOST_CHECK((First[0] & 0x03) == 0x02 && (Other[0] & 0x03) == 0x02);
    HOST_CHECK(memcmp(First, Again, ADDRESS_SIZE) == 0);
    HOST_CHECK(memcmp(First, Other, ADDRESS_SIZE) != 0);
    HOST_CHECK(memcmp(First, LattePandaFallbackMac, ADDRESS_SIZE) != 0);
    HOST_CHECK(memcmp(Unset, LattePandaFallbackMac, ADDRESS_SIZE) == 0);
    HOST_CHECK(memcmp(Blank, LattePandaFallbackMac, ADDRESS_SIZE) == 0);
    HOST_CHECK(memcmp(NoTable, LattePandaFallbackMac, ADDRESS_SIZE) == 0);
    /* A card that has an address is left alone */
    HOST_CHECK(memcmp(Kept, None, ADDRESS_SIZE) == 0);
    return HOST_CHECK_DONE();
}
