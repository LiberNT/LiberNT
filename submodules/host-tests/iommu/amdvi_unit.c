/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An emulated AMD-Vi unit (AMD publication 48882) that keeps what it read until it is told to forget it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "amdvi_unit.h"
#include <string.h>

#define REGISTER(Offset) (*(volatile uint64_t *)&Registers[Offset])
#define DEVICE_TABLE REGISTER(0x0000)
#define COMMAND_BUFFER REGISTER(0x0008)
#define EVENT_LOG REGISTER(0x0010)
#define CONTROL REGISTER(0x0018)
#define COMMAND_HEAD REGISTER(0x2000)
#define COMMAND_TAIL REGISTER(0x2008)
#define EVENT_HEAD REGISTER(0x2010)
#define EVENT_TAIL REGISTER(0x2018)
#define STATUS REGISTER(0x2020)
#define CONTROL_ENABLE (1ULL << 0)
#define CONTROL_EVENTS (1ULL << 2)
#define CONTROL_COMMANDS (1ULL << 12)
#define STATUS_OVERFLOW (1ULL << 0)
#define STATUS_EVENTS_RUN (1ULL << 3)
#define STATUS_COMMANDS_RUN (1ULL << 4)
#define ADDRESS_MASK 0x000FFFFFFFFFF000ULL
#define CACHE_ENTRIES 1024
#define DEVICE_ENTRIES 16
#define FAULT_ENTRIES 64

typedef struct _TRANSLATION
{
    uint64_t Start, Size, Target;
    uint16_t Domain;
    unsigned Access, Valid;
} TRANSLATION;

typedef struct _DEVICE
{
    uint64_t Data[4];
    uint16_t RequesterId;
    unsigned Valid;
} DEVICE;

static _Alignas(4096) uint8_t Registers[0x4000];
static TRANSLATION Translations[CACHE_ENTRIES];
static DEVICE Devices[DEVICE_ENTRIES];
static struct { uint64_t Page; uint16_t RequesterId; unsigned Valid; } Faults[FAULT_ENTRIES];
static unsigned NextTranslation, NextDevice, NextFault, Errors, Overflow, EventsRun, Held;

void *UnitRegisters(void)
{
    return Registers;
}

unsigned UnitErrors(void)
{
    return Errors;
}

void UnitLosePower(void)
{
    memset(Registers, 0, sizeof(Registers));
    memset(Translations, 0, sizeof(Translations));
    memset(Devices, 0, sizeof(Devices));
    memset(Faults, 0, sizeof(Faults));
    Overflow = EventsRun = Held = 0;
}

static void InvalidatePages(uint16_t Domain, uint64_t Operand)
{
    uint64_t Start = Operand & ~0xFFFULL, Size = 0x1000;
    unsigned Index, Bit;

    /* With the size bit, the lowest zero of the address says how much: bit 12 stands for 8 KB */
    if (Operand & 1)
    {
        for (Bit = 12; Bit < 63 && (Operand & (1ULL << Bit)); Bit++)
            ;
        Size = Bit < 63 ? 2ULL << Bit : 0;
        Start = Size != 0 ? Operand & ~(Size - 1) : 0;
    }
    /* Of a large page only a command that covers all of it can be relied on */
    for (Index = 0; Index < CACHE_ENTRIES; Index++)
    {
        TRANSLATION *Entry = &Translations[Index];

        if (Entry->Domain == Domain &&
            (Size == 0 || (Entry->Start >= Start && Entry->Start + Entry->Size <= Start + Size)))
        {
            Entry->Valid = 0;
        }
    }
    memset(Faults, 0, sizeof(Faults));
}

/* The overflow bit is cleared by writing it alone; the run bits, which the unit always shows, tell such a write apart */
static void UpdateStatus(void)
{
    if (STATUS == STATUS_OVERFLOW)
    {
        if (EventsRun)
            Errors++;
        Overflow = 0;
    }
    EventsRun = (CONTROL & (CONTROL_ENABLE | CONTROL_EVENTS)) == (CONTROL_ENABLE | CONTROL_EVENTS) && !Overflow;
    EventsRun = EventsRun || (Overflow && Held);
    STATUS = (Overflow ? STATUS_OVERFLOW : 0) | (EventsRun ? STATUS_EVENTS_RUN : 0) |
             ((CONTROL & CONTROL_COMMANDS) ? STATUS_COMMANDS_RUN : 0);
}

static void ReportFault(const DEVICE *Device, uint64_t Address, unsigned Access, unsigned Present)
{
    uint64_t *Event, Size = 16ULL << ((EVENT_LOG >> 56) & 0xF), Next = (EVENT_TAIL + 16) % Size;
    unsigned Index;

    UpdateStatus();
    if (!EventsRun || Overflow)
        return;
    /* The device entry can ask for one report per page */
    if (Device->Data[1] & (1ULL << 33))
    {
        for (Index = 0; Index < FAULT_ENTRIES; Index++)
        {
            if (Faults[Index].Valid && Faults[Index].Page == Address >> 12 && Faults[Index].RequesterId == Device->RequesterId)
                return;
        }
        Index = NextFault++ % FAULT_ENTRIES;
        Faults[Index].Page = Address >> 12;
        Faults[Index].RequesterId = Device->RequesterId;
        Faults[Index].Valid = 1;
    }
    if (Next == EVENT_HEAD)
    {
        Overflow = 1;
        UpdateStatus();
        return;
    }
    Event = (uint64_t *)((EVENT_LOG & ADDRESS_MASK) + EVENT_TAIL);
    Event[1] = Address;
    Event[0] = 2ULL << 60 | (Access & UNIT_WRITE ? 1ULL << 53 : 0) | (uint64_t)Present << 52 |
               (Device->Data[1] & 0xFFFF) << 32 | Device->RequesterId;
    EVENT_TAIL = Next;
}

unsigned UnitEvents(void)
{
    return (unsigned)(((EVENT_TAIL - EVENT_HEAD) % (16ULL << ((EVENT_LOG >> 56) & 0xF))) / 16);
}

unsigned UnitOverflow(void)
{
    UpdateStatus();
    return Overflow;
}

void UnitHoldEvents(unsigned Hold)
{
    Held = Hold;
    UpdateStatus();
}

void UnitRun(void)
{
    const uint64_t *Command;
    unsigned Index;

    UpdateStatus();
    if ((CONTROL & CONTROL_ENABLE) == 0 || (CONTROL & CONTROL_COMMANDS) == 0)
        return;
    while (COMMAND_HEAD != COMMAND_TAIL)
    {
        Command = (const uint64_t *)((COMMAND_BUFFER & ADDRESS_MASK) + COMMAND_HEAD);
        switch (Command[0] >> 60)
        {
            case 1:
                if (Command[0] & 1)
                    *(volatile uint64_t *)(Command[0] & 0x000FFFFFFFFFFFF8ULL) = Command[1];
                break;

            case 2:
                for (Index = 0; Index < DEVICE_ENTRIES; Index++)
                {
                    if (Devices[Index].RequesterId == (uint16_t)Command[0])
                        Devices[Index].Valid = 0;
                }
                break;

            case 3:
                InvalidatePages((uint16_t)(Command[0] >> 32), Command[1]);
                break;

            default:
                Errors++;
                break;
        }
        COMMAND_HEAD = (COMMAND_HEAD + 16) % (16ULL << ((COMMAND_BUFFER >> 56) & 0xF));
    }
}

static const DEVICE *FindDevice(uint16_t RequesterId)
{
    DEVICE *Device;
    unsigned Index;

    for (Index = 0; Index < DEVICE_ENTRIES; Index++)
    {
        if (Devices[Index].Valid && Devices[Index].RequesterId == RequesterId)
            return &Devices[Index];
    }
    Device = &Devices[NextDevice++ % DEVICE_ENTRIES];
    memcpy(Device->Data, (const uint8_t *)(DEVICE_TABLE & ADDRESS_MASK) + 32 * RequesterId, sizeof(Device->Data));
    Device->RequesterId = RequesterId;
    Device->Valid = 1;
    return Device;
}

static const TRANSLATION *Walk(const DEVICE *Device, uint64_t Address)
{
    const uint64_t *Table = (const uint64_t *)(Device->Data[0] & ADDRESS_MASK);
    unsigned Level = (Device->Data[0] >> 9) & 7, Access = UNIT_READ | UNIT_WRITE, Next;
    TRANSLATION *Entry;
    uint64_t Data;

    if (Level == 0 || Level > 6 || (Level < 6 && Address >> (12 + 9 * Level)) != 0)
        return NULL;
    for (;; Level = Next)
    {
        Data = Table[(Address >> (3 + 9 * Level)) & 511];
        Next = (Data >> 9) & 7;
        Access &= (unsigned)(Data >> 61) & 3;
        if ((Data & 1) == 0)
            return NULL;
        if (Next == 0)
            break;
        if (Next >= Level)
        {
            Errors++;
            return NULL;
        }
        Table = (const uint64_t *)(Data & ADDRESS_MASK);
    }
    Entry = &Translations[NextTranslation++ % CACHE_ENTRIES];
    Entry->Size = 1ULL << (3 + 9 * Level);
    Entry->Start = Address & ~(Entry->Size - 1);
    Entry->Target = Data & ADDRESS_MASK;
    if (Entry->Target & (Entry->Size - 1))
        Errors++;
    Entry->Domain = (uint16_t)Device->Data[1];
    Entry->Access = Access;
    Entry->Valid = 1;
    return Entry;
}

uint64_t UnitAccess(uint16_t RequesterId, uint64_t Address, unsigned Access)
{
    const TRANSLATION *Entry = NULL;
    const DEVICE *Device;
    unsigned Index;

    if ((CONTROL & 1) == 0)
        return Address;
    Device = FindDevice(RequesterId);
    if ((Device->Data[0] & 1) == 0)
        return Address;
    if ((Device->Data[0] & 2) == 0)
        return UNIT_BLOCKED;
    for (Index = 0; Index < CACHE_ENTRIES && Entry == NULL; Index++)
    {
        const TRANSLATION *Candidate = &Translations[Index];

        if (Candidate->Valid && Candidate->Domain == (uint16_t)Device->Data[1] && Address - Candidate->Start < Candidate->Size)
            Entry = Candidate;
    }
    if (Entry == NULL)
        Entry = Walk(Device, Address);
    if (Entry == NULL || (Entry->Access & (Device->Data[0] >> 61) & Access) != Access)
    {
        ReportFault(Device, Address, Access, Entry != NULL);
        return UNIT_BLOCKED;
    }
    return Entry->Target + (Address - Entry->Start);
}

unsigned UnitCached(uint16_t DomainId, uint64_t Address)
{
    unsigned Index, Count = 0;

    for (Index = 0; Index < CACHE_ENTRIES; Index++)
    {
        const TRANSLATION *Entry = &Translations[Index];

        Count += Entry->Valid && Entry->Domain == DomainId && Address - Entry->Start < Entry->Size;
    }
    return Count;
}
