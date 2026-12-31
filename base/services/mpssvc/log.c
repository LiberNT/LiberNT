/*
 * PROJECT:     LiberNT Windows Firewall service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Write dropped and allowed connections to the firewall log
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <fwpmu.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mpssvc_policy.h"

static const char MpsLogHeader[] =
    "#Version: 1.5\r\n"
    "#Software: Microsoft Windows Firewall\r\n"
    "#Time Format: Local\r\n"
    "#Fields: date time action protocol src-ip dst-ip src-port dst-port size tcpflags tcpsyn tcpack tcpwin "
    "icmptype icmpcode info path pid\r\n\r\n";

typedef DWORD (WINAPI *PMPS_CREATE_ALLOWED_ENUM)(HANDLE, HANDLE *);
typedef DWORD (WINAPI *PMPS_COLLECT_ALLOWED)(HANDLE, BOOL);
typedef UINT32 (WINAPI *PMPS_EVENT_PROCESS)(const FWPM_NET_EVENT0 *);

static FARPROC
MpsFindPrivate(
    _In_ PCSTR Name)
{
    HMODULE Module = GetModuleHandleW(L"fwpuclnt.dll");

    return Module != NULL ? GetProcAddress(Module, Name) : NULL;
}

BOOL
MpsFormatEvent(
    _In_ const FWPM_NET_EVENT0 *Event,
    _In_ DWORD ProcessId,
    _Out_writes_z_(Size) char *Line,
    _In_ size_t Size)
{
    char Local[INET6_ADDRSTRLEN], Remote[INET6_ADDRSTRLEN];
    char Protocol[8], LocalPort[8] = "-", RemotePort[8] = "-", Process[12] = "-";
    const char *Details = "- - - - - - - -";
    FILETIME FileTime;
    SYSTEMTIME Time;
    BOOL Allowed, Inbound;
    int Length;

    if (Size == 0)
        return FALSE;
    Line[0] = 0;
    Allowed = Event->type == FWPM_NET_EVENT_TYPE_CLASSIFY_ALLOW;
    if (!Allowed && Event->type != FWPM_NET_EVENT_TYPE_CLASSIFY_DROP)
        return FALSE;

    switch (Event->classifyDrop->layerId)
    {
        case MPS_LAYER_ALE_AUTH_RECV_ACCEPT_V4:
        case MPS_LAYER_ALE_AUTH_RECV_ACCEPT_V6:
            Inbound = TRUE;
            break;
        case MPS_LAYER_ALE_AUTH_CONNECT_V4:
        case MPS_LAYER_ALE_AUTH_CONNECT_V6:
            Inbound = FALSE;
            break;
        default:
            return FALSE;
    }

    if (Event->header.ipVersion == FWP_IP_VERSION_V4)
    {
        UINT32 LocalAddress = htonl(Event->header.localAddrV4);
        UINT32 RemoteAddress = htonl(Event->header.remoteAddrV4);

        if (!inet_ntop(AF_INET, &LocalAddress, Local, sizeof(Local)) ||
            !inet_ntop(AF_INET, &RemoteAddress, Remote, sizeof(Remote)))
            return FALSE;
    }
    else
    {
        if (!inet_ntop(AF_INET6, (PVOID)&Event->header.localAddrV6, Local, sizeof(Local)) ||
            !inet_ntop(AF_INET6, (PVOID)&Event->header.remoteAddrV6, Remote, sizeof(Remote)))
            return FALSE;
    }

    if (Event->header.ipProtocol == IPPROTO_TCP || Event->header.ipProtocol == IPPROTO_UDP)
    {
        strcpy(Protocol, Event->header.ipProtocol == IPPROTO_TCP ? "TCP" : "UDP");
        sprintf(LocalPort, "%u", Event->header.localPort);
        sprintf(RemotePort, "%u", Event->header.remotePort);
    }
    else if (Event->header.ipProtocol == IPPROTO_ICMP)
    {
        strcpy(Protocol, "ICMP");
    }
    else
    {
        sprintf(Protocol, "%u", Event->header.ipProtocol);
    }

    if (!FileTimeToLocalFileTime(&Event->header.timeStamp, &FileTime) ||
        !FileTimeToSystemTime(&FileTime, &Time))
        return FALSE;

    if (Allowed)
        Details = Event->header.ipProtocol == IPPROTO_TCP ? "0 - 0 0 0 - - -" : "0 - - - - - - -";
    if (ProcessId != 0)
        sprintf(Process, "%lu", ProcessId);

    Length = snprintf(Line, Size, "%04u-%02u-%02u %02u:%02u:%02u %s %s %s %s %s %s %s %s %s",
                      Time.wYear, Time.wMonth, Time.wDay, Time.wHour, Time.wMinute, Time.wSecond,
                      Allowed ? "ALLOW" : "DROP", Protocol,
                      Inbound ? Remote : Local, Inbound ? Local : Remote,
                      Inbound ? RemotePort : LocalPort, Inbound ? LocalPort : RemotePort,
                      Details, Inbound ? "RECEIVE" : "SEND", Process);
    if (Length < 0 || (size_t)Length >= Size)
    {
        Line[0] = 0;
        return FALSE;
    }
    return TRUE;
}

static BOOL
MpsWriteText(
    _In_ HANDLE File,
    _In_reads_bytes_(Length) const char *Text,
    _In_ DWORD Length)
{
    DWORD Written;

    return WriteFile(File, Text, Length, &Written, NULL) && Written == Length;
}

static BOOL
MpsTrimLog(
    _In_ HANDLE File,
    _In_ DWORD Size,
    _In_ DWORD Keep)
{
    const DWORD Header = sizeof(MpsLogHeader) - 1;
    char *Text, *Start;
    DWORD Read;
    BOOL Done = FALSE;

    Text = malloc(Size + 1);
    if (Text == NULL)
        return FALSE;
    if (SetFilePointer(File, 0, NULL, FILE_BEGIN) == 0 && ReadFile(File, Text, Size, &Read, NULL))
    {
        Text[Read] = 0;
        Start = Read > Header + Keep ? strchr(Text + Read - Keep, '\n') : NULL;
        Start = Start != NULL ? Start + 1 : Text + Read;
        Done = SetFilePointer(File, 0, NULL, FILE_BEGIN) == 0 && SetEndOfFile(File) &&
               MpsWriteText(File, MpsLogHeader, Header) &&
               MpsWriteText(File, Start, (DWORD)(Text + Read - Start));
    }
    free(Text);
    return Done;
}

BOOL
MpsAppendLog(
    _In_ PCWSTR Path,
    _In_ const char *Line,
    _In_ DWORD MaximumKilobytes)
{
    DWORD Length = (DWORD)strlen(Line) + 2;
    DWORD Maximum, Size;
    HANDLE File;
    BOOL Done = TRUE;

    MaximumKilobytes = min(max(MaximumKilobytes, 1), 32767);
    Maximum = MaximumKilobytes * 1024;
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL,
                       OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;

    Size = GetFileSize(File, NULL);
    if (Size == 0)
        Done = MpsWriteText(File, MpsLogHeader, sizeof(MpsLogHeader) - 1);
    else if (Size != INVALID_FILE_SIZE && Size + Length > Maximum)
        Done = MpsTrimLog(File, Size, Maximum / 2);

    Done = Done && SetFilePointer(File, 0, NULL, FILE_END) != INVALID_SET_FILE_POINTER &&
           MpsWriteText(File, Line, Length - 2) && MpsWriteText(File, "\r\n", 2);
    CloseHandle(File);
    return Done;
}

ULONG
MpsGetEventProfiles(
    _In_opt_ const MPS_INTERFACES *Interfaces,
    _In_ ULONG InterfaceIndex,
    _In_ ULONG ActiveProfiles)
{
    ULONG Index;

    for (Index = 0; Interfaces != NULL && Index < min(Interfaces->Count, MPS_MAX_INTERFACES); Index++)
    {
        if (Interfaces->Entries[Index].Index == InterfaceIndex &&
            (Interfaces->Entries[Index].Profile & ActiveProfiles))
        {
            return Interfaces->Entries[Index].Profile & ActiveProfiles;
        }
    }
    return ActiveProfiles;
}

ULONG
MpsFindEventInterface(
    _In_ const FWPM_NET_EVENT0 *Event)
{
    BOOL Version4 = Event->header.ipVersion == FWP_IP_VERSION_V4;
    UINT32 Local4 = htonl(Event->header.localAddrV4);
    MIB_UNICASTIPADDRESS_TABLE *Table;
    ULONG Index, Interface = 0;

    if (GetUnicastIpAddressTable(Version4 ? AF_INET : AF_INET6, &Table) != NO_ERROR)
        return 0;
    for (Index = 0; Index < Table->NumEntries && Interface == 0; Index++)
    {
        const SOCKADDR_INET *Address = &Table->Table[Index].Address;

        if (Version4 ? Address->Ipv4.sin_addr.s_addr == Local4
                     : !memcmp(&Address->Ipv6.sin6_addr, &Event->header.localAddrV6, 16))
        {
            Interface = Table->Table[Index].InterfaceIndex;
        }
    }
    FreeMibTable(Table);
    return Interface;
}

DWORD
MpsGetEndpointSession(
    _In_ const FWPM_NET_EVENT0 *Event)
{
    BOOL Version4 = Event->header.ipVersion == FWP_IP_VERSION_V4;
    ULONG Family = Version4 ? AF_INET : AF_INET6;
    DWORD Size = 0, Error, Attempt, Index, Count, ProcessId = 0, Session;
    PVOID Table = NULL;

    if (Event->header.ipProtocol != IPPROTO_UDP)
        return 0xFFFFFFFF;

    for (Attempt = 0; Attempt < 4; Attempt++)
    {
        Error = GetExtendedUdpTable(Table, &Size, FALSE, Family, UDP_TABLE_OWNER_PID, 0);
        if (Error != ERROR_INSUFFICIENT_BUFFER)
            break;
        free(Table);
        Table = malloc(Size);
        if (Table == NULL)
            return 0xFFFFFFFF;
    }

    if (Error == NO_ERROR && Table != NULL)
    {
        const MIB_UDPTABLE_OWNER_PID *Table4 = Table;
        const MIB_UDP6TABLE_OWNER_PID *Table6 = Table;

        Count = Version4 ? Table4->dwNumEntries : Table6->dwNumEntries;
        for (Index = 0; Index < Count && ProcessId == 0; Index++)
        {
            DWORD Port = Version4 ? Table4->table[Index].dwLocalPort : Table6->table[Index].dwLocalPort;

            if (ntohs((u_short)Port) == Event->header.localPort)
                ProcessId = Version4 ? Table4->table[Index].dwOwningPid : Table6->table[Index].dwOwningPid;
        }
    }
    free(Table);

    if (ProcessId == 0 || !ProcessIdToSessionId(ProcessId, &Session))
        return 0xFFFFFFFF;
    return Session;
}

static BOOL
MpsGetLogSettings(
    _In_ HKEY PolicyKey,
    _In_ ULONG Profiles,
    _In_ PCWSTR Setting,
    _Out_writes_(Capacity) PWSTR Path,
    _In_ DWORD Capacity,
    _Out_ DWORD *MaximumKilobytes)
{
    static const struct
    {
        ULONG Profile;
        PCWSTR Key;
    } Keys[] =
    {
        { MPS_PROFILE_DOMAIN, L"DomainProfile\\Logging" },
        { MPS_PROFILE_PRIVATE, L"StandardProfile\\Logging" },
        { MPS_PROFILE_PUBLIC, L"PublicProfile\\Logging" },
    };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Keys); Index++)
    {
        DWORD Enabled = 0, Size = sizeof(Enabled), Expanded;
        WCHAR Raw[MAX_PATH];

        if (!(Profiles & Keys[Index].Profile) ||
            RegGetValueW(PolicyKey, Keys[Index].Key, Setting, RRF_RT_REG_DWORD, NULL, &Enabled,
                         &Size) != ERROR_SUCCESS ||
            !Enabled)
            continue;

        Size = sizeof(Raw);
        if (RegGetValueW(PolicyKey, Keys[Index].Key, L"LogFilePath",
                         RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL, Raw, &Size) != ERROR_SUCCESS)
            lstrcpynW(Raw, L"%systemroot%\\system32\\LogFiles\\Firewall\\pfirewall.log", ARRAYSIZE(Raw));
        Expanded = ExpandEnvironmentStringsW(Raw, Path, Capacity);
        if (Expanded == 0 || Expanded > Capacity)
            continue;

        Size = sizeof(*MaximumKilobytes);
        if (RegGetValueW(PolicyKey, Keys[Index].Key, L"LogFileSize", RRF_RT_REG_DWORD, NULL, MaximumKilobytes,
                         &Size) != ERROR_SUCCESS)
            *MaximumKilobytes = 4096;
        return TRUE;
    }
    return FALSE;
}

static VOID
MpsCreateParents(
    _Inout_ PWSTR Path)
{
    PWSTR Separator;

    for (Separator = wcschr(Path, L'\\'); Separator != NULL; Separator = wcschr(Separator + 1, L'\\'))
    {
        *Separator = UNICODE_NULL;
        CreateDirectoryW(Path, NULL);
        *Separator = L'\\';
    }
}

VOID
MpsCollectAllowed(
    _In_ HANDLE Engine,
    _In_ HKEY PolicyKey,
    _In_ ULONG Profiles)
{
    PMPS_COLLECT_ALLOWED Collect =
        (PMPS_COLLECT_ALLOWED)MpsFindPrivate("FwpmLiberNtNetEventCollectAllowed0");
    WCHAR Path[MAX_PATH];
    DWORD Maximum;

    if (Collect != NULL)
    {
        Collect(Engine, MpsGetLogSettings(PolicyKey, Profiles, L"LogSuccessfulConnections", Path, ARRAYSIZE(Path),
                                          &Maximum));
    }
}

typedef struct _MPS_EVENTS
{
    HANDLE Enum;
    FWPM_NET_EVENT0 **Events;
    UINT32 Count;
    UINT32 Next;
    UINT32 Same;
    MPS_LOG_STREAM *Position;
} MPS_EVENTS;

static VOID
MpsReadEvents(
    _In_ HANDLE Engine,
    _Inout_ MPS_EVENTS *Events)
{
    if (FwpmNetEventEnum0(Engine, Events->Enum, 0xffffffff, &Events->Events, &Events->Count) != ERROR_SUCCESS)
        Events->Count = 0;
}

static UINT64
MpsEventTime(
    _In_ const FWPM_NET_EVENT0 *Event)
{
    return ((UINT64)Event->header.timeStamp.dwHighDateTime << 32) | Event->header.timeStamp.dwLowDateTime;
}

static const FWPM_NET_EVENT0 *
MpsNextEvent(
    _Inout_ MPS_EVENTS *Events)
{
    while (Events->Next < Events->Count)
    {
        const FWPM_NET_EVENT0 *Event = Events->Events[Events->Next];
        UINT64 Time = MpsEventTime(Event);

        if (Time > Events->Position->Time ||
            (Time == Events->Position->Time && ++Events->Same > Events->Position->Count))
        {
            return Event;
        }
        Events->Next++;
    }
    return NULL;
}

static VOID
MpsTakeEvent(
    _Inout_ MPS_EVENTS *Events)
{
    UINT64 Time = MpsEventTime(Events->Events[Events->Next++]);

    if (Time == Events->Position->Time)
    {
        Events->Position->Count = Events->Same;
    }
    else
    {
        Events->Position->Time = Time;
        Events->Position->Count = Events->Same = 1;
    }
}

static VOID
MpsFreeEvents(
    _In_ HANDLE Engine,
    _Inout_ MPS_EVENTS *Events)
{
    if (Events->Events != NULL)
        FwpmFreeMemory0((void **)&Events->Events);
    if (Events->Enum != NULL)
        FwpmNetEventDestroyEnumHandle0(Engine, Events->Enum);
}

VOID
MpsLogEvents(
    _In_ HANDLE Engine,
    _In_ HKEY PolicyKey,
    _In_ ULONG Profiles,
    _In_opt_ const MPS_INTERFACES *Interfaces,
    _Inout_ MPS_LOG_POSITION *Position)
{
    PMPS_CREATE_ALLOWED_ENUM CreateAllowed =
        (PMPS_CREATE_ALLOWED_ENUM)MpsFindPrivate("FwpmLiberNtNetEventCreateAllowedEnumHandle0");
    PMPS_EVENT_PROCESS GetProcess = (PMPS_EVENT_PROCESS)MpsFindPrivate("FwpmLiberNtNetEventGetProcessId0");
    MPS_EVENTS Drops = { 0 }, Allowed = { 0 };

    Drops.Position = &Position->Drops;
    Allowed.Position = &Position->Allowed;
    if (FwpmNetEventCreateEnumHandle0(Engine, NULL, &Drops.Enum) == ERROR_SUCCESS)
        MpsReadEvents(Engine, &Drops);
    if (CreateAllowed != NULL && CreateAllowed(Engine, &Allowed.Enum) == ERROR_SUCCESS)
        MpsReadEvents(Engine, &Allowed);

    for (;;)
    {
        const FWPM_NET_EVENT0 *Drop = MpsNextEvent(&Drops);
        const FWPM_NET_EVENT0 *Permit = MpsNextEvent(&Allowed);
        const FWPM_NET_EVENT0 *Event;
        BOOL IsDrop = Drop != NULL && (Permit == NULL || MpsEventTime(Drop) <= MpsEventTime(Permit));
        ULONG EventProfiles;
        WCHAR Path[MAX_PATH];
        DWORD Maximum;
        char Line[256];

        Event = IsDrop ? Drop : Permit;
        if (Event == NULL)
            break;
        MpsTakeEvent(IsDrop ? &Drops : &Allowed);

        EventProfiles = MpsGetEventProfiles(Interfaces, MpsFindEventInterface(Event), Profiles);
        if (MpsGetLogSettings(PolicyKey, EventProfiles, IsDrop ? L"LogDroppedPackets" : L"LogSuccessfulConnections",
                              Path, ARRAYSIZE(Path), &Maximum) &&
            MpsFormatEvent(Event, GetProcess != NULL ? GetProcess(Event) : 0, Line, sizeof(Line)))
        {
            MpsCreateParents(Path);
            MpsAppendLog(Path, Line, Maximum);
        }
        if (IsDrop && Position->Dropped != NULL)
            Position->Dropped(PolicyKey, EventProfiles, Event);
    }

    MpsFreeEvents(Engine, &Drops);
    MpsFreeEvents(Engine, &Allowed);
}
