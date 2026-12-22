/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The name of a share finds the share that is there, with and without something behind it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rxce/rxce.c"
#include <hostrt.h>
#include <setjmp.h>

BOOLEAN NTAPI ExIsResourceAcquiredExclusiveLite(PERESOURCE Resource) { return TRUE; }

static RX_PREFIX_TABLE Table;
static SRV_CALL Server;
static NET_ROOT Share;
static V_NET_ROOT Connection;

static VOID Insert(PRX_PREFIX_ENTRY Entry, PCWSTR Name, PVOID Container, PULONG References)
{
    RtlInitUnicodeString(&Entry->Prefix, Name);
    RxPrefixTableInsertName(&Table, Entry, Container, References, Entry->Prefix.Length, NULL);
}

static VOID LookAt(ULONG Line, PCWSTR Text, PVOID Expected, USHORT Remaining)
{
    UNICODE_STRING Name, Rest;
    PVOID Found;

    RtlInitUnicodeString(&Name, Text);
    Found = RxTableLookupName(&Table, &Name, &Rest, NULL);
    HOST_CHECK_MSG(Found == Expected, "line %u: %s", (unsigned)Line, Found == NULL ? "nothing" : Found == &Server ? "the server" : "the share");
    HOST_CHECK_MSG(Rest.Length == Remaining * sizeof(WCHAR) &&
                   (PCHAR)Rest.Buffer + Rest.Length == (PCHAR)Name.Buffer + Name.Length, "line %u: %u bytes left", (unsigned)Line, Rest.Length);
}

#define Look(Text, Expected, Remaining) LookAt(__LINE__, Text, Expected, Remaining)

static jmp_buf Asked;
static RX_CONNECTION_ID Id;

static NTSTATUS NTAPI GetConnectionId(PRX_CONTEXT RxContext, PRX_CONNECTION_ID ConnectionId)
{
    Id = *ConnectionId;
    longjmp(Asked, 1);
}

/* a mini-redirector without connection numbers has one structure for a share, whatever the stack held: all bytes of the
 * number are compared, and this file is built with a pattern in variables that nobody sets */
static VOID CheckConnectionId(VOID)
{
    static const RX_CONNECTION_ID None;
    static MINIRDR_DISPATCH Dispatch;
    static RDBSS_DEVICE_OBJECT Device;
    static RX_CONTEXT Context;
    UNICODE_STRING Name, Rest;

    NodeType(&Dispatch) = RDBSS_NTC_MINIRDR_DISPATCH;
    Dispatch.MRxGetConnectionId = GetConnectionId;
    Device.Dispatch = &Dispatch;
    Context.RxDeviceObject = &Device;
    RtlInitUnicodeString(&Name, L"\\;:0\\server\\share");
    if (setjmp(Asked) == 0)
    {
        RxFindOrConstructVirtualNetRoot(&Context, NULL, &Name, NET_ROOT_DISK, &Rest);
        HOST_CHECK_MSG(FALSE, "the mini-redirector was not asked");
    }
    HOST_CHECK_MSG(RxEqualConnectionId(&Id, &None), "%x %x", (unsigned)Id.Luid.LowPart, (unsigned)Id.Luid.HighPart);
}

int main(void)
{
    ULONG i;

    Table.IsNetNameTable = Table.CaseInsensitiveMatch = TRUE;
    Table.TableSize = RX_PREFIX_TABLE_DEFAULT_LENGTH;
    InitializeListHead(&Table.MemberQueue);
    for (i = 0; i < RX_PREFIX_TABLE_DEFAULT_LENGTH; i++)
        InitializeListHead(&Table.HashBuckets[i]);
    NodeType(&Server) = RDBSS_NTC_SRVCALL;
    NodeType(&Share) = RDBSS_NTC_NETROOT;
    NodeType(&Connection) = RDBSS_NTC_V_NETROOT;
    InitializeListHead(&Share.VirtualNetRoots);
    Share.DefaultVNetRoot = &Connection;
    Insert(&Server.PrefixEntry, L"\\server", &Server, (PULONG)&Server.NodeReferenceCount);
    Look(L"\\server\\share\\file", &Server, 11);
    Look(L"\\server\\share", &Server, 6);
    Look(L"\\server", &Server, 0);
    Insert(&Share.PrefixEntry, L"\\server\\share", &Share, (PULONG)&Share.NodeReferenceCount);
    Insert(&Connection.PrefixEntry, L"\\;X:0\\server\\share", &Connection, (PULONG)&Connection.NodeReferenceCount);
    Look(L"\\server\\share\\file", &Connection, 5);
    Look(L"\\SERVER\\Share\\", &Connection, 1);
    Look(L"\\SERVER\\Share", &Connection, 0);
    Look(L"\\;X:0\\server\\share\\file", &Connection, 5);
    Look(L"\\;X:0\\server\\share", &Connection, 0);
    Look(L"\\server\\shar", &Server, 5);
    Look(L"\\server\\share2", &Server, 7);
    Look(L"\\server2\\share", NULL, 14);
    Look(L"\\server2", NULL, 8);
    CheckConnectionId();
    return HOST_CHECK_DONE();
}
