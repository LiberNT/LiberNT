/*
* PROJECT:         ReactOS Kernel
* LICENSE:         GPL - See COPYING in the top level directory
* FILE:            drivers/battery/battc/battc.h
* PURPOSE:         Battery Class Driver
* PROGRAMMERS:     Cameron Gutman (cameron.gutman@reactos.org)
* COPYRIGHT:       Copyright 2026 LiberNT
*/

#pragma once

#include <ntddk.h>
#include <wmilib.h>
#include <initguid.h>
#include <batclass.h>
#include <ntstrsafe.h>

#define BATTC_TAG 'ttaB'

/* TODO: the BatteryMinPollRate, BatteryMinBackupPollRate(Ac) and BatteryFastestStatusNotifyUpdateIntervalMilliSec tuning values are not read */
#define BATTC_POLL_INTERVAL   (20000ULL * 10000ULL)
#define BATTC_NOTIFY_INTERVAL (1000ULL * 10000ULL)
#define BATTC_WAIT_FOREVER    MAXULONGLONG

typedef enum _BATTC_TAG_STATE
{
    BattcTagUnknown,
    BattcTagCached,
    BattcTagNone
} BATTC_TAG_STATE;

typedef struct _BATTC_DEVICE
{
    BATTERY_MINIPORT_INFO MiniportInfo;
    UNICODE_STRING InterfaceName;

    volatile LONG References;
    volatile LONG Removing;
    KEVENT Released;

    IO_CSQ WaitQueue;
    KSPIN_LOCK QueueLock;
    LIST_ENTRY WaitList;

    KSPIN_LOCK PassLock;
    BOOLEAN PassQueued;
    BOOLEAN PassAgain;
    BOOLEAN PassClosed;
    KEVENT PassIdle;
    WORK_QUEUE_ITEM PassWorkItem;
    KTIMER WaitTimer;
    KDPC WaitDpc;

    volatile LONG TagNotified;
    volatile LONG UpdateRequested;
    volatile LONG StatusArrivals;

    ULONG PassNumber;
    ULONGLONG LastNotify;
    ULONGLONG NextPoll;
    BATTC_TAG_STATE TagState;
    ULONG CachedTag;

    BOOLEAN NotifySet;
    LONG ArmedArrivals;
    BATTERY_WAIT_STATUS NotifyWait;

    BOOLEAN StatusValid;
    ULONG StatusPass;
    ULONG StatusTag;
    ULONGLONG StatusTime;
    BATTERY_STATUS LastStatus;

    FAST_MUTEX WmiMutex;
    PWMIGUIDREGINFO WmiGuidList;
    ULONG WmiMiniportGuidCount;
} BATTC_DEVICE, *PBATTC_DEVICE;
