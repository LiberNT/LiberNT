/*
* PROJECT:         ReactOS Kernel
* LICENSE:         GPL - See COPYING in the top level directory
* FILE:            drivers/battery/battc/battc.h
* PURPOSE:         Battery Class Driver
* PROGRAMMERS:     Cameron Gutman (cameron.gutman@reactos.org)
*/

#pragma once

#include <ntddk.h>
#include <wmilib.h>
#include <initguid.h>
#include <batclass.h>
#include <ntstrsafe.h>

typedef struct _BATTERY_CLASS_DATA
{
    BATTERY_MINIPORT_INFO MiniportInfo;
    FAST_MUTEX Mutex;
    IO_CSQ WaitQueue;
    KSPIN_LOCK QueueLock;
    LIST_ENTRY WaitList;
    BOOLEAN QueueClosed;
    KSPIN_LOCK PassLock;
    BOOLEAN PassQueued;
    BOOLEAN PassAgain;
    BOOLEAN Unloading;
    KEVENT PassIdle;
    WORK_QUEUE_ITEM PassWorkItem;
    KTIMER WaitTimer;
    KDPC WaitDpc;
    BOOLEAN NotifySet;
    BATTERY_WAIT_STATUS NotifyWait;
    volatile LONG TagNotified;
    volatile LONG UpdateRequested;
    ULONGLONG LastNotify;
    ULONGLONG NextPoll;
    ULONG PassNumber;
    BOOLEAN StatusValid;
    ULONG StatusPass;
    ULONG StatusTag;
    ULONGLONG StatusTime;
    BATTERY_STATUS LastStatus;
    volatile LONG StatusArrivals;
    LONG ArmedArrivals;
    UCHAR TagState;
    ULONG CachedTag;
    UNICODE_STRING InterfaceName;
    PWMIGUIDREGINFO WmiGuidList;
    ULONG WmiMiniportGuidCount;
} BATTERY_CLASS_DATA, *PBATTERY_CLASS_DATA;

/* Memory tags */
#define BATTERY_CLASS_DATA_TAG 'CtaB'

#define BATTERY_WAIT_FOREVER  MAXULONGLONG

/* The tag the class last read from the miniport */
#define BATTERY_TAG_UNKNOWN   0
#define BATTERY_TAG_CACHED    1
#define BATTERY_TAG_NONE      2
/* TODO: the BatteryMinPollRate, BatteryMinBackupPollRate(Ac) and BatteryFastestStatusNotifyUpdateIntervalMilliSec tuning values are not read */
#define BATTERY_POLL_INTERVAL   (20000ULL * 10000ULL)
#define BATTERY_NOTIFY_INTERVAL (1000ULL * 10000ULL)
