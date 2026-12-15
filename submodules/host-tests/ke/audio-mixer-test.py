# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the mixer requests of the legacy audio driver and how long it keeps a client
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define OUT
#define OPTIONAL
#define NTAPI
#define CALLBACK
#define TRUE 1
#define FALSE 0
#define ANYSIZE_ARRAY 1
#define MAXULONG 0xffffffffu
#define ASSERT(x) ((void)0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define UNIMPLEMENTED ((void)0)
#define UNIMPLEMENTED_ONCE ((void)0)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define EVENT_MODIFY_STATE 2
#define IO_NO_INCREMENT 0
#define IOCTL_KS_PROPERTY 1
#define KSPROPERTY_TYPE_GET 1
#define KSPROPERTY_TYPE_SET 2
#define KSPROPERTY_TYPE_TOPOLOGY 4
#define RtlMoveMemory memmove
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define WDMAUD_DEFER_IRP_COMPLETION ((PVOID)(ULONG_PTR)1)
#define MIXER_LONG_NAME_CHARS 64
#define MIXER_SHORT_NAME_CHARS 16
#define MIXER_OBJECTF_MIXER 0u
#define MIXER_OBJECTF_HMIXER 0x80000000u
#define MIXER_GETLINECONTROLSF_ALL 0
#define MIXER_GETLINECONTROLSF_ONEBYID 1
#define MIXER_GETLINECONTROLSF_ONEBYTYPE 2
#define MIXER_GETCONTROLDETAILSF_VALUE 0
#define MIXER_GETCONTROLDETAILSF_LISTTEXT 1
#define MIXER_GETCONTROLDETAILSF_QUERYMASK 15
#define MIXER_SETCONTROLDETAILSF_VALUE 0
#define MIXER_SETCONTROLDETAILSF_CUSTOM 1
#define MIXER_SETCONTROLDETAILSF_QUERYMASK 15
#define MIXERCONTROL_CONTROLF_UNIFORM 1
#define MIXERCONTROL_CONTROLTYPE_ONOFF 1
#define MIXERCONTROL_CONTROLTYPE_MUTE 2
#define MIXERCONTROL_CONTROLTYPE_VOLUME 3
#define MIXERCONTROL_CONTROLTYPE_MUX 4
#define MM_MIXM_LINE_CHANGE 1
#define MM_MIXM_CONTROL_CHANGE 2
typedef void VOID, *PVOID, *HANDLE, **PHANDLE, *LPVOID;
typedef unsigned char BOOLEAN, KIRQL;
typedef unsigned short WCHAR, *LPWSTR;
typedef unsigned int ULONG, *PULONG, ACCESS_MASK, DWORD;
typedef int NTSTATUS, LONG, KSPIN_LOCK, *PKSPIN_LOCK, KMUTEX;
typedef long long LONGLONG;
typedef unsigned long long ULONGLONG;
typedef uintptr_t ULONG_PTR;
typedef struct { LONG References; int Set; } KEVENT, *PKEVENT, *PRKEVENT;
enum { KernelMode, UserMode };
enum { Executive };
typedef enum { NonPagedPool, PagedPool } POOL_TYPE;
typedef enum { MIXER_DEVICE_TYPE = 1, WAVE_IN_DEVICE_TYPE, WAVE_OUT_DEVICE_TYPE } SOUND_DEVICE_TYPE;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static int IsListEmpty(PLIST_ENTRY h) { return h->Flink == h; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static void RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h) { PLIST_ENTRY e = h->Flink; RemoveEntryList(e); return e; }
typedef struct { LONG References; } EPROCESS, *PEPROCESS;
typedef struct { LONG References; PVOID FsContext; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { ACCESS_MASK GrantedAccess; } OBJECT_HANDLE_INFORMATION;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { PFILE_OBJECT FileObject; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; struct { struct { PVOID DriverContext[4]; } Overlay; } Tail; IO_STACK_LOCATION Stack; } IRP, *PIRP;
typedef struct { ULONG dwControlID, dwControlType, fdwControl, cMultipleItems; WCHAR szShortName[MIXER_SHORT_NAME_CHARS], szName[MIXER_LONG_NAME_CHARS]; struct { ULONG dwReserved[6]; } Metrics; } MIXERCONTROLW, *LPMIXERCONTROLW;
typedef struct { ULONG cbStruct, dwLineID; union { ULONG dwControlID, dwControlType; }; ULONG cControls, cbmxctrl; LPMIXERCONTROLW pamxctrl; } MIXERLINECONTROLSW, *LPMIXERLINECONTROLSW;
typedef struct { ULONG cbStruct, dwControlID, cChannels; union { HANDLE hwndOwner; ULONG cMultipleItems; }; ULONG cbDetails; PVOID paDetails; } MIXERCONTROLDETAILS, *LPMIXERCONTROLDETAILS;
typedef struct { LONG fValue; } MIXERCONTROLDETAILS_BOOLEAN, *LPMIXERCONTROLDETAILS_BOOLEAN;
typedef struct { ULONG dwValue; } MIXERCONTROLDETAILS_UNSIGNED, *LPMIXERCONTROLDETAILS_UNSIGNED;
typedef struct { ULONG dwParam1, dwParam2; WCHAR szName[MIXER_LONG_NAME_CHARS]; } MIXERCONTROLDETAILS_LISTTEXTW, *LPMIXERCONTROLDETAILS_LISTTEXTW;
typedef struct { ULONG cbStruct, dwLineID, dwComponentType, cChannels, cControls; WCHAR szName[MIXER_LONG_NAME_CHARS]; } MIXERLINEW;
typedef struct { int Dummy; } MIXERCAPSW;
typedef struct { struct { LONG SignedMinimum, SignedMaximum; } Bounds; } KSPROPERTY_STEPPING_LONG, *PKSPROPERTY_STEPPING_LONG;
typedef struct { struct { int Set, Id, Flags; } Property; ULONG NodeId, Reserved; } KSNODEPROPERTY;
typedef struct { SOUND_DEVICE_TYPE DeviceType; ULONG DeviceIndex, Flags; HANDLE hDevice; union { HANDLE hNotifyEvent; MIXERLINECONTROLSW MixControls; MIXERCONTROLDETAILS MixDetails; struct { HANDLE hMixer; ULONG NotificationType, Value; } MixerEvent; } u; } WDMAUD_DEVICE_INFO, *PWDMAUD_DEVICE_INFO;
enum { KSPROPSETID_Audio };
enum { KSPROPERTY_AUDIO_MUTE = 1, KSPROPERTY_AUDIO_VOLUMELEVEL, KSPROPERTY_AUDIO_MUX_SOURCE };
static size_t Length16(const WCHAR *s) { size_t n = 0; while (s[n]) n++; return n; }
#define wcslen Length16

static int Wrong, Locked, MutexHeld, FailPool = -1, Live;
/* Work of another processor. It waits while a lock is held that it may need */
static void (*Other)(void), TakeAway(void);
static void RunOther(void)
{
    void (*Work)(void) = Other;
    if (!Work || (Work != TakeAway && (Locked || MutexHeld))) return;
    Other = NULL;
    Work();
}
static void Passive(void) { if (Locked) Wrong++; }
static void KeAcquireSpinLock(PKSPIN_LOCK l, KIRQL *i) { if (*l) Wrong++; *l = 1; Locked++; *i = 0; }
static void KeReleaseSpinLock(PKSPIN_LOCK l, KIRQL i) { if (!*l) Wrong++; *l = 0; Locked--; }
#define ExInterlockedInsertTailList(h, e, l) InsertTailList(h, e)
static void KeInitializeMutex(KMUTEX *m, int l) { *m = 0; }
static void KeWaitForSingleObject(KMUTEX *m, int r, int Mode, int a, PVOID t) { Passive(); if (*m) Wrong++; *m = 1; MutexHeld++; }
static void KeReleaseMutex(KMUTEX *m, int w) { if (!*m) Wrong++; *m = 0; MutexHeld--; RunOther(); }

/* Each block has its own pages, so that a freed one cannot be used */
#define BLOCK 0x20000
static PVOID AllocateItem(POOL_TYPE t, size_t n)
{
    char *p;
    if (t == PagedPool && Locked) Wrong++;
    if (n > BLOCK / 2) { Wrong++; return NULL; }
    if (!FailPool--) return NULL;
    p = mmap(NULL, BLOCK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    Live++;
    if (t == NonPagedPool) RunOther();
    return p;
}
static void FreeItem(PVOID p) { Live--; mprotect(p, BLOCK, PROT_NONE); }

/* The caller's memory */
static char *User;
static int Gone;
static jmp_buf Jump;
static volatile int InTry;
#define USER_SIZE 0x10000
#define IsUser(p) ((char *)(p) >= User && (char *)(p) < User + USER_SIZE)
static void TakeAway(void) { Gone = 1; mprotect(User, USER_SIZE, PROT_NONE); }
static void Raise(void) { if (InTry) longjmp(Jump, 1); abort(); }
static void Probe(PVOID p, size_t n) { if (!IsUser(p) || n > USER_SIZE || !IsUser((char *)p + n - 1) || Gone) Raise(); }
#define ProbeForRead(p, n, a) Probe(p, n)
#define ProbeForWrite(p, n, a) Probe(p, n)
static void RtlCopyMemory(PVOID d, const void *s, size_t n) { if (Gone && (IsUser(d) || IsUser(s))) Raise(); memcpy(d, s, n); }
#define EXCEPTION_EXECUTE_HANDLER 1
#define _SEH2_TRY { InTry = 1; if (!setjmp(Jump))
#define _SEH2_EXCEPT(x) else
#define _SEH2_END InTry = 0; }
#define _SEH2_GetExceptionCode() STATUS_ACCESS_VIOLATION

static EPROCESS Process = {1};
#define IoGetCurrentProcess() (&Process)
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
#define IoCompleteRequest(i, b) ((void)0)
static FILE_OBJECT PinFile;
static KEVENT Event;
static PVOID Types[2], *IoFileObjectType = &Types[0], *ExEventObjectType = &Types[1];
#define PIN_HANDLE ((HANDLE)0x80000004)
#define EVENT_HANDLE ((HANDLE)0x44)
#define ObReferenceObject(o) ((void)++*(LONG *)(o))
static void ObDereferenceObject(PVOID o) { if (--*(LONG *)o < 0) Wrong++; }
static NTSTATUS ObReferenceObjectByHandle(HANDLE h, ACCESS_MASK a, PVOID t, int Mode, PVOID *Object, OBJECT_HANDLE_INFORMATION *Info)
{
    Passive();
    *Object = h == PIN_HANDLE ? (PVOID)&PinFile : (PVOID)&Event;
    ObReferenceObject(*Object);
    if (Info) Info->GrantedAccess = 0;
    RunOther();
    return STATUS_SUCCESS;
}
static NTSTATUS ZwClose(HANDLE h) { Passive(); ObDereferenceObject(&PinFile); return STATUS_SUCCESS; }
static void KeSetEvent(PRKEVENT e, int i, int w) { if (e->References < 1) Wrong++; e->Set++; }
'''

LIBRARY = r'''
/* One mixer with one line: a mute and a volume for two channels, and a selector of three inputs */
typedef struct { PVOID (*Alloc)(ULONG); MIXER_STATUS (*Control)(HANDLE, ULONG, PVOID, ULONG, PVOID, ULONG, PULONG); VOID (*Free)(PVOID); VOID (*Copy)(PVOID, PVOID, ULONG); } MIXER_CONTEXT, *PMIXER_CONTEXT;
#define ITEMS 3
static MIXER_INFO Mixer;
static MIXERLINE_EXT Line;
static MIXERCONTROL_EXT Controls[3];
static MIXERVOLUME_DATA Volume;
static MIXER_DATA Data;
static TOPOLOGY Topology;
static ULONG Values[2], Source, Requests;
static PVOID Alloc(ULONG n) { return AllocateItem(NonPagedPool, n); }
static VOID Free(PVOID p) { FreeItem(p); }
static VOID Copy(PVOID d, PVOID s, ULONG n) { RtlMoveMemory(d, s, n); RunOther(); }
static MIXER_STATUS Control(HANDLE h, ULONG c, PVOID i, ULONG il, PVOID o, ULONG ol, PULONG r)
{
    KSNODEPROPERTY *p = i;
    Passive();
    if (p->Property.Flags & KSPROPERTY_TYPE_GET) *(PULONG)o = Source;
    else { Source = *(PULONG)o; Requests++; }
    RunOther();
    return MM_STATUS_SUCCESS;
}
static MIXER_CONTEXT MixerContext = {Alloc, Control, Free, Copy};
static MIXER_STATUS MMixerVerifyContext(PMIXER_CONTEXT c) { return MM_STATUS_SUCCESS; }
static LPMIXER_INFO MMixerGetMixerInfoByIndex(PMIXER_CONTEXT c, ULONG i) { return i ? NULL : &Mixer; }
static LPMIXERLINE_EXT MMixerGetSourceMixerLineByLineId(LPMIXER_INFO m, ULONG i) { return i ? NULL : &Line; }
static MIXER_STATUS MMixerGetMixerControlById(LPMIXER_INFO m, ULONG i, LPMIXERLINE_EXT *l, LPMIXERCONTROL_EXT *c, PULONG n)
{
    if (i >= 3) return MM_STATUS_UNSUCCESSFUL;
    if (l) *l = &Line;
    if (c) *c = &Controls[i];
    if (n) *n = Controls[i].NodeID;
    return MM_STATUS_SUCCESS;
}
static MIXER_STATUS MMixerSetGetControlDetails(PMIXER_CONTEXT c, HANDLE h, ULONG n, ULONG Set, ULONG p, ULONG Channel, LONG *Value)
{
    Passive();
    if (Set) Values[Channel] = *Value, Requests++;
    else *Value = Values[Channel];
    RunOther();
    return MM_STATUS_SUCCESS;
}
static LPMIXER_DATA MMixerGetMixerDataByDeviceHandle(PMIXER_CONTEXT c, HANDLE h) { return &Data; }
static MIXER_STATUS MMixerAllocateTopologyNodeArray(PMIXER_CONTEXT c, PTOPOLOGY t, PULONG *a) { *a = c->Alloc(64); return *a ? MM_STATUS_SUCCESS : MM_STATUS_NO_MEMORY; }
static VOID MMixerGetConnectedFromLogicalTopologyPins(PTOPOLOGY t, ULONG n, PULONG Count, PULONG Pins) { for (*Count = 0; *Count < ITEMS; ++*Count) Pins[*Count] = *Count; }
static VOID MMixerGetNextNodesFromNodeIndex(PMIXER_CONTEXT c, PTOPOLOGY t, ULONG n, ULONG Up, PULONG Count, PULONG Pins) { for (*Count = 0; *Count < ITEMS; ++*Count) Pins[*Count] = *Count; }
static VOID MMixerGetLowestLogicalTopologyPinOffsetFromArray(ULONG Count, PULONG Pins, PULONG Offset) { for (*Offset = 0; *Offset < Count && Pins[*Offset] == MAXULONG; ++*Offset); }
static LPMIXERLINE_EXT MMixerGetMixerLineContainingNodeId(LPMIXER_INFO m, ULONG n) { return &Line; }
typedef struct { KSPIN_LOCK Lock; LIST_ENTRY WdmAudClientList; } WDMAUD_DEVICE_EXTENSION, *PWDMAUD_DEVICE_EXTENSION;
'''

MAIN = r'''
static WDMAUD_DEVICE_EXTENSION Extension;
static DEVICE_OBJECT Device = {&Extension};
static FILE_OBJECT Files[2];
static void Setup(void)
{
    int i;
    User = mmap(NULL, USER_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    InitializeListHead(&Extension.WdmAudClientList);
    InitializeListHead(&Mixer.EventList);
    InitializeListHead(&Line.ControlsList);
    Line.Line.cChannels = 2;
    Line.Line.cControls = 3;
    Line.Line.szName[0] = 'L';
    for (i = 0; i < 3; i++)
    {
        Controls[i].Control.dwControlID = i;
        Controls[i].Control.dwControlType = MIXERCONTROL_CONTROLTYPE_MUTE + i;
        Controls[i].NodeID = i;
        Controls[i].ChannelCount = 2;
        InsertTailList(&Line.ControlsList, &Controls[i].Entry);
    }
    Controls[1].ExtraData = &Volume;
    Volume.RangeCount = 1;
    Volume.Ranges[0].Bounds.SignedMaximum = 0xffff;
    Controls[2].Control.fdwControl = MIXERCONTROL_CONTROLF_UNIFORM;
    Controls[2].Control.cMultipleItems = Controls[2].Control.Metrics.dwReserved[0] = ITEMS;
    Data.MixerInfo = &Mixer;
    Data.Topology = &Topology;
    Values[0] = Values[1] = 1;
    Source = 1;
    INITIALIZE();
}
static PWDMAUD_CLIENT Create(int i)
{
    PWDMAUD_CLIENT c = NULL;
    WdmAudOpenSysaudio(&Device, &c);
    Files[i].FsContext = c;
    return c;
}
static void Cleanup(int i) { IRP Irp = {{0}}; Irp.Stack.FileObject = &Files[i]; WdmAudCleanup(&Device, &Irp); }
static void CloseFile(int i) { IRP Irp = {{0}}; Irp.Stack.FileObject = &Files[i]; WdmAudClose(&Device, &Irp); }
static void CleanupFirst(void) { Cleanup(0); }
static NTSTATUS OpenMixer(PWDMAUD_CLIENT c, HANDLE Notify, ULONG Index, HANDLE *h)
{
    IRP Irp = {{0}};
    WDMAUD_DEVICE_INFO Info = {MIXER_DEVICE_TYPE};
    NTSTATUS Status;
    Info.DeviceIndex = Index;
    Info.u.hNotifyEvent = Notify;
    Status = WdmAudControlOpenMixer(&Device, &Irp, &Info, c);
    if (h) *h = Info.hDevice;
    return Status;
}
static NTSTATUS CloseHandle_(PWDMAUD_CLIENT c, HANDLE h)
{
    IRP Irp = {{0}};
    WDMAUD_DEVICE_INFO Info = {MIXER_DEVICE_TYPE};
    Info.hDevice = h;
    return WdmAudIoctlClose(&Device, &Irp, &Info, c);
}
static NTSTATUS NextEvent(PWDMAUD_CLIENT c, HANDLE h, ULONG *Value)
{
    IRP Irp = {{0}};
    WDMAUD_DEVICE_INFO Info = {MIXER_DEVICE_TYPE};
    NTSTATUS Status;
    Info.hDevice = h;
    Status = WdmAudGetMixerEvent(&Device, &Irp, &Info, c);
    *Value = Info.u.MixerEvent.Value;
    return Status;
}

enum { ALL, BY_TYPE, BY_ID, GET_MUTE, GET_VOLUME, GET_MUX, GET_TEXT, SET_MUTE, SET_VOLUME, SET_MUX, REQUESTS };
static const char *Names[REQUESTS] = {"all controls", "control by type", "control by identifier", "get mute", "get volume", "get selection", "get names", "set mute", "set volume", "set selection"};
static WDMAUD_DEVICE_INFO Info;
static void Prepare(int What, PVOID Array)
{
    memset(&Info, 0, sizeof(Info));
    Info.DeviceType = MIXER_DEVICE_TYPE;
    Info.Flags = MIXER_OBJECTF_HMIXER;
    if (What <= BY_ID)
    {
        Info.Flags |= What == ALL ? MIXER_GETLINECONTROLSF_ALL : What == BY_TYPE ? MIXER_GETLINECONTROLSF_ONEBYTYPE : MIXER_GETLINECONTROLSF_ONEBYID;
        Info.u.MixControls.cbStruct = sizeof(MIXERLINECONTROLSW);
        Info.u.MixControls.cbmxctrl = sizeof(MIXERCONTROLW);
        Info.u.MixControls.cControls = What == ALL ? 3 : 1;
        Info.u.MixControls.dwControlID = What == BY_TYPE ? MIXERCONTROL_CONTROLTYPE_VOLUME : 1;
        Info.u.MixControls.pamxctrl = Array;
        return;
    }
    if (What == GET_TEXT) Info.Flags |= MIXER_GETCONTROLDETAILSF_LISTTEXT;
    Info.u.MixDetails.cbStruct = sizeof(MIXERCONTROLDETAILS);
    Info.u.MixDetails.dwControlID = What == GET_MUTE || What == SET_MUTE ? 0 : What == GET_VOLUME || What == SET_VOLUME ? 1 : 2;
    Info.u.MixDetails.cChannels = Info.u.MixDetails.dwControlID == 2 ? 1 : 2;
    Info.u.MixDetails.cMultipleItems = Info.u.MixDetails.dwControlID == 2 ? ITEMS : 0;
    Info.u.MixDetails.cbDetails = What == GET_TEXT ? sizeof(MIXERCONTROLDETAILS_LISTTEXTW) : 4;
    Info.u.MixDetails.paDetails = Array;
}
static NTSTATUS Send(int What)
{
    IRP Irp = {{0}};
    if (What <= BY_ID) return WdmAudGetLineControls(&Device, &Irp, &Info, NULL);
    return What >= SET_MUTE ? WdmAudSetControlDetails(&Device, &Irp, &Info, NULL) : WdmAudGetControlDetails(&Device, &Irp, &Info, NULL);
}
static PVOID ArrayOf(int What) { return What <= BY_ID ? (PVOID)Info.u.MixControls.pamxctrl : Info.u.MixDetails.paDetails; }
static size_t SizeOf(int What) { return What == ALL ? 3 * sizeof(MIXERCONTROLW) : What <= BY_ID ? sizeof(MIXERCONTROLW) : What == GET_TEXT ? ITEMS * sizeof(MIXERCONTROLDETAILS_LISTTEXTW) : What == GET_MUX || What == SET_MUX ? ITEMS * 4 : 8; }
static void Input(int What, ULONG *a) { if (What == SET_MUX) a[0] = a[1] = 0, a[2] = 1; else if (What >= SET_MUTE) a[0] = 5, a[1] = 6; }
static int Right(int What, ULONG *a)
{
    LPMIXERCONTROLW c = (LPMIXERCONTROLW)a;
    LPMIXERCONTROLDETAILS_LISTTEXTW t = (LPMIXERCONTROLDETAILS_LISTTEXTW)a;
    switch (What)
    {
        case ALL: return c[0].dwControlID == 0 && c[1].dwControlID == 1 && c[2].dwControlID == 2 && c[2].dwControlType == MIXERCONTROL_CONTROLTYPE_MUX;
        case BY_TYPE: case BY_ID: return c->dwControlID == 1 && c->dwControlType == MIXERCONTROL_CONTROLTYPE_VOLUME;
        case GET_MUTE: case GET_VOLUME: return a[0] == 1 && a[1] == 1;
        case GET_MUX: return !a[0] && a[1] == 1 && !a[2];
        case GET_TEXT: return t[0].szName[0] == 'L' && t[2].szName[0] == 'L' && !t[2].szName[1];
        case SET_MUX: return Source == 2;
        default: return Values[0] == 5 && Values[1] == 6;
    }
}
static int Guarded(char *p, size_t n) { size_t i; for (i = 0; i < n; i++) if (p[i] != 0x5a) return 0; return 1; }
static int Plain(int What)
{
    char *Array = User + 64;
    memset(User, 0x5a, USER_SIZE);
    Input(What, (ULONG *)Array);
    Prepare(What, Array);
    return Send(What) == STATUS_SUCCESS && Right(What, (ULONG *)Array) && ArrayOf(What) == Array && Guarded(User, 64) && Guarded(Array + SizeOf(What), 64) && !Live;
}
static int KernelMemory(int What)
{
    static ULONG Array[1024], Before[1024];
    memset(Array, 0x5a, sizeof(Array));
    Input(What, Array);
    memcpy(Before, Array, sizeof(Array));
    Prepare(What, Array);
    return !NT_SUCCESS(Send(What)) && !memcmp(Array, Before, sizeof(Array)) && !Requests && ArrayOf(What) == Array && !Live;
}
static int NotThere(int What) { TakeAway(); Prepare(What, User); return !NT_SUCCESS(Send(What)) && !Requests && ArrayOf(What) == User && !Live; }
static int Null(int What) { Prepare(What, NULL); return !NT_SUCCESS(Send(What)) && !Requests && !ArrayOf(What) && !Live; }
/* A value that was read before can still be set. A control that was returned before is fine too */
static int GoesAway(int What)
{
    NTSTATUS Status;
    Input(What, (ULONG *)User);
    Prepare(What, User);
    Other = TakeAway;
    Status = Send(What);
    return (What >= SET_MUTE ? Status == STATUS_SUCCESS && Right(What, NULL) : What == BY_TYPE || !NT_SUCCESS(Status)) && Gone && ArrayOf(What) == User && !Live;
}
static int NoMemory(int What)
{
    NTSTATUS Status;
    Input(What, (ULONG *)User);
    Prepare(What, User);
    FailPool = 0;
    Status = Send(What);
    return (!NT_SUCCESS(Status) || Right(What, (ULONG *)User)) && ArrayOf(What) == User && !Live;
}
static int SmallItems(int What)
{
    memset(User, 0x5a, 4096);
    Prepare(What, User);
    Info.u.MixDetails.cbDetails = 1;
    return !NT_SUCCESS(Send(What)) && Guarded(User, 4096) && !Requests && !Live;
}
static int HugeCount(int What)
{
    /* The smaller counts do not overflow, but nobody may allocate that much */
    Prepare(What, User);
    if (What == ALL) Info.u.MixControls.cControls = 0x10000;
    else Info.u.MixDetails.cChannels = Info.u.MixDetails.cMultipleItems = 0x200;
    if (NT_SUCCESS(Send(What))) return 0;
    Prepare(What, User);
    if (What == ALL) Info.u.MixControls.cControls = 0x80000000u;
    else Info.u.MixDetails.cChannels = Info.u.MixDetails.cMultipleItems = 0xffffffffu;
    return !NT_SUCCESS(Send(What)) && !Requests && !Live;
}
static int Selection(int Count)
{
    ULONG *a = (ULONG *)User;
    a[0] = a[2] = Count == 2; a[1] = 0;
    Prepare(SET_MUX, User);
    return !NT_SUCCESS(Send(SET_MUX)) && !Requests && Source == 1 && !Live;
}

static int AllGone(void)
{
    return !Live && !PinFile.References && !Event.References && Process.References == 1 && IsListEmpty(&Mixer.EventList) && IsListEmpty(&Extension.WdmAudClientList);
}
static int ChangeVolume(void)
{
    Input(SET_VOLUME, (ULONG *)User);
    Prepare(SET_VOLUME, User);
    return Send(SET_VOLUME) == STATUS_SUCCESS && Right(SET_VOLUME, NULL);
}
static int OpenAndClose(int x)
{
    HANDLE h;
    ULONG Value;
    PWDMAUD_CLIENT c = Create(0);
    if (OpenMixer(c, EVENT_HANDLE, 0, &h) != STATUS_SUCCESS || h != &Mixer || !ChangeVolume()) return 0;
    if (NextEvent(c, h, &Value) != STATUS_SUCCESS || Value != 1 || NT_SUCCESS(NextEvent(c, h, &Value)) || Event.Set != 1) return 0;
    if (x && CloseHandle_(c, h) != STATUS_SUCCESS) return 0;
    if (x && NT_SUCCESS(CloseHandle_(c, h))) return 0;
    Cleanup(0); CloseFile(0);
    return AllGone();
}
static int PinAndMixer(int x)
{
    PWDMAUD_CLIENT c = Create(0);
    PinFile.References = 1;
    if (INSERT(c) != STATUS_SUCCESS || OpenMixer(c, NULL, 0, NULL) != STATUS_SUCCESS) return 0;
    Cleanup(0); CloseFile(0);
    return AllGone();
}
static int OpenFails(int x)
{
    PWDMAUD_CLIENT c = Create(0);
    if (x & 2) FailPool = 1;
    if (NT_SUCCESS(OpenMixer(c, x & 1 ? EVENT_HANDLE : NULL, x & 2 ? 0 : 7, NULL)) || Event.References || !IsListEmpty(&Mixer.EventList)) return 0;
    FailPool = -1;
    Cleanup(0); CloseFile(0);
    return AllGone();
}
static int EventsLeft(int x)
{
    PWDMAUD_CLIENT c = Create(0);
    OpenMixer(c, EVENT_HANDLE, 0, NULL);
    if (!ChangeVolume() || !ChangeVolume()) return 0;
    Cleanup(0); CloseFile(0);
    return AllGone();
}
/* The last handle goes away while a request of the same open runs; the file is closed after the request */
static int CleanupInMixerOpen(int x)
{
    PWDMAUD_CLIENT c = Create(0);
    Other = CleanupFirst;
    OpenMixer(c, EVENT_HANDLE, 0, NULL);
    CloseFile(0);
    return !Other && AllGone();
}
static int CleanupInPinOpen(int x)
{
    PWDMAUD_CLIENT c = Create(0);
    PinFile.References = 1;
    Other = CleanupFirst;
    INSERT(c);
    CloseFile(0);
    return !Other && AllGone();
}
/* Another program changes a control while the first one goes away */
static int CleanupInNotification(int x)
{
    PWDMAUD_CLIENT a = Create(0), b = Create(1);
    OpenMixer(a, EVENT_HANDLE, 0, NULL);
    OpenMixer(b, NULL, 0, NULL);
    Input(SET_MUTE, (ULONG *)User);
    Prepare(SET_MUTE, User);
    ArmNotification(CleanupFirst);
    if (Send(SET_MUTE) != STATUS_SUCCESS || Other) return 0;
    CloseFile(0);
    Cleanup(1); CloseFile(1);
    return AllGone();
}

static int Count[2], Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}
static void Case(const char *What, const char *Request, int (*Test)(int), int Argument)
{
    int Result = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child)
    {
        fclose(stderr);
        Setup();
        _exit(Test(Argument) && !Wrong && !Locked && !MutexHeld ? 0 : 1);
    }
    Result = WaitForCase(Child);
    Cases++; Count[0]++;
    if (!Result) return;
    Failures++; Count[1]++;
    printf("FAIL %s%s%s%s\n", What, *Request ? ": " : "", Request, WIFSIGNALED(Result) ? " (crash)" : "");
}
static void Done(const char *Name) { printf("%s: %d / %d\n", Name, Count[0], Count[1]); Count[0] = Count[1] = 0; }
int main(void)
{
    int i;
    for (i = 0; i < REQUESTS; i++) Case("array of the caller", Names[i], Plain, i);
    for (i = 0; i < REQUESTS; i++) Case("no memory", Names[i], NoMemory, i);
    for (i = 0; i < REQUESTS; i++) if (i != BY_TYPE && i != BY_ID) Case("count too large", Names[i], HugeCount, i);
    Done("valid arrays, no memory and large counts");
    for (i = 0; i < REQUESTS; i++) Case("kernel address", Names[i], KernelMemory, i);
    for (i = 0; i < REQUESTS; i++) Case("address without memory", Names[i], NotThere, i);
    for (i = 0; i < REQUESTS; i++) Case("no address", Names[i], Null, i);
    for (i = 0; i < REQUESTS; i++) Case("memory goes away", Names[i], GoesAway, i);
    Done("arrays that cannot be used");
    Case("small items", "get selection", SmallItems, GET_MUX);
    Case("small items", "get names", SmallItems, GET_TEXT);
    Case("small items", "set selection", SmallItems, SET_MUX);
    Case("nothing selected", "", Selection, 0);
    Case("two selected", "", Selection, 2);
    Done("selector requests that do not fit");
    Case("open, event, end", "", OpenAndClose, 0);
    Case("open, event, close, close, end", "", OpenAndClose, 1);
    Case("pin and mixer, end", "", PinAndMixer, 0);
    Done("mixers, in order");
    Case("mixer does not exist", "no event", OpenFails, 0);
    Case("mixer does not exist", "event", OpenFails, 1);
    Case("no memory for the mixer", "no event", OpenFails, 2);
    Case("no memory for the mixer", "event", OpenFails, 3);
    Done("mixers that cannot be opened");
    Case("events left at the end", "", EventsLeft, 0);
    Case("end while a mixer is opened", "", CleanupInMixerOpen, 0);
    Case("end while a pin is opened", "", CleanupInPinOpen, 0);
    Case("end while another program changes a control", "", CleanupInNotification, 0);
    Done("client that goes away");
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
DRIVER, LIBRARY_ROOT = 'drivers/wdm/audio/legacy/wdmaud/', 'sdk/lib/drivers/sound/mmixer/'


def read(name):
    return (options.root / name).read_text(encoding='latin-1').replace('\r\n', '\n')


def function(source, name, kind='NTSTATUS'):
    found = re.search(r'(?m)^' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', source, re.S)
    return f'static {kind} ' + found.group(0) if found else ''


def typedef(source, name):
    return re.search(r'typedef (?:struct|enum)\s*\{(?:(?!typedef).)*?\}\s*' + name + r'\b[^;]*;\n', source, re.S).group(0)


header, mixer, support, entry = (read(DRIVER + name) for name in ('wdmaud.h', 'mmixer.c', 'sup.c', 'entry.c'))
types, interface = read(LIBRARY_ROOT + 'precomp.h'), read(LIBRARY_ROOT + 'mmixer.h')
controls, lines, details = (read(LIBRARY_ROOT + name) for name in ('controls.c', 'mixer.c', 'sup.c'))
new = 'MixerLock' in mixer
code = [PREFIX, typedef(interface, 'MIXER_STATUS'), re.search(r'typedef VOID \(CALLBACK \*PMIXER_EVENT\)\([^;]*;\n', interface).group(0),
        'typedef struct { int Dummy; } TOPOLOGY, *PTOPOLOGY;\n#define MIXER_VOLUME_CACHED_CHANNELS 32\n',
        *(typedef(types, name) for name in ('MIXER_INFO', 'MIXERCONTROL_EXT', 'MIXERLINE_EXT', 'MIXERCONTROL_DATA', 'MIXERVOLUME_DATA', 'MIXER_DATA', 'EVENT_NOTIFICATION_ENTRY')),
        LIBRARY, *(typedef(header, name) for name in ('WDMAUD_HANDLE', 'WDMAUD_CLIENT', 'EVENT_ENTRY')),
        *(function(controls, name, 'MIXER_STATUS') for name in ('MMixerAddEvent', 'MMixerRemoveEvent')),
        function(details, 'MMixerNotifyControlChange', 'VOID'),
        *(function(details, name, 'MIXER_STATUS') for name in ('MMixerSetGetMuteControlDetails', 'MMixerSetGetMuxControlDetails', 'MMixerSetGetVolumeControlDetails')),
        *(function(lines, name, 'MIXER_STATUS') for name in ('MMixerOpen', 'MMixerClose', 'MMixerGetLineControls', 'MMixerSetControlDetails', 'MMixerGetControlDetails')),
        # The event entry is the first allocation after this, and another processor runs during it
        '''static void (*Notification)(void);
static void ArmNotification(void (*Work)(void)) { Notification = Work; }
static PVOID AllocateEvent(POOL_TYPE t, size_t n) { if (Notification) { Other = Notification; Notification = NULL; } return AllocateItem(t, n); }
''']
if new:
    code.append('static KMUTEX MixerLock;\n' + re.search(r'#define MAX_MIXER_ARRAY.*\n', mixer).group(0))
code += [function(support, 'SetIrpIoStatus'), function(support, 'InsertPinHandle'), function(read(DRIVER + 'deviface.c'), 'WdmAudOpenSysaudio'),
         function(mixer, 'WdmAudInitializeMixerLock', 'VOID'), function(mixer, 'EventCallback', 'VOID').replace('AllocateItem(', 'AllocateEvent('),
         function(mixer, 'WdmAudCloseMixer', 'BOOLEAN'),
         *(function(mixer, name) for name in ('WdmAudControlOpenMixer', 'WdmAudControlCloseMixer', 'CaptureArray', 'ReturnArray', 'WdmAudControlDetails',
                                              'WdmAudGetControlDetails', 'WdmAudSetControlDetails', 'WdmAudGetLineControls', 'WdmAudGetMixerEvent')),
         function(support, 'WdmAudCloseHandle', 'BOOLEAN'), function(support, 'WdmAudCloseHandles', 'VOID'),
         function(read(DRIVER + 'control.c'), 'WdmAudIoctlClose'), function(entry, 'WdmAudCleanup'), function(entry, 'WdmAudClose'),
         '#define INITIALIZE() ' + ('WdmAudInitializeMixerLock()' if new else '((void)0)'),
         # Master passes neither the extension nor the lock
         '#define INSERT(c) InsertPinHandle(' + ('&Extension, ' if 'IN  PWDMAUD_DEVICE_EXTENSION DeviceExtension' in function(support, 'InsertPinHandle') else '') + 'c, 0, 0, WAVE_OUT_DEVICE_TYPE, PIN_HANDLE)']
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join([*code, MAIN]))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
