/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a sandboxed process finds the same present devices as its parent
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <sddl.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <devpkey.h>

#define RESULT_VALID 0x40000000

static BOOL
ReadNodeProperties(DEVINST Node, ULONG Status)
{
    DEVPROP_BOOLEAN Flag;
    DEVPROPTYPE Type;
    ULONG Size = sizeof(Flag);

    if (CM_Get_DevNode_PropertyW(Node, &DEVPKEY_Device_IsPresent, &Type, (BYTE *)&Flag, &Size, 0) != CR_SUCCESS ||
        Type != DEVPROP_TYPE_BOOLEAN || Size != sizeof(Flag) || Flag != DEVPROP_TRUE)
        return FALSE;
    Size = sizeof(Flag);
    if (CM_Get_DevNode_PropertyW(Node, &DEVPKEY_Device_HasProblem, &Type, (BYTE *)&Flag, &Size, 0) != CR_SUCCESS ||
        Type != DEVPROP_TYPE_BOOLEAN || Size != sizeof(Flag) || Flag != ((Status & DN_HAS_PROBLEM) ? DEVPROP_TRUE : DEVPROP_FALSE))
        return FALSE;

    Size = 0;
    return CM_Get_DevNode_PropertyW(Node, &DEVPKEY_Device_Stack, &Type, NULL, &Size, 0) == CR_BUFFER_SMALL &&
           Type == DEVPROP_TYPE_STRING_LIST && Size >= 2 * sizeof(WCHAR);
}

/* Counts the present devices, and those of them whose hardware IDs and status can be read */
static
ULONG
CountPresentDevices(
    _Out_ PULONG Readable)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    ULONG Count = 0, Status, Problem;
    BYTE HardwareIds[4096];
    WCHAR Instance[MAX_DEVICE_ID_LEN];
    DEVINST Located;
    HDEVINFO Set;

    *Readable = 0;
    Set = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (Set == INVALID_HANDLE_VALUE)
        return 0;
    while (SetupDiEnumDeviceInfo(Set, Count, &Device))
    {
        Count++;
        SetLastError(ERROR_SUCCESS);
        if (!SetupDiGetDeviceRegistryPropertyW(Set, &Device, SPDRP_HARDWAREID, NULL, HardwareIds, sizeof(HardwareIds),
                                               NULL) &&
            GetLastError() != ERROR_INVALID_DATA)
        {
            continue;
        }
        if (CM_Get_Device_IDW(Device.DevInst, Instance, ARRAYSIZE(Instance), 0) == CR_SUCCESS &&
            CM_Locate_DevNodeW(&Located, Instance, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS &&
            CM_Get_DevNode_Status(&Status, &Problem, Located, 0) == CR_SUCCESS &&
            ReadNodeProperties(Located, Status))
        {
            (*Readable)++;
        }
    }
    SetupDiDestroyDeviceInfoList(Set);
    return Count;
}

static
CONFIGRET
LocateMissingDevice(VOID)
{
    DEVINST Located;

    return CM_Locate_DevNodeW(&Located, (DEVINSTID_W)L"ROOT\\KMTESTNOSUCHDEVICE\\0000", CM_LOCATE_DEVNODE_NORMAL);
}

static
DWORD
ChildResult(VOID)
{
    ULONG Readable, Count = CountPresentDevices(&Readable);

    return RESULT_VALID | ((LocateMissingDevice() & 0xff) << 20) | (min(Readable, 0x3ff) << 10) | min(Count, 0x3ff);
}

static
VOID
SetLowIntegrity(
    _In_ HANDLE Token)
{
    TOKEN_MANDATORY_LABEL Label = { { NULL, SE_GROUP_INTEGRITY } };
    PSID Low = NULL;

    ok(ConvertStringSidToSidW(L"S-1-16-4096", &Low), "ConvertStringSidToSid failed: %lu\n", GetLastError());
    Label.Label.Sid = Low;
    ok(SetTokenInformation(Token, TokenIntegrityLevel, &Label, sizeof(Label) + GetLengthSid(Low)),
       "SetTokenInformation(TokenIntegrityLevel) failed: %lu\n", GetLastError());
    LocalFree(Low);
}

static
VOID
CheckChild(
    _In_ PCSTR Mode,
    _In_ HANDLE Token,
    _In_ ULONG Count,
    _In_ ULONG Readable)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    DWORD Code = 0;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    _snwprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" DeviceListLowIntegrity child", Path);
    if (!CreateProcessAsUserW(Token, NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "%s: CreateProcessAsUser failed: %lu\n", Mode, GetLastError());
        return;
    }
    ok(WaitForSingleObject(Process.hProcess, 60000) == WAIT_OBJECT_0, "%s: the child did not finish\n", Mode);
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

    ok(Code & RESULT_VALID, "%s: the child returned %#lx\n", Mode, Code);
    if (!(Code & RESULT_VALID))
        return;
    ok((Code & 0x3ff) == min(Count, 0x3ff), "%s: %lu present devices, the parent has %lu\n", Mode, Code & 0x3ff, Count);
    ok(((Code >> 10) & 0x3ff) == min(Readable, 0x3ff), "%s: %lu readable devices, the parent has %lu\n", Mode,
       (Code >> 10) & 0x3ff, Readable);
    ok(((Code >> 20) & 0xff) == CR_NO_SUCH_DEVNODE, "%s: locating a missing device returned %lu\n", Mode,
       (Code >> 20) & 0xff);
}

START_TEST(DeviceListLowIntegrity)
{
    SID_AND_ATTRIBUTES Restricting[4] = { { NULL } };
    static PCWSTR RestrictingSids[4] = { L"S-1-1-0", L"S-1-5-32-545", L"S-1-5-12", L"S-1-5-4" };
    SID_AND_ATTRIBUTES Admin = { NULL };
    HANDLE Token, Low, Restricted;
    ULONG Count, Readable, i;
    char **Argv;

    if (winetest_get_mainargs(&Argv) >= 3)
        ExitProcess(ChildResult());

    Count = CountPresentDevices(&Readable);
    ok(Count > 0, "No present device\n");
    ok(Readable == Count, "%lu of %lu present devices can be read\n", Readable, Count);
    ok(LocateMissingDevice() == CR_NO_SUCH_DEVNODE, "A missing device was located\n");

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Token))
    {
        skip("OpenProcessToken failed: %lu\n", GetLastError());
        return;
    }

    if (ConvertStringSidToSidW(L"S-1-5-32-544", &Admin.Sid))
    {
        if (CreateRestrictedToken(Token, DISABLE_MAX_PRIVILEGE, 1, &Admin, 0, NULL, 0, NULL, &Restricted))
        {
            CheckChild("administrators disabled", Restricted, Count, Readable);
            CloseHandle(Restricted);
        }
        else
            ok(0, "CreateRestrictedToken failed %lu\n", GetLastError());
        LocalFree(Admin.Sid);
    }
    else
        ok(0, "ConvertStringSidToSid failed %lu\n", GetLastError());

    ok(DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenPrimary, &Low),
       "DuplicateTokenEx failed: %lu\n", GetLastError());
    SetLowIntegrity(Low);
    CheckChild("low integrity", Low, Count, Readable);
    CloseHandle(Low);

    /* A sandbox token: restricted to the everyone, users, restricted and interactive groups, at low integrity */
    for (i = 0; i < ARRAYSIZE(Restricting); i++)
        ConvertStringSidToSidW(RestrictingSids[i], &Restricting[i].Sid);
    ok(CreateRestrictedToken(Token, DISABLE_MAX_PRIVILEGE, 0, NULL, 0, NULL, ARRAYSIZE(Restricting), Restricting,
                             &Restricted),
       "CreateRestrictedToken failed: %lu\n", GetLastError());
    SetLowIntegrity(Restricted);
    CheckChild("restricted", Restricted, Count, Readable);
    CloseHandle(Restricted);

    for (i = 0; i < ARRAYSIZE(Restricting); i++)
        LocalFree(Restricting[i].Sid);
    CloseHandle(Token);
}
