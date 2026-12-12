/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A low-integrity process finds the same present device interfaces as its parent
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <sddl.h>
#include <setupapi.h>
#include <cfgmgr32.h>

/* GUID_DEVINTERFACE_VOLUME: every system has a present volume */
static GUID VolumeInterface = { 0x53f5630d, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };

#define RESULT_VALID 0x40000000

static
ULONG
CountPresentInterfaces(
    _Out_ CONFIGRET *Result)
{
    ULONG Length = 0, Count = 0;
    PWSTR List, Entry;

    *Result = CM_Get_Device_Interface_List_SizeW(&Length, &VolumeInterface, NULL, CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    if (*Result != CR_SUCCESS || Length < 2)
        return 0;

    List = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Length * sizeof(WCHAR));
    if (List == NULL)
        return 0;
    *Result = CM_Get_Device_Interface_ListW(&VolumeInterface, NULL, List, Length, CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    if (*Result == CR_SUCCESS)
    {
        for (Entry = List; *Entry; Entry += wcslen(Entry) + 1)
            Count++;
    }
    HeapFree(GetProcessHeap(), 0, List);
    return Count;
}

static
ULONG
CountSetupInterfaces(VOID)
{
    SP_DEVICE_INTERFACE_DATA Interface = { sizeof(Interface) };
    HDEVINFO Set;
    ULONG Count = 0;

    Set = SetupDiGetClassDevsW(&VolumeInterface, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (Set == INVALID_HANDLE_VALUE)
        return 0;
    while (SetupDiEnumDeviceInterfaces(Set, NULL, &VolumeInterface, Count, &Interface))
        Count++;
    SetupDiDestroyDeviceInfoList(Set);
    return Count;
}

static
DWORD
ChildResult(VOID)
{
    CONFIGRET Result;
    ULONG Present = CountPresentInterfaces(&Result);

    return RESULT_VALID | (min(CountSetupInterfaces(), 0xff) << 16) | (min(Present, 0xff) << 8) | (Result & 0xff);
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
    _In_ ULONG Present,
    _In_ ULONG Setup)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    DWORD Code = 0;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    _snwprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" InterfaceListLowIntegrity child", Path);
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
    ok((Code & 0xff) == CR_SUCCESS, "%s: CM_Get_Device_Interface_List returned %lu\n", Mode, Code & 0xff);
    ok(((Code >> 8) & 0xff) == min(Present, 0xff), "%s: %lu present interfaces, the parent has %lu\n",
       Mode, (Code >> 8) & 0xff, Present);
    ok(((Code >> 16) & 0xff) == min(Setup, 0xff), "%s: SetupDi listed %lu interfaces, the parent %lu\n",
       Mode, (Code >> 16) & 0xff, Setup);
}

START_TEST(InterfaceListLowIntegrity)
{
    SID_AND_ATTRIBUTES Restricting[4] = { { NULL } };
    static PCWSTR RestrictingSids[4] = { L"S-1-1-0", L"S-1-5-32-545", L"S-1-5-12", L"S-1-5-4" };
    HANDLE Token, Low, Restricted;
    CONFIGRET Result;
    ULONG Present, Setup, i;
    char **Argv;

    if (winetest_get_mainargs(&Argv) >= 3)
        ExitProcess(ChildResult());

    Present = CountPresentInterfaces(&Result);
    ok(Result == CR_SUCCESS, "CM_Get_Device_Interface_List returned %lu\n", Result);
    ok(Present > 0, "No present volume interface\n");
    Setup = CountSetupInterfaces();
    ok(Setup == Present, "SetupDi listed %lu interfaces, the configuration manager %lu\n", Setup, Present);

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Token))
    {
        skip("OpenProcessToken failed: %lu\n", GetLastError());
        return;
    }

    ok(DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenPrimary, &Low),
       "DuplicateTokenEx failed: %lu\n", GetLastError());
    SetLowIntegrity(Low);
    CheckChild("low integrity", Low, Present, Setup);
    CloseHandle(Low);

    /* A sandbox token: restricted to the everyone, users, restricted and interactive groups, at low integrity */
    for (i = 0; i < ARRAYSIZE(Restricting); i++)
        ConvertStringSidToSidW(RestrictingSids[i], &Restricting[i].Sid);
    ok(CreateRestrictedToken(Token, DISABLE_MAX_PRIVILEGE, 0, NULL, 0, NULL, ARRAYSIZE(Restricting), Restricting,
                             &Restricted),
       "CreateRestrictedToken failed: %lu\n", GetLastError());
    SetLowIntegrity(Restricted);
    CheckChild("restricted", Restricted, Present, Setup);
    CloseHandle(Restricted);

    for (i = 0; i < ARRAYSIZE(Restricting); i++)
        LocalFree(Restricting[i].Sid);
    CloseHandle(Token);
}
