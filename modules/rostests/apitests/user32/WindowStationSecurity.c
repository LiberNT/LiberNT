/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the security a window station and a desktop get, and that opening one is checked against it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <sddl.h>
#include <strsafe.h>
#include <tlhelp32.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>

static
BOOL
GetSddl(
    _In_ HANDLE Object,
    _In_ SECURITY_INFORMATION Info,
    _Out_writes_(Count) PWSTR Sddl,
    _In_ DWORD Count)
{
    BYTE Buffer[2048];
    DWORD Needed = 0;
    LPWSTR String = NULL;

    Sddl[0] = UNICODE_NULL;
    if (!GetUserObjectSecurity(Object, &Info, Buffer, sizeof(Buffer), &Needed) ||
        !ConvertSecurityDescriptorToStringSecurityDescriptorW(Buffer, SDDL_REVISION_1, Info, &String, NULL))
    {
        return FALSE;
    }
    StringCchCopyW(Sddl, Count, String);
    LocalFree(String);
    return TRUE;
}

static
VOID
TestDirectory(VOID)
{
    WCHAR Path[128], Sddl[512];
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Directory;
    NTSTATUS Status;
    DWORD Session = 0;

    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    if (Session == 0)
        StringCchCopyW(Path, ARRAYSIZE(Path), L"\\Windows\\WindowStations");
    else
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"\\Sessions\\%lu\\Windows\\WindowStations", Session);
    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, 0, NULL, NULL);
    Status = NtOpenDirectoryObject(&Directory, READ_CONTROL, &Attributes);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    ok(GetSddl(Directory, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, Sddl, ARRAYSIZE(Sddl)), "Cannot read %ls: %lu\n", Path, GetLastError());
    ok(!wcscmp(Sddl, L"O:BAD:(A;CINPIO;0xf037f;;;WD)(A;CINPIO;0xf037f;;;RC)(A;OIIO;GA;;;WD)(A;OIIO;GA;;;RC)(A;;CCLC;;;BA)(A;;DC;;;WD)(A;;DC;;;RC)"),
       "%ls is secured by %ls\n", Path, Sddl);
    NtClose(Directory);
}

typedef struct _FOREIGN_DESKTOP_PROBE
{
    DWORD ThreadId;
    BOOL GotHandle;
    DWORD Error;
    BOOL Assigned;
    BOOL CreatedWindow;
    BOOL CallerCanCreateWindows;
    WCHAR Name[64];
} FOREIGN_DESKTOP_PROBE, *PFOREIGN_DESKTOP_PROBE;

static
DWORD
WINAPI
ForeignDesktopProbeThread(
    _In_ PVOID Parameter)
{
    PFOREIGN_DESKTOP_PROBE Probe = Parameter;
    HDESK Desktop, Opened;
    HWND Window;

    SetLastError(ERROR_SUCCESS);
    Desktop = GetThreadDesktop(Probe->ThreadId);
    Probe->GotHandle = (Desktop != NULL);
    if (Desktop == NULL)
    {
        Probe->Error = GetLastError();
        return 0;
    }

    if (!GetUserObjectInformationW(Desktop, UOI_NAME, Probe->Name, sizeof(Probe->Name), NULL))
        Probe->Name[0] = UNICODE_NULL;

    Probe->Assigned = SetThreadDesktop(Desktop);
    if (!Probe->Assigned)
        return 0;

    Window = CreateWindowExW(0, L"STATIC", L"ForeignDesktopProbe", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    Probe->CreatedWindow = (Window != NULL);
    if (Window == NULL)
        return 0;

    if (Probe->Name[0] != UNICODE_NULL)
    {
        Opened = OpenDesktopW(Probe->Name, 0, FALSE, DESKTOP_CREATEWINDOW);
        Probe->CallerCanCreateWindows = (Opened != NULL);
        if (Opened != NULL)
            CloseDesktop(Opened);
    }
    DestroyWindow(Window);
    return 0;
}

static
DWORD
FindWinlogonInSession(VOID)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    DWORD Session = 0, ProcessSession, Found = 0;
    HANDLE Snapshot;

    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    if (Process32FirstW(Snapshot, &Entry))
    {
        do
        {
            if (!_wcsicmp(Entry.szExeFile, L"winlogon.exe") &&
                ProcessIdToSessionId(Entry.th32ProcessID, &ProcessSession) &&
                ProcessSession == Session)
            {
                Found = Entry.th32ProcessID;
                break;
            }
        } while (Process32NextW(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);
    return Found;
}

static
VOID
TestForeignThreadDesktop(VOID)
{
    THREADENTRY32 Entry = { sizeof(Entry) };
    FOREIGN_DESKTOP_PROBE Probe;
    HANDLE Snapshot, Thread;
    HDESK Desktop;
    DWORD Winlogon;
    ULONG Threads = 0, Handles = 0, Windows = 0, Denied = 0;

    Desktop = OpenDesktopW(L"Winlogon", 0, FALSE, DESKTOP_CREATEWINDOW);
    if (Desktop != NULL)
    {
        CloseDesktop(Desktop);
        skip("The caller may create windows on the Winlogon desktop\n");
        return;
    }

    Winlogon = FindWinlogonInSession();
    if (Winlogon == 0)
    {
        skip("No winlogon.exe in this session\n");
        return;
    }

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    ok(Snapshot != INVALID_HANDLE_VALUE, "CreateToolhelp32Snapshot failed %lu\n", GetLastError());
    if (Snapshot == INVALID_HANDLE_VALUE)
        return;

    if (Thread32First(Snapshot, &Entry))
    {
        do
        {
            if (Entry.th32OwnerProcessID != Winlogon)
                continue;

            ZeroMemory(&Probe, sizeof(Probe));
            Probe.ThreadId = Entry.th32ThreadID;
            Thread = CreateThread(NULL, 0, ForeignDesktopProbeThread, &Probe, 0, NULL);
            ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
            if (Thread == NULL)
                break;
            WaitForSingleObject(Thread, INFINITE);
            CloseHandle(Thread);

            Threads++;
            Handles += Probe.GotHandle;
            Windows += Probe.CreatedWindow;
            Denied += (!Probe.GotHandle && Probe.Error == ERROR_ACCESS_DENIED);
            trace("winlogon thread %lu: handle %d, error %lu, desktop '%ls', assigned %d, window %d\n",
                  Probe.ThreadId, Probe.GotHandle, Probe.Error, Probe.Name, Probe.Assigned, Probe.CreatedWindow);
            ok(!Probe.CreatedWindow || Probe.CallerCanCreateWindows,
               "A window was created on desktop '%ls' of winlogon thread %lu without DESKTOP_CREATEWINDOW access\n",
               Probe.Name, Probe.ThreadId);
        } while (Thread32Next(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);

    trace("%lu winlogon threads, %lu desktop handles, %lu windows\n", Threads, Handles, Windows);
    ok(Threads != 0, "No thread of winlogon.exe %lu was enumerated\n", Winlogon);
    ok(Denied != 0, "GetThreadDesktop refused no desktop of winlogon.exe %lu with ERROR_ACCESS_DENIED\n", Winlogon);
}

static
VOID
RunThreadDesktopChild(
    _In_ HANDLE Ready,
    _In_ HANDLE Done)
{
    HWND Window;

    Window = CreateWindowExW(0, L"STATIC", L"ThreadDesktopChild", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    SetEvent(Ready);
    WaitForSingleObject(Done, INFINITE);
    if (Window != NULL)
        DestroyWindow(Window);
}

static
VOID
TestThreadDesktopWithoutHandle(VOID)
{
    static const WCHAR Name[] = L"LiberNTThreadDesk";
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    HANDLE Ready, Done, Waits[2];
    HDESK Desktop, ThreadDesktop;
    DWORD Wait;
    BOOL Created;

    Desktop = CreateDesktopW(Name, NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Desktop != NULL, "CreateDesktopW failed %lu\n", GetLastError());
    if (Desktop == NULL)
        return;

    Ready = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    Done = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    ok(Ready != NULL && Done != NULL, "CreateEventW failed %lu\n", GetLastError());
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" WindowStationSecurity threaddesk %Iu %Iu",
                     Path, (ULONG_PTR)Ready, (ULONG_PTR)Done);
    Startup.lpDesktop = (PWSTR)Name;
    Created = Ready != NULL && Done != NULL &&
              CreateProcessW(Path, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Info);
    ok(Created, "CreateProcessW failed %lu\n", GetLastError());
    if (Created)
    {
        Waits[0] = Ready;
        Waits[1] = Info.hProcess;
        Wait = WaitForMultipleObjects(ARRAYSIZE(Waits), Waits, FALSE, INFINITE);
        ok(Wait == WAIT_OBJECT_0, "The child on desktop %ls did not start (%lu)\n", Name, Wait);
        if (Wait == WAIT_OBJECT_0)
        {
            ThreadDesktop = GetThreadDesktop(Info.dwThreadId);
            ok(ThreadDesktop == Desktop, "GetThreadDesktop returned %p, not the caller's handle %p\n", ThreadDesktop, Desktop);
        }
        CloseDesktop(Desktop);
        Desktop = NULL;

        if (Wait == WAIT_OBJECT_0)
        {
            SetLastError(0xdeadbeef);
            ThreadDesktop = GetThreadDesktop(Info.dwThreadId);
            ok(ThreadDesktop == NULL, "GetThreadDesktop opened desktop %ls for a caller without a handle to it\n", Name);
            ok(GetLastError() == ERROR_ACCESS_DENIED, "GetThreadDesktop failed with %lu\n", GetLastError());
            if (ThreadDesktop != NULL)
                CloseDesktop(ThreadDesktop);
        }

        SetEvent(Done);
        WaitForSingleObject(Info.hProcess, INFINITE);
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
    if (Desktop != NULL)
        CloseDesktop(Desktop);
    if (Ready != NULL)
        CloseHandle(Ready);
    if (Done != NULL)
        CloseHandle(Done);
}

static
VOID
TestTypeMapping(
    _In_ HANDLE Object,
    _In_ PCWSTR Type,
    _In_ ACCESS_MASK Read,
    _In_ ACCESS_MASK Write,
    _In_ ACCESS_MASK Execute,
    _In_ ACCESS_MASK All)
{
    ULONGLONG Buffer[128];
    POBJECT_TYPE_INFORMATION Info = (POBJECT_TYPE_INFORMATION)Buffer;
    ULONG Length = 0;
    NTSTATUS Status;

    Status = NtQueryObject(Object, ObjectTypeInformation, Info, sizeof(Buffer), &Length);
    ok(NT_SUCCESS(Status), "NtQueryObject on the %ls failed 0x%lx\n", Type, Status);
    if (!NT_SUCCESS(Status))
        return;
    ok(Info->GenericMapping.GenericRead == Read, "The %ls maps GENERIC_READ to 0x%lx\n", Type, Info->GenericMapping.GenericRead);
    ok(Info->GenericMapping.GenericWrite == Write, "The %ls maps GENERIC_WRITE to 0x%lx\n", Type, Info->GenericMapping.GenericWrite);
    ok(Info->GenericMapping.GenericExecute == Execute, "The %ls maps GENERIC_EXECUTE to 0x%lx\n", Type, Info->GenericMapping.GenericExecute);
    ok(Info->GenericMapping.GenericAll == All, "The %ls maps GENERIC_ALL to 0x%lx\n", Type, Info->GenericMapping.GenericAll);
    ok(Info->ValidAccessMask == All, "The %ls has the valid access mask 0x%lx\n", Type, Info->ValidAccessMask);
}

static
VOID
TestExplicitDescriptor(
    _In_ HWINSTA Previous)
{
    SECURITY_ATTRIBUTES WinStaAttributes = { sizeof(WinStaAttributes), NULL, FALSE };
    SECURITY_ATTRIBUTES DesktopAttributes = { sizeof(DesktopAttributes), NULL, FALSE };
    PSECURITY_DESCRIPTOR WinStaDescriptor = NULL, DesktopDescriptor = NULL, Replacement = NULL;
    SECURITY_INFORMATION Info = DACL_SECURITY_INFORMATION;
    WCHAR Sddl[512];
    HWINSTA WinSta;
    HDESK Desktop;

    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;0xf037f;;;WD)", SDDL_REVISION_1, &WinStaDescriptor, NULL),
       "Cannot build the window station descriptor: %lu\n", GetLastError());
    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;0xf01ff;;;WD)", SDDL_REVISION_1, &DesktopDescriptor, NULL),
       "Cannot build the desktop descriptor: %lu\n", GetLastError());
    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;0xf037f;;;WD)(A;;0xf037f;;;BA)", SDDL_REVISION_1, &Replacement, NULL),
       "Cannot build the replacement descriptor: %lu\n", GetLastError());
    if (WinStaDescriptor == NULL || DesktopDescriptor == NULL || Replacement == NULL)
        return;
    WinStaAttributes.lpSecurityDescriptor = WinStaDescriptor;
    DesktopAttributes.lpSecurityDescriptor = DesktopDescriptor;

    SetLastError(0xdeadbeef);
    WinSta = CreateWindowStationW(L"LiberNTExplicitTest", 0, WINSTA_ALL_ACCESS | READ_CONTROL | WRITE_DAC, &WinStaAttributes);
    ok(WinSta != NULL, "CreateWindowStationW with a descriptor failed %lu\n", GetLastError());
    if (WinSta != NULL)
    {
        ok(GetSddl(WinSta, DACL_SECURITY_INFORMATION, Sddl, ARRAYSIZE(Sddl)), "Cannot read the window station's DACL: %lu\n", GetLastError());
        ok(!wcscmp(Sddl, L"D:(A;;0xf037f;;;WD)"), "A window station created with a descriptor has %ls\n", Sddl);
        SetLastError(0xdeadbeef);
        ok(SetUserObjectSecurity(WinSta, &Info, Replacement), "SetUserObjectSecurity failed %lu\n", GetLastError());
        ok(GetSddl(WinSta, DACL_SECURITY_INFORMATION, Sddl, ARRAYSIZE(Sddl)), "Cannot read the replaced DACL: %lu\n", GetLastError());
        ok(!wcscmp(Sddl, L"D:(A;;0xf037f;;;WD)(A;;0xf037f;;;BA)"), "SetUserObjectSecurity left %ls\n", Sddl);
        SetLastError(0xdeadbeef);
        ok(!SetUserObjectSecurity(NULL, &Info, Replacement) && GetLastError() == ERROR_INVALID_HANDLE,
           "SetUserObjectSecurity without a handle: %lu\n", GetLastError());
        ok(SetProcessWindowStation(WinSta), "SetProcessWindowStation failed %lu\n", GetLastError());
        SetLastError(0xdeadbeef);
        Desktop = CreateDesktopW(L"LiberNTExplicitDesk", NULL, NULL, 0, GENERIC_ALL, &DesktopAttributes);
        ok(Desktop != NULL, "CreateDesktopW with a descriptor failed %lu\n", GetLastError());
        if (Desktop != NULL)
        {
            ok(GetSddl(Desktop, DACL_SECURITY_INFORMATION, Sddl, ARRAYSIZE(Sddl)), "Cannot read the desktop's DACL: %lu\n", GetLastError());
            ok(!wcscmp(Sddl, L"D:(A;;CCDCLCSWRPWPDTLOCRSDRCWDWO;;;WD)"), "A desktop created with a descriptor has %ls\n", Sddl);
            CloseDesktop(Desktop);
        }
        SetProcessWindowStation(Previous);
        CloseWindowStation(WinSta);
    }

    LocalFree(Replacement);
    LocalFree(DesktopDescriptor);
    LocalFree(WinStaDescriptor);
}

START_TEST(WindowStationSecurity)
{
    HWINSTA WinSta, Previous = GetProcessWindowStation();
    WCHAR Sddl[512];
    HDESK Desktop;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 5 && !strcmp(Arguments[2], "threaddesk"))
    {
        RunThreadDesktopChild((HANDLE)(ULONG_PTR)_strtoui64(Arguments[3], NULL, 10),
                              (HANDLE)(ULONG_PTR)_strtoui64(Arguments[4], NULL, 10));
        return;
    }

    TestDirectory();

    WinSta = CreateWindowStationW(L"LiberNTSecurityTest", 0, WINSTA_ALL_ACCESS | READ_CONTROL, NULL);
    ok(WinSta != NULL, "CreateWindowStationW failed %lu\n", GetLastError());
    if (WinSta != NULL)
    {
        ok(GetSddl(WinSta, DACL_SECURITY_INFORMATION, Sddl, ARRAYSIZE(Sddl)), "Cannot read the window station's DACL: %lu\n", GetLastError());
        ok(!wcscmp(Sddl, L"D:(A;;0xf037f;;;WD)(A;;0xf037f;;;RC)(A;OIIO;GA;;;WD)(A;OIIO;GA;;;RC)"), "A window station created without a descriptor has %ls\n", Sddl);
        TestTypeMapping(WinSta, L"window station", 0x20303, 0x2001c, 0x20060, 0xf037f);
        ok(SetProcessWindowStation(WinSta), "SetProcessWindowStation failed %lu\n", GetLastError());
        Desktop = CreateDesktopW(L"LiberNTSecurityDesk", NULL, NULL, 0, GENERIC_ALL, NULL);
        ok(Desktop != NULL, "CreateDesktopW failed %lu\n", GetLastError());
        if (Desktop != NULL)
        {
            TestTypeMapping(Desktop, L"desktop", 0x20041, 0x200be, 0x20100, 0xf01ff);
            ok(GetSddl(Desktop, DACL_SECURITY_INFORMATION, Sddl, ARRAYSIZE(Sddl)), "Cannot read the desktop's DACL: %lu\n", GetLastError());
            ok(!wcscmp(Sddl, L"D:(A;;CCDCLCSWRPWPDTLOCRSDRCWDWO;;;WD)(A;;CCDCLCSWRPWPDTLOCRSDRCWDWO;;;RC)"), "Its desktop has %ls\n", Sddl);
            CloseDesktop(Desktop);
        }
        SetProcessWindowStation(Previous);
        CloseWindowStation(WinSta);
    }

    SetLastError(0xdeadbeef);
    Desktop = OpenDesktopW(L"Winlogon", 0, FALSE, MAXIMUM_ALLOWED);
    ok(Desktop == NULL && GetLastError() == ERROR_ACCESS_DENIED, "The Winlogon desktop opened (%p, %lu)\n", Desktop, GetLastError());
    if (Desktop != NULL)
        CloseDesktop(Desktop);

    TestExplicitDescriptor(Previous);
    TestForeignThreadDesktop();
    TestThreadDesktopWithoutHandle();
}
