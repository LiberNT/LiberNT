/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI 6.6 general-purpose events, fixed events and notifications
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "aml.h"

#define AML_EVENT_HANDLED 0x01u
#define AML_EVENT_REENABLE 0x80u

#define AML_EVENT_ENABLED 0x01u
#define AML_EVENT_WAKE_ENABLED 0x02u
#define AML_EVENT_MASKED 0x04u
#define AML_EVENT_HAS_HANDLER 0x08u
#define AML_EVENT_HARDWARE_ENABLED 0x10u
#define AML_EVENT_HARDWARE_STATUS 0x20u

#define AML_NOTIFY_BUS_CHECK 0
#define AML_NOTIFY_DEVICE_CHECK 1
#define AML_NOTIFY_DEVICE_WAKE 2
#define AML_NOTIFY_EJECT_REQUEST 3

typedef enum
{
    AmlEventSuccess, AmlEventNotFound, AmlEventExists, AmlEventNoHandler,
    AmlEventInvalid, AmlEventNoMemory, AmlEventHardware, AmlEventTimeout
} AML_EVENT_STATUS;

typedef enum
{
    AmlFixedTimer, AmlFixedPowerButton, AmlFixedSleepButton, AmlFixedAlarm, AmlFixedCount
} AML_FIXED_EVENT;

typedef enum
{
    AmlEventLevel, AmlEventEdge
} AML_EVENT_TRIGGER;

typedef struct _AML_EVENTS AML_EVENTS;
typedef unsigned (*AML_GPE_HANDLER)(void *, AML_NODE *, uint16_t);
typedef unsigned (*AML_FIXED_HANDLER)(void *);
typedef void (*AML_NOTIFY_HANDLER)(void *, AML_NODE *, uint64_t);

/*
 * Lock is an interrupt-level lock. Drain waits for every queued routine and for
 * every interrupt service in flight. EnterNamespace excludes AML evaluation.
 */
typedef struct _AML_EVENT_HOST
{
    void *(*Allocate)(size_t);
    void (*Free)(void *);
    uintptr_t (*Lock)(void);
    void (*Unlock)(uintptr_t);
    void (*Enter)(void);
    void (*Leave)(void);
    void (*EnterNamespace)(void);
    void (*LeaveNamespace)(void);
    int (*Map)(unsigned, uint64_t, unsigned, void **);
    void (*Unmap)(void *, unsigned);
    int (*Read)(void *, unsigned, unsigned, uint32_t *);
    int (*Write)(void *, unsigned, unsigned, uint32_t);
    void *(*CreateWork)(void);
    void (*DeleteWork)(void *);
    void (*Queue)(void *, int, void (*)(void *), void *);
    void (*Drain)(void);
    void (*Wake)(void);
    int (*Connect)(uint32_t, unsigned (*)(void *), void *, void **);
    void (*Disconnect)(void *);
    void (*Evaluate)(AML_NODE *const volatile *);
    int (*WaitGlobalLock)(unsigned);
    void (*SignalGlobalLock)(void);
    uint32_t (*Exchange)(volatile uint32_t *, uint32_t, uint32_t);
} AML_EVENT_HOST;

typedef struct _AML_EVENT_REGISTER
{
    unsigned Space, Length;
    uint64_t Address;
} AML_EVENT_REGISTER;

typedef struct _AML_EVENT_HARDWARE
{
    AML_EVENT_REGISTER Status[2], Control[2], Gpe[2];
    unsigned Gpe1Base;
    uint32_t Vector;
    volatile uint32_t *GlobalLock;
} AML_EVENT_HARDWARE;

AML_EVENT_STATUS AmlStartEvents(const AML_EVENT_HOST *Host, const AML_EVENT_HARDWARE *Hardware, AML_NODE *Root, AML_EVENTS **Result);
void AmlStopEvents(AML_EVENTS *Events);

AML_EVENT_STATUS AmlAddEventBlock(AML_EVENTS *Events, AML_NODE *Device, unsigned Space, uint64_t Address, unsigned Registers, uint32_t Vector);
AML_EVENT_STATUS AmlRemoveEventBlock(AML_EVENTS *Events, AML_NODE *Device);
AML_EVENT_STATUS AmlMatchEvents(AML_EVENTS *Events);
void AmlForgetEvents(AML_EVENTS *Events, const AML_TABLE *Table);
void AmlFinalizeEvents(AML_EVENTS *Events);

AML_EVENT_STATUS AmlInstallEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index, AML_EVENT_TRIGGER Trigger, int Raw, AML_GPE_HANDLER Handler, void *Context);
AML_EVENT_STATUS AmlRemoveEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index, AML_GPE_HANDLER Handler);
AML_EVENT_STATUS AmlQueryEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index, unsigned *Information);
AML_EVENT_STATUS AmlEnableEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index);
AML_EVENT_STATUS AmlDisableEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index);
AML_EVENT_STATUS AmlClearEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index);
AML_EVENT_STATUS AmlSuspendEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index, int Suspend);
AML_EVENT_STATUS AmlFinishEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index);
AML_EVENT_STATUS AmlMaskEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index, int Mask);
AML_EVENT_STATUS AmlSetupWakeEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index, AML_NODE *Wake);
AML_EVENT_STATUS AmlAllowWakeEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index);
AML_EVENT_STATUS AmlEnableWakeEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index, int Enable);
AML_EVENT_STATUS AmlDisableAllEvents(AML_EVENTS *Events);
AML_EVENT_STATUS AmlEnableAllEvents(AML_EVENTS *Events, int Wake);
AML_EVENT_STATUS AmlResumeEvents(AML_EVENTS *Events);

AML_EVENT_STATUS AmlInstallFixedEvent(AML_EVENTS *Events, unsigned Event, AML_FIXED_HANDLER Handler, void *Context);
AML_EVENT_STATUS AmlRemoveFixedEvent(AML_EVENTS *Events, unsigned Event);
AML_EVENT_STATUS AmlEnableFixedEvent(AML_EVENTS *Events, unsigned Event, int Enable);
AML_EVENT_STATUS AmlClearFixedEvent(AML_EVENTS *Events, unsigned Event);
AML_EVENT_STATUS AmlQueryFixedEvent(AML_EVENTS *Events, unsigned Event, unsigned *Information);

AML_EVENT_STATUS AmlInstallNotify(AML_EVENTS *Events, AML_NODE *Node, AML_NOTIFY_HANDLER Handler, void *Context);
AML_EVENT_STATUS AmlRemoveNotify(AML_EVENTS *Events, AML_NODE *Node, AML_NOTIFY_HANDLER Handler);
AML_EVENT_STATUS AmlSendNotify(AML_EVENTS *Events, AML_NODE *Node, uint64_t Value);

AML_EVENT_STATUS AmlAcquireGlobalLock(AML_EVENTS *Events, unsigned Timeout, uint32_t *Sequence);
AML_EVENT_STATUS AmlReleaseGlobalLock(AML_EVENTS *Events, uint32_t Sequence);
