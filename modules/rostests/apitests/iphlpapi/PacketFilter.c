/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the packet filtering API entry points
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <fltdefs.h>
#include <string.h>

typedef DWORD (WINAPI *PCREATE)(DWORD, PFFORWARD_ACTION, PFFORWARD_ACTION, BOOL, BOOL, INTERFACE_HANDLE *);
typedef DWORD (WINAPI *PHANDLE1)(INTERFACE_HANDLE);
typedef DWORD (WINAPI *PBINDIP)(INTERFACE_HANDLE, PFADDRESSTYPE, PBYTE);
typedef DWORD (WINAPI *PBINDINDEX)(INTERFACE_HANDLE, DWORD, PFADDRESSTYPE, PBYTE);
typedef DWORD (WINAPI *PADDFILTERS)(INTERFACE_HANDLE, DWORD, PPF_FILTER_DESCRIPTOR, DWORD, PPF_FILTER_DESCRIPTOR, PFILTER_HANDLE);
typedef DWORD (WINAPI *PREMOVEFILTERS)(INTERFACE_HANDLE, DWORD, PPF_FILTER_DESCRIPTOR, DWORD, PPF_FILTER_DESCRIPTOR);
typedef DWORD (WINAPI *PREMOVEHANDLES)(INTERFACE_HANDLE, DWORD, PFILTER_HANDLE);
typedef DWORD (WINAPI *PREBIND)(INTERFACE_HANDLE, PPF_LATEBIND_INFO);
typedef DWORD (WINAPI *PGLOBAL)(INTERFACE_HANDLE, GLOBAL_FILTER);
typedef DWORD (WINAPI *PMAKELOG)(HANDLE);
typedef DWORD (WINAPI *PSETLOG)(PBYTE, DWORD, DWORD, DWORD, PDWORD, PDWORD, PDWORD);
typedef DWORD (WINAPI *PDELETELOG)(VOID);
typedef DWORD (WINAPI *PSTATS)(INTERFACE_HANDLE, PPF_INTERFACE_STATS, PDWORD, BOOL);
typedef DWORD (WINAPI *PTEST)(INTERFACE_HANDLE, INTERFACE_HANDLE, DWORD, PBYTE, PPFFORWARD_ACTION);

static HMODULE Iphlpapi;

static FARPROC
Get(const char *Name)
{
    FARPROC Proc = GetProcAddress(Iphlpapi, Name);
    char Plain[64];
    const char *At;

    if (Proc)
        return Proc;
    lstrcpynA(Plain, Name + 1, sizeof(Plain));
    At = strchr(Plain, '@');
    if (At)
        Plain[At - Plain] = 0;
    Proc = GetProcAddress(Iphlpapi, Plain);
    if (!Proc)
        trace("neither %s nor %s is exported\n", Name, Plain);
    return Proc;
}

START_TEST(PacketFilter)
{
    PCREATE Create;
    PHANDLE1 Unbind, Delete;
    PBINDIP BindIp;
    PBINDINDEX BindIndex;
    PADDFILTERS AddFilters;
    PREMOVEFILTERS RemoveFilters;
    PREMOVEHANDLES RemoveHandles;
    PREBIND Rebind;
    PGLOBAL AddGlobal, RemoveGlobal;
    PMAKELOG MakeLog;
    PSETLOG SetLog;
    PDELETELOG DeleteLog;
    PSTATS Stats;
    PTEST Test;
    INTERFACE_HANDLE Interface = NULL;
    PF_FILTER_DESCRIPTOR Filter;
    FILTER_HANDLE Handle = NULL;
    PFFORWARD_ACTION Action = PF_ACTION_FORWARD;
    BYTE Address[4] = { 127, 0, 0, 1 }, Mask[4] = { 255, 255, 255, 255 };
    BYTE Packet[20] = { 0x45 };
    DWORD Status, Size = 0;

    Iphlpapi = GetModuleHandleW(L"iphlpapi.dll");
    Create = (PCREATE)Get("_PfCreateInterface@24");
    Unbind = (PHANDLE1)Get("_PfUnBindInterface@4");
    Delete = (PHANDLE1)Get("_PfDeleteInterface@4");
    BindIp = (PBINDIP)Get("_PfBindInterfaceToIPAddress@12");
    BindIndex = (PBINDINDEX)Get("_PfBindInterfaceToIndex@16");
    AddFilters = (PADDFILTERS)Get("_PfAddFiltersToInterface@24");
    RemoveFilters = (PREMOVEFILTERS)Get("_PfRemoveFiltersFromInterface@20");
    RemoveHandles = (PREMOVEHANDLES)Get("_PfRemoveFilterHandles@12");
    Rebind = (PREBIND)Get("_PfRebindFilters@8");
    AddGlobal = (PGLOBAL)Get("_PfAddGlobalFilterToInterface@8");
    RemoveGlobal = (PGLOBAL)Get("_PfRemoveGlobalFilterFromInterface@8");
    MakeLog = (PMAKELOG)Get("_PfMakeLog@4");
    SetLog = (PSETLOG)Get("_PfSetLogBuffer@28");
    DeleteLog = (PDELETELOG)Get("_PfDeleteLog@0");
    Stats = (PSTATS)Get("_PfGetInterfaceStatistics@16");
    Test = (PTEST)Get("_PfTestPacket@20");
    if (!Create || !Unbind || !Delete || !BindIp || !BindIndex || !AddFilters || !RemoveFilters || !RemoveHandles ||
        !Rebind || !AddGlobal || !RemoveGlobal || !MakeLog || !SetLog || !DeleteLog || !Stats || !Test)
    {
        skip("the packet filtering API is not exported\n");
        return;
    }

    Status = Create(0, PF_ACTION_FORWARD, PF_ACTION_FORWARD, FALSE, TRUE, &Interface);
    trace("PfCreateInterface returned %lu, handle %p\n", Status, Interface);
    if (Status != NO_ERROR)
    {
        trace("PfDeleteLog returned %lu\n", DeleteLog());
        ok(Test(NULL, NULL, sizeof(Packet), Packet, &Action) != NO_ERROR, "PfTestPacket without an interface succeeded\n");
        ok(AddGlobal(NULL, GF_FRAGMENTS) != NO_ERROR, "PfAddGlobalFilterToInterface on no interface succeeded\n");
        skip("no packet filter engine\n");
        return;
    }

    ok(BindIp(Interface, PF_IPV4, Address) == NO_ERROR, "PfBindInterfaceToIPAddress failed\n");
    ZeroMemory(&Filter, sizeof(Filter));
    Filter.dwFilterFlags = FD_FLAGS_NOSYN;
    Filter.pfatType = PF_IPV4;
    Filter.SrcAddr = Address;
    Filter.SrcMask = Mask;
    Filter.DstAddr = Address;
    Filter.DstMask = Mask;
    Filter.dwProtocol = FILTER_PROTO_TCP;
    Filter.wDstPort = 1;
    Status = AddFilters(Interface, 1, &Filter, 0, NULL, &Handle);
    ok(Status == NO_ERROR, "PfAddFiltersToInterface: %lu\n", Status);
    if (Status == NO_ERROR)
        ok(RemoveHandles(Interface, 1, &Handle) == NO_ERROR, "PfRemoveFilterHandles failed\n");
    Status = Stats(Interface, NULL, &Size, FALSE);
    ok(Status == ERROR_INSUFFICIENT_BUFFER && Size != 0, "statistics size query: %lu, %lu\n", Status, Size);
    ok(AddGlobal(Interface, GF_FRAGMENTS) == NO_ERROR, "PfAddGlobalFilterToInterface failed\n");
    ok(RemoveGlobal(Interface, GF_FRAGMENTS) == NO_ERROR, "PfRemoveGlobalFilterFromInterface failed\n");
    ok(Unbind(Interface) == NO_ERROR, "PfUnBindInterface failed\n");
    ok(Delete(Interface) == NO_ERROR, "PfDeleteInterface failed\n");
}
