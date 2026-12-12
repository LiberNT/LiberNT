/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a low-integrity process enumerates the same device interfaces as its creator
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <sddl.h>
#include <strsafe.h>
#include <initguid.h>

DEFINE_GUID(LowIlVolumeInterface, 0x53f5630d, 0xb6bf, 0x11d0, 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b);

static ULONG
CountListedInterfaces(VOID)
{
    WCHAR *List, *Entry;
    ULONG Length = 0, Count = 0;

    if (CM_Get_Device_Interface_List_SizeW(&Length, (LPGUID)&LowIlVolumeInterface, NULL,
                                           CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || Length < 2)
    {
        return 0;
    }
    List = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Length * sizeof(WCHAR));
    if (!List)
        return 0;
    if (CM_Get_Device_Interface_ListW((LPGUID)&LowIlVolumeInterface, NULL, List, Length,
                                      CM_GET_DEVICE_INTERFACE_LIST_PRESENT) == CR_SUCCESS)
    {
        for (Entry = List; *Entry; Entry += wcslen(Entry) + 1)
            Count++;
    }
    HeapFree(GetProcessHeap(), 0, List);
    return Count;
}

static ULONG
CountClassDevsInterfaces(VOID)
{
    SP_DEVICE_INTERFACE_DATA Interface;
    HDEVINFO Devices;
    ULONG Count = 0;

    Devices = SetupDiGetClassDevsW(&LowIlVolumeInterface, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (Devices == INVALID_HANDLE_VALUE)
        return 0;
    Interface.cbSize = sizeof(Interface);
    while (SetupDiEnumDeviceInterfaces(Devices, NULL, &LowIlVolumeInterface, Count, &Interface))
        Count++;
    SetupDiDestroyDeviceInfoList(Devices);
    return Count;
}

/* The child reports both counts in its exit code: the configuration manager's in the low word, SetupAPI's above. */
static BOOL
RunLowIntegrityChild(DWORD *ExitCode)
{
    TOKEN_MANDATORY_LABEL Label;
    PROCESS_INFORMATION Process;
    STARTUPINFOW Startup;
    WCHAR Command[MAX_PATH + 64];
    HANDLE Token = NULL, Child = NULL;
    PSID LowSid = NULL;
    BOOL Result = FALSE;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ADJUST_DEFAULT |
                          TOKEN_ASSIGN_PRIMARY, &Token) ||
        !DuplicateTokenEx(Token, 0, NULL, SecurityImpersonation, TokenPrimary, &Child) ||
        !ConvertStringSidToSidW(L"S-1-16-4096", &LowSid))
    {
        goto Done;
    }
    Label.Label.Attributes = SE_GROUP_INTEGRITY;
    Label.Label.Sid = LowSid;
    if (!SetTokenInformation(Child, TokenIntegrityLevel, &Label, sizeof(Label) + GetLengthSid(LowSid)))
        goto Done;

    Command[0] = L'"';
    GetModuleFileNameW(NULL, Command + 1, MAX_PATH);
    StringCchCatW(Command, _countof(Command), L"\" LowIntegrityInterfaces child");
    ZeroMemory(&Startup, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    if (!CreateProcessAsUserW(Child, NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
        goto Done;
    WaitForSingleObject(Process.hProcess, INFINITE);
    Result = GetExitCodeProcess(Process.hProcess, ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

Done:
    if (LowSid)
        LocalFree(LowSid);
    if (Child)
        CloseHandle(Child);
    if (Token)
        CloseHandle(Token);
    return Result;
}

START_TEST(LowIntegrityInterfaces)
{
    ULONG Listed, ClassDevs;
    DWORD ExitCode = 0;
    char **Argv;
    int Argc;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 3 && !strcmp(Argv[2], "child"))
        ExitProcess((CountListedInterfaces() & 0xFFFF) | (CountClassDevsInterfaces() << 16));

    Listed = CountListedInterfaces();
    ClassDevs = CountClassDevsInterfaces();
    if (!Listed)
    {
        skip("no present volume interface to compare\n");
        return;
    }
    ok(ClassDevs == Listed, "SetupAPI lists %lu volume interfaces, the configuration manager %lu\n", ClassDevs, Listed);

    ok(RunLowIntegrityChild(&ExitCode), "the low-integrity child did not run: %lu\n", GetLastError());
    ok((ExitCode & 0xFFFF) == Listed, "a low-integrity process lists %lu volume interfaces, its creator %lu\n",
       ExitCode & 0xFFFF, Listed);
    ok((ExitCode >> 16) == ClassDevs, "SetupAPI in a low-integrity process lists %lu volume interfaces, its creator %lu\n",
       ExitCode >> 16, ClassDevs);
}
