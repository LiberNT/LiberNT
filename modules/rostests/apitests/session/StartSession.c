/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Start an extra session through the session manager and check it stays off the console
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <cfgmgr32.h>
#include <swdevice.h>
#include <ntsecapi.h>
#include <stdio.h>
#include <ndk/ntndk.h>
#include <sm/smmsg.h>
#include "child_report.h"

#define CHILD_REPORT L"\\Temp\\session_child.txt"

typedef struct _STARTED_SESSION
{
    ULONG Id;
    DWORD CsrssPid;
    DWORD ChildPid;
    WCHAR ReportPath[MAX_PATH];
} STARTED_SESSION;

static BOOL SessionSeesRemoteAdapter(void)
{
    DISPLAY_DEVICEW device = { sizeof(device) };
    DWORD index;
    for (index = 0; EnumDisplayDevicesW(NULL, index, &device, 0); index++)
    {
        if (wcsstr(device.DeviceString, L"Remote Display")) return TRUE;
        device.cb = sizeof(device);
    }
    return FALSE;
}

static BOOL ReadReport(PCWSTR name, WCHAR *text, DWORD count)
{
    WCHAR path[MAX_PATH];
    HANDLE file;
    DWORD read = 0;
    GetWindowsDirectoryW(path, MAX_PATH);
    lstrcatW(path, name);
    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    ReadFile(file, text, (count - 1) * sizeof(WCHAR), &read, NULL);
    CloseHandle(file);
    text[read / sizeof(WCHAR)] = 0;
    return read != 0;
}

static BOOL ReadChildReport(WCHAR *text, DWORD count)
{
    return ReadReport(CHILD_REPORT, text, count);
}

static VOID DeleteReport(PCWSTR name)
{
    WCHAR path[MAX_PATH];
    GetWindowsDirectoryW(path, MAX_PATH);
    lstrcatW(path, name);
    DeleteFileW(path);
}

static BOOL ReadSessionChildReport(const STARTED_SESSION *session, SESSION_CHILD_REPORT *report)
{
    HANDLE file;
    DWORD read;
    BOOL success;

    file = CreateFileW(session->ReportPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    success = ReadFile(file, report, sizeof(*report), &read, NULL);
    CloseHandle(file);
    return success && read == sizeof(*report) && report->SessionId == session->Id &&
           report->ProcessId == session->ChildPid;
}

static BOOL WaitForChildReport(const STARTED_SESSION *session, DWORD previous, SESSION_CHILD_REPORT *report)
{
    DWORD wait;

    for (wait = 0; wait < 100; ++wait)
    {
        if (ReadSessionChildReport(session, report) && report->Sequence > previous)
            return TRUE;
        Sleep(100);
    }
    return FALSE;
}

static void CheckChildReport(const SESSION_CHILD_REPORT *report, ULONG console)
{
    ok(report->ConsoleId == console, "session %lu saw console %lu\n", report->SessionId, report->ConsoleId);
    ok(report->DeviceCount == 1 && report->RemoteCount == 1,
       "session %lu sees %lu display devices, %lu remote\n", report->SessionId, report->DeviceCount, report->RemoteCount);
    ok(report->DeviceKey[0] != 0, "session %lu has no remote display key\n", report->SessionId);
    ok(report->DesktopReady, "session %lu could not select its desktop, error %lu\n",
       report->SessionId, report->DesktopError);
    ok(report->ScreenReady, "session %lu could not obtain a screen DC\n", report->SessionId);
    ok(report->ModeWidth > 0 && report->Width == (int)report->ModeWidth && report->Height == (int)report->ModeHeight,
       "session %lu has screen %dx%d and display mode %lux%lu\n", report->SessionId,
       report->Width, report->Height, report->ModeWidth, report->ModeHeight);
}

static DWORD SessionProcessId(ULONG sessionId, PCWSTR image)
{
    PSYSTEM_PROCESS_INFORMATION processes, process;
    ULONG size = 0x100000;
    DWORD pid = 0;
    NTSTATUS status;
    for (;;)
    {
        processes = HeapAlloc(GetProcessHeap(), 0, size);
        if (!processes) return 0;
        status = NtQuerySystemInformation(SystemProcessInformation, processes, size, NULL);
        if (status != STATUS_INFO_LENGTH_MISMATCH) break;
        HeapFree(GetProcessHeap(), 0, processes);
        size *= 2;
    }
    for (process = processes; NT_SUCCESS(status); process = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)process + process->NextEntryOffset))
    {
        if (process->SessionId == sessionId && process->ImageName.Buffer &&
            process->ImageName.Length == lstrlenW(image) * sizeof(WCHAR) &&
            !_wcsnicmp(process->ImageName.Buffer, image, lstrlenW(image)))
        {
            pid = HandleToUlong(process->UniqueProcessId);
            break;
        }
        if (!process->NextEntryOffset) break;
    }
    HeapFree(GetProcessHeap(), 0, processes);
    return pid;
}

static ULONG ProcessesInSession(ULONG sessionId, BOOL exited)
{
    PSYSTEM_PROCESS_INFORMATION processes, process;
    ULONG size = 0x100000, live = 0;
    NTSTATUS status;
    for (;;)
    {
        processes = HeapAlloc(GetProcessHeap(), 0, size);
        if (!processes) return MAXULONG;
        status = NtQuerySystemInformation(SystemProcessInformation, processes, size, NULL);
        if (status != STATUS_INFO_LENGTH_MISMATCH) break;
        HeapFree(GetProcessHeap(), 0, processes);
        size *= 2;
    }
    if (!NT_SUCCESS(status))
    {
        HeapFree(GetProcessHeap(), 0, processes);
        return MAXULONG;
    }
    for (process = processes; ; process = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)process + process->NextEntryOffset))
    {
        if (process->UniqueProcessId && process->SessionId == sessionId)
        {
            HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                        HandleToUlong(process->UniqueProcessId));
            DWORD code = STILL_ACTIVE;
            if (exited || !handle || (GetExitCodeProcess(handle, &code) && code == STILL_ACTIVE))
            {
                trace("session %lu still has %.*ls (%lu)\n", sessionId, process->ImageName.Length / 2,
                      process->ImageName.Buffer, HandleToUlong(process->UniqueProcessId));
                live++;
            }
            if (handle) CloseHandle(handle);
        }
        if (!process->NextEntryOffset) break;
    }
    HeapFree(GetProcessHeap(), 0, processes);
    return live;
}

static BOOL ProcessObjectGone(DWORD pid, ULONG sessionId)
{
    PROCESS_SESSION_INFORMATION info = { MAXULONG };
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    NTSTATUS status;

    if (!handle) return GetLastError() == ERROR_INVALID_PARAMETER;
    status = NtQueryInformationProcess(handle, ProcessSessionInformation, &info, sizeof(info), NULL);
    CloseHandle(handle);
    return NT_SUCCESS(status) && info.SessionId != sessionId;
}

static BOOL DirectoryHasEntry(PCWSTR directory, ULONG sessionId)
{
    OBJECT_ATTRIBUTES attributes;
    UNICODE_STRING name, entry;
    WCHAR entryName[16];
    ULONG context = 0, length;
    UCHAR buffer[512];
    POBJECT_DIRECTORY_INFORMATION info = (POBJECT_DIRECTORY_INFORMATION)buffer;
    BOOLEAN restart = TRUE, found = FALSE;
    HANDLE handle;
    NTSTATUS status;

    swprintf(entryName, ARRAYSIZE(entryName), L"%lu", sessionId);
    RtlInitUnicodeString(&entry, entryName);
    RtlInitUnicodeString(&name, directory);
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    status = NtOpenDirectoryObject(&handle, DIRECTORY_QUERY, &attributes);
    ok(status == STATUS_SUCCESS, "opening %ls returned 0x%lx\n", directory, status);
    if (!NT_SUCCESS(status)) return FALSE;
    while (!found && NT_SUCCESS(NtQueryDirectoryObject(handle, info, sizeof(buffer), TRUE, restart, &context, &length)))
    {
        restart = FALSE;
        found = RtlEqualUnicodeString(&info->Name, &entry, TRUE);
    }
    NtClose(handle);
    return found;
}

static const char SessionTags[][5] =
{
    "Gla1", "Gla4", "Gla5", "Gla8", "Gh05", "Gh08", "Gh09", "Gh0:", "Gh0@", "Gh?@",
    "GDev", "Gdev", "Gmdv", "Gldv", "Gsem", "Gpff", "Gfnt", "FNTE", "CDD ", "Usts",
    "Usdc", "Ussn", "Ussy", "AtoT", "USTR", "TIMB", "Sect", "File", "FTYP", "DgxA",
    "Ustd", "Desk"
};

static PSYSTEM_POOLTAG_INFORMATION QueryPoolTags(void)
{
    PSYSTEM_POOLTAG_INFORMATION info;
    ULONG length = 1 << 20;

    info = HeapAlloc(GetProcessHeap(), 0, length);
    if (info && !NT_SUCCESS(NtQuerySystemInformation(SystemPoolTagInformation, info, length, NULL)))
    {
        HeapFree(GetProcessHeap(), 0, info);
        info = NULL;
    }
    return info;
}

static PSYSTEM_POOLTAG_INFORMATION PoolTags(void)
{
    PSYSTEM_POOLTAG_INFORMATION info = QueryPoolTags();

    ok(info != NULL, "SystemPoolTagInformation failed\n");
    return info;
}

static LONG PoolBlocks(PSYSTEM_POOLTAG_INFORMATION info, const char *tag)
{
    ULONG i;

    if (!info) return -1;
    for (i = 0; i < info->Count; i++)
    {
        if (!memcmp(info->TagInfo[i].Tag, tag, 4))
            return (LONG)(info->TagInfo[i].PagedAllocs - info->TagInfo[i].PagedFrees +
                          info->TagInfo[i].NonPagedAllocs - info->TagInfo[i].NonPagedFrees);
    }
    return 0;
}

static BOOL SameSessionTags(PSYSTEM_POOLTAG_INFORMATION first, PSYSTEM_POOLTAG_INFORMATION second)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(SessionTags); i++)
    {
        if (PoolBlocks(first, SessionTags[i]) != PoolBlocks(second, SessionTags[i])) return FALSE;
    }
    return TRUE;
}

static LONG SessionTagAllowance(const char *tag)
{
    /* A GDI lookaside list may keep one more freed entry when its depth is raised */
    return memcmp(tag, "Gla", 3) ? 0 : 1;
}

static BOOL SessionTagsReturned(PSYSTEM_POOLTAG_INFORMATION info, PSYSTEM_POOLTAG_INFORMATION expected)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(SessionTags); i++)
    {
        if (PoolBlocks(info, SessionTags[i]) > PoolBlocks(expected, SessionTags[i]) + SessionTagAllowance(SessionTags[i]))
            return FALSE;
    }
    return TRUE;
}

static PSYSTEM_POOLTAG_INFORMATION SettledPoolTags(PSYSTEM_POOLTAG_INFORMATION expected)
{
    PSYSTEM_POOLTAG_INFORMATION info, next;
    ULONG wait, stable = 0;

    info = QueryPoolTags();
    for (wait = 0; wait < 100 && info && (expected || stable < 5); wait++)
    {
        if (expected && SessionTagsReturned(info, expected)) break;
        Sleep(200);
        next = QueryPoolTags();
        if (!next) break;
        stable = SameSessionTags(info, next) ? stable + 1 : 0;
        HeapFree(GetProcessHeap(), 0, info);
        info = next;
    }
    ok(info != NULL, "SystemPoolTagInformation failed\n");
    return info;
}

static void EndProcessById(HANDLE processId)
{
    HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, HandleToUlong(processId));
    if (!process) return;
    TerminateProcess(process, 1);
    CloseHandle(process);
}

typedef struct _ADAPTER_CALL
{
    HANDLE Ready;
    LONG References;
    HRESULT Result;
    WCHAR Instance[MAX_DEVICE_ID_LEN];
} ADAPTER_CALL;

static VOID ReleaseAdapterCall(ADAPTER_CALL *call)
{
    if (InterlockedDecrement(&call->References) != 0)
        return;
    CloseHandle(call->Ready);
    HeapFree(GetProcessHeap(), 0, call);
}

static VOID WINAPI AdapterCallCreated(HSWDEVICE device, HRESULT result, PVOID context, PCWSTR instance)
{
    ADAPTER_CALL *call = context;

    trace("adapter %ls: 0x%08lx\n", instance ? instance : L"", result);
    call->Result = result;
    if (SUCCEEDED(result) && instance) lstrcpynW(call->Instance, instance, ARRAYSIZE(call->Instance));
    SetEvent(call->Ready);
    ReleaseAdapterCall(call);
}

static BOOL InstanceStarted(PCWSTR instance)
{
    ULONG status = 0, problem = 0;
    DEVINST node;
    return instance[0] &&
           CM_Locate_DevNodeW(&node, (DEVINSTID_W)instance, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS &&
           CM_Get_DevNode_Status(&status, &problem, node, 0) == CR_SUCCESS && (status & DN_STARTED);
}

static HSWDEVICE CreateNewSessionAdapter(PCWSTR instance)
{
    static const WCHAR hardwareIds[] = L"RdpVdd_RemoteDisplay\0";
    SW_DEVICE_CREATE_INFO info = { sizeof(info) };
    HSWDEVICE adapter = NULL;
    ADAPTER_CALL *call;
    BOOL ready, started = FALSE;
    ULONG wait;
    HRESULT hr;

    call = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*call));
    ok(call != NULL, "could not allocate the adapter call for %ls\n", instance);
    if (call == NULL)
        return NULL;
    call->Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(call->Ready != NULL, "CreateEvent failed, error %lu\n", GetLastError());
    if (call->Ready == NULL)
    {
        HeapFree(GetProcessHeap(), 0, call);
        return NULL;
    }
    call->References = 2;
    info.pszInstanceId = instance;
    info.pszzHardwareIds = hardwareIds;
    info.pszzCompatibleIds = hardwareIds;
    info.CapabilityFlags = SWDeviceCapabilitiesRemovable | SWDeviceCapabilitiesSilentInstall |
                           SWDeviceCapabilitiesDriverRequired;
    info.pszDeviceDescription = L"LiberNT Remote Display Adapter";
    hr = SwDeviceCreate(L"RemoteDisplayEnum", L"HTREE\\ROOT\\0", &info, 0, NULL, AdapterCallCreated, call, &adapter);
    ok(hr == S_OK, "SwDeviceCreate(%ls) returned 0x%08lx\n", instance, hr);
    if (FAILED(hr))
    {
        call->References = 1;
        ReleaseAdapterCall(call);
        return NULL;
    }
    wait = WaitForSingleObject(call->Ready, 15000);
    ok(wait == WAIT_OBJECT_0, "%ls was not created, wait %lu\n", instance, wait);
    ready = wait == WAIT_OBJECT_0 && SUCCEEDED(call->Result);
    if (wait == WAIT_OBJECT_0)
        ok(ready, "%ls failed with 0x%08lx\n", instance, call->Result);
    if (ready)
    {
        for (wait = 0; wait < 150 && !InstanceStarted(call->Instance); wait++) Sleep(100);
        started = InstanceStarted(call->Instance);
        ok(started, "%ls (%ls) did not start\n", instance, call->Instance);
    }
    ReleaseAdapterCall(call);
    if (!started)
    {
        SwDeviceClose(adapter);
        return NULL;
    }
    return adapter;
}

static BOOL StartExtraSession(HANDLE port, ULONG ownSession, STARTED_SESSION *session)
{
    WCHAR path[MAX_PATH], *name;
    WCHAR nonce[SESSION_REPORT_NONCE_LENGTH + 1];
    WCHAR commandLine[ARRAYSIZE(((PSM_START_CSR_MSG)0)->Buffer) + 1];
    ULONG random[4];
    UNICODE_STRING command;
    HANDLE csrss = NULL, initial = NULL;
    ULONG id = MAXULONG;
    DWORD length, observedChildPid;
    int commandLength;
    NTSTATUS status;

    length = GetModuleFileNameW(NULL, path, ARRAYSIZE(path));
    if (!length || length >= ARRAYSIZE(path) || !(name = wcsrchr(path, L'\\')) ||
        ARRAYSIZE(path) - (name + 1 - path) < ARRAYSIZE(L"session_child.exe"))
    {
        ok(0, "could not find session_child.exe next to the test\n");
        return FALSE;
    }

    lstrcpyW(name + 1, L"session_child.exe");
    if (!RtlGenRandom(random, sizeof(random)))
    {
        ok(0, "could not generate a report nonce\n");
        return FALSE;
    }
    _snwprintf(nonce, ARRAYSIZE(nonce), L"%08lx%08lx%08lx%08lx", random[0], random[1], random[2], random[3]);
    if (!ChildReportPath(session->ReportPath, nonce))
    {
        ok(0, "could not build the child report path\n");
        session->ReportPath[0] = 0;
        return FALSE;
    }

    commandLength = _snwprintf(commandLine, ARRAYSIZE(commandLine), L"%ls %ls", path, nonce);
    if (commandLength < 0 || (UINT)commandLength >= ARRAYSIZE(commandLine))
    {
        ok(0, "the child command exceeds the SMSS command buffer\n");
        return FALSE;
    }
    RtlInitUnicodeString(&command, commandLine);
    status = SmStartCsr(port, &id, &command, &csrss, &initial);
    ok(status == STATUS_SUCCESS, "SmStartCsr returned 0x%lx\n", status);
    if (status != STATUS_SUCCESS) return FALSE;
    ok(id != 0 && id != ownSession && id != MAXULONG, "the new session is %lu\n", id);
    if (id == 0 || id == ownSession || id == MAXULONG) return FALSE;

    session->Id = id;
    session->CsrssPid = SessionProcessId(id, L"csrss.exe");
    session->ChildPid = HandleToUlong(initial);
    ok(session->CsrssPid != 0 && session->CsrssPid == HandleToUlong(csrss),
       "session %lu has csrss PID %lu, returned %lu\n", id, session->CsrssPid, HandleToUlong(csrss));
    ok(session->ChildPid != 0 && session->ChildPid != session->CsrssPid,
       "session %lu returned child PID %lu\n", id, session->ChildPid);
    if (!session->ChildPid || session->ChildPid == session->CsrssPid) return FALSE;

    observedChildPid = SessionProcessId(id, L"session_child.exe");
    ok(observedChildPid == session->ChildPid,
       "session %lu has child PID %lu, returned %lu\n", id, observedChildPid, session->ChildPid);
    return observedChildPid == session->ChildPid;
}

static BOOL FinishStoppedSession(HANDLE port, STARTED_SESSION *session, NTSTATUS status)
{
    ULONG sessionId = session->Id, wait;

    ok(status == STATUS_SUCCESS, "SmStopCsr returned 0x%lx\n", status);
    if (status != STATUS_SUCCESS)
    {
        EndProcessById(ULongToHandle(session->ChildPid));
        EndProcessById(ULongToHandle(session->CsrssPid));
        if (session->ReportPath[0]) DeleteFileW(session->ReportPath);
        session->Id = MAXULONG;
        return FALSE;
    }
    session->Id = MAXULONG;

    ok(ProcessesInSession(sessionId, FALSE) == 0, "%lu processes outlived session %lu\n",
       ProcessesInSession(sessionId, FALSE), sessionId);
    for (wait = 0; wait < 100 && ProcessesInSession(sessionId, TRUE) != 0; wait++) Sleep(100);
    ok(ProcessesInSession(sessionId, TRUE) == 0, "%lu exited processes of session %lu were never deleted\n",
       ProcessesInSession(sessionId, TRUE), sessionId);
    if (session->CsrssPid)
    {
        for (wait = 0; wait < 100 && !ProcessObjectGone(session->CsrssPid, sessionId); wait++) Sleep(100);
        ok(ProcessObjectGone(session->CsrssPid, sessionId), "the csrss of session %lu (%lu) was never deleted\n",
           sessionId, session->CsrssPid);
    }
    ok(!DirectoryHasEntry(L"\\Sessions", sessionId), "the object directory of session %lu outlived it\n", sessionId);
    ok(!DirectoryHasEntry(L"\\Sessions\\BNOLINKS", sessionId), "the BNOLINKS entry of session %lu outlived it\n",
       sessionId);
    status = SmStopCsr(port, sessionId);
    ok(status == STATUS_INVALID_PARAMETER, "stopping session %lu again returned 0x%lx\n", sessionId, status);
    if (session->ReportPath[0]) DeleteFileW(session->ReportPath);
    return TRUE;
}

static BOOL StopExtraSession(HANDLE port, STARTED_SESSION *session)
{
    if (session->Id == MAXULONG) return FALSE;
    return FinishStoppedSession(port, session, SmStopCsr(port, session->Id));
}

static void RunSession(HANDLE port, ULONG ownSession, ULONG *previous)
{
    STARTED_SESSION session = { MAXULONG };
    SESSION_CHILD_REPORT report;
    BOOL ready;
    ULONG processes;

    if (StartExtraSession(port, ownSession, &session))
    {
        ok(session.Id != *previous, "the previous session %lu was reused\n", *previous);
        ready = WaitForChildReport(&session, 0, &report);
        ok(ready, "the child in session %lu wrote no report\n", session.Id);
        if (ready) CheckChildReport(&report, ownSession);
        processes = ProcessesInSession(session.Id, FALSE);
        ok(processes >= 2 && processes != MAXULONG, "the new session has %lu processes\n", processes);
        ok(DirectoryHasEntry(L"\\Sessions", session.Id), "session %lu has no object directory\n", session.Id);
        ok(DirectoryHasEntry(L"\\Sessions\\BNOLINKS", session.Id), "session %lu has no BNOLINKS entry\n", session.Id);
        *previous = session.Id;
    }
    StopExtraSession(port, &session);
}

static void RunConcurrentSessions(HANDLE port, ULONG ownSession, HSWDEVICE *firstAdapter)
{
    STARTED_SESSION first = { MAXULONG }, second = { MAXULONG };
    SESSION_CHILD_REPORT firstReport, secondReport, survivingReport;
    HSWDEVICE secondAdapter = NULL;
    BOOL ready;

    if (!StartExtraSession(port, ownSession, &first)) goto cleanup;
    ready = WaitForChildReport(&first, 0, &firstReport);
    ok(ready, "the first concurrent session %lu wrote no report\n", first.Id);
    if (!ready) goto cleanup;
    CheckChildReport(&firstReport, ownSession);

    secondAdapter = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession_2");
    if (!secondAdapter || !StartExtraSession(port, ownSession, &second)) goto cleanup;
    ok(first.Id != second.Id && first.CsrssPid != second.CsrssPid && first.ChildPid != second.ChildPid,
       "sessions %lu and %lu did not have distinct process sets\n", first.Id, second.Id);
    if (first.Id == second.Id)
    {
        second.Id = MAXULONG;
        goto cleanup;
    }

    ready = WaitForChildReport(&second, 0, &secondReport);
    ok(ready, "the second concurrent session %lu wrote no report\n", second.Id);
    if (!ready) goto cleanup;
    CheckChildReport(&secondReport, ownSession);

    ready = WaitForChildReport(&first, firstReport.Sequence, &survivingReport);
    ok(ready, "session %lu stopped responding while session %lu was live\n", first.Id, second.Id);
    if (!ready) goto cleanup;
    CheckChildReport(&survivingReport, ownSession);
    ok(lstrcmpiW(firstReport.DeviceKey, survivingReport.DeviceKey) == 0,
       "session %lu changed displays from %ls to %ls\n", first.Id, firstReport.DeviceKey, survivingReport.DeviceKey);
    ok(lstrcmpiW(survivingReport.DeviceKey, secondReport.DeviceKey) != 0,
       "sessions %lu and %lu share display %ls\n", first.Id, second.Id, survivingReport.DeviceKey);

    if (!StopExtraSession(port, &first)) goto cleanup;
    SwDeviceClose(*firstAdapter);
    *firstAdapter = NULL;

    ready = WaitForChildReport(&second, secondReport.Sequence, &survivingReport);
    ok(ready, "session %lu provided no report after the other session stopped\n", second.Id);
    if (!ready) goto cleanup;
    ready = WaitForChildReport(&second, survivingReport.Sequence, &survivingReport);
    ok(ready, "session %lu stopped responding after the other session and its adapter were removed\n", second.Id);
    if (!ready) goto cleanup;
    CheckChildReport(&survivingReport, ownSession);
    ok(lstrcmpiW(survivingReport.DeviceKey, secondReport.DeviceKey) == 0,
       "session %lu changed displays from %ls to %ls\n", second.Id, secondReport.DeviceKey, survivingReport.DeviceKey);

cleanup:
    StopExtraSession(port, &second);
    StopExtraSession(port, &first);
    if (secondAdapter) SwDeviceClose(secondAdapter);
}

START_TEST(StartSession)
{
    HSWDEVICE adapter = NULL;
    HANDLE port = NULL;
    ULONG previous = MAXULONG, i;
    PSYSTEM_POOLTAG_INFORMATION before, between, after;
    LONG messageLists, gdiLists;
    DWORD ownSession = 0, console;
    NTSTATUS status;

    ProcessIdToSessionId(GetCurrentProcessId(), &ownSession);
    console = WTSGetActiveConsoleSessionId();
    ok(console == ownSession, "the test runs in session %lu, the console is %lu\n", ownSession, console);

    adapter = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession");
    if (adapter == NULL)
        return;
    ok(!SessionSeesRemoteAdapter(), "the console session took the adapter meant for a new session\n");

    status = SmConnectToSm(NULL, NULL, 0, &port);
    ok(status == STATUS_SUCCESS, "SmConnectToSm returned 0x%lx\n", status);
    if (NT_SUCCESS(status))
    {
        status = SmStopCsr(port, 0);
        ok(status == STATUS_INVALID_PARAMETER, "stopping session 0 returned 0x%lx\n", status);
        RunSession(port, ownSession, &previous);
        HeapFree(GetProcessHeap(), 0, SettledPoolTags(NULL));
        before = PoolTags();
        messageLists = PoolBlocks(before, "UMSG");
        gdiLists = PoolBlocks(before, "Ghtb");
        ok(messageLists > 0 && gdiLists > 0, "the console's win32k holds %ld UMSG and %ld Ghtb blocks\n",
           messageLists, gdiLists);
        RunSession(port, ownSession, &previous);
        between = SettledPoolTags(NULL);
        RunSession(port, ownSession, &previous);
        after = SettledPoolTags(between);
        ok(PoolBlocks(after, "UMSG") <= messageLists, "UMSG went from %ld to %ld blocks across two sessions\n",
           messageLists, PoolBlocks(after, "UMSG"));
        ok(PoolBlocks(after, "Ghtb") <= gdiLists, "Ghtb went from %ld to %ld blocks across two sessions\n",
           gdiLists, PoolBlocks(after, "Ghtb"));
        ok(PoolBlocks(between, "Gla1") > 0 && PoolBlocks(between, "Gh0@") > 0,
           "the console's win32k holds %ld Gla1 and %ld Gh0@ blocks\n",
           PoolBlocks(between, "Gla1"), PoolBlocks(between, "Gh0@"));
        if (!SessionTagsReturned(after, between))
        {
            /* Another session may load a shared object such as a font face meanwhile; only growth that repeats is a leak */
            for (i = 0; i < ARRAYSIZE(SessionTags); i++)
            {
                if (PoolBlocks(after, SessionTags[i]) > PoolBlocks(between, SessionTags[i]) + SessionTagAllowance(SessionTags[i]))
                    trace("%s went from %ld to %ld blocks across a session; confirming with another session\n",
                          SessionTags[i], PoolBlocks(between, SessionTags[i]), PoolBlocks(after, SessionTags[i]));
            }
            HeapFree(GetProcessHeap(), 0, between);
            HeapFree(GetProcessHeap(), 0, after);
            between = SettledPoolTags(NULL);
            RunSession(port, ownSession, &previous);
            after = SettledPoolTags(between);
        }
        for (i = 0; i < ARRAYSIZE(SessionTags); i++)
        {
            ok(PoolBlocks(after, SessionTags[i]) <= PoolBlocks(between, SessionTags[i]) + SessionTagAllowance(SessionTags[i]),
               "%s went from %ld to %ld blocks across a session\n", SessionTags[i],
               PoolBlocks(between, SessionTags[i]), PoolBlocks(after, SessionTags[i]));
        }
        HeapFree(GetProcessHeap(), 0, before);
        HeapFree(GetProcessHeap(), 0, between);
        HeapFree(GetProcessHeap(), 0, after);
        RunConcurrentSessions(port, ownSession, &adapter);
        NtClose(port);
    }
    ok(WTSGetActiveConsoleSessionId() == console, "the console moved to session %lu\n", WTSGetActiveConsoleSessionId());
    ok(!SessionSeesRemoteAdapter(), "the console session sees the new session's adapter\n");
    ok(ProcessesInSession(ownSession, FALSE) > 0, "the console session lost its processes\n");
    if (adapter) SwDeviceClose(adapter);
}

static ULONG StartChildSession(HANDLE port, HANDLE *csrss, HANDLE *initial, int *devices, int *remote)
{
    WCHAR commandLine[MAX_PATH], report[1024];
    UNICODE_STRING command;
    ULONG sessionId = MAXULONG, childSession = MAXULONG, childConsole = MAXULONG, wait;
    NTSTATUS status;

    *devices = *remote = -1;
    DeleteReport(CHILD_REPORT);
    GetModuleFileNameW(NULL, commandLine, MAX_PATH);
    lstrcpyW(wcsrchr(commandLine, L'\\') + 1, L"session_child.exe");
    RtlInitUnicodeString(&command, commandLine);
    status = SmStartCsr(port, &sessionId, &command, csrss, initial);
    ok(status == STATUS_SUCCESS, "SmStartCsr returned 0x%lx\n", status);
    if (!NT_SUCCESS(status))
        return MAXULONG;
    for (wait = 0; wait < 300 && !ReadChildReport(report, ARRAYSIZE(report)); wait++) Sleep(100);
    ok(ReadChildReport(report, ARRAYSIZE(report)), "the child in session %lu wrote no report\n", sessionId);
    swscanf(report, L"session %lu console %lu devices %d remote %d", &childSession, &childConsole, devices, remote);
    return sessionId;
}

static VOID StopChildSession(HANDLE port, ULONG sessionId, HANDLE csrss, HANDLE initial)
{
    NTSTATUS status = SmStopCsr(port, sessionId);

    ok(status == STATUS_SUCCESS, "SmStopCsr(%lu) returned 0x%lx\n", sessionId, status);
    if (!NT_SUCCESS(status))
    {
        EndProcessById(initial);
        EndProcessById(csrss);
    }
}

START_TEST(NewSessionAdapter)
{
    HSWDEVICE first, second;
    HANDLE port = NULL, again, csrss, initial, nextCsrss, nextInitial;
    WCHAR report[1024];
    ULONG session, next, childSession = MAXULONG, childConsole = MAXULONG, wait;
    int devices, remote;
    NTSTATUS status;

    again = CreateEventW(NULL, TRUE, FALSE, L"Global\\SessionChildAgain");
    ok(again != NULL, "CreateEvent failed: %lu\n", GetLastError());
    first = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession_901");
    status = SmConnectToSm(NULL, NULL, 0, &port);
    ok(status == STATUS_SUCCESS, "SmConnectToSm returned 0x%lx\n", status);
    if (first && again && NT_SUCCESS(status))
    {
        session = StartChildSession(port, &csrss, &initial, &devices, &remote);
        if (session != MAXULONG)
        {
            ok(devices == 1 && remote == 1, "session %lu sees %d display devices, %d remote\n", session, devices,
               remote);
            second = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession_902");
            DeleteReport(L"\\Temp\\session_child2.txt");
            SetEvent(again);
            for (wait = 0; wait < 300 && !ReadReport(L"\\Temp\\session_child2.txt", report, ARRAYSIZE(report)); wait++)
                Sleep(100);
            devices = remote = -1;
            ok(ReadReport(L"\\Temp\\session_child2.txt", report, ARRAYSIZE(report)),
               "the child in session %lu did not look again\n", session);
            swscanf(report, L"session %lu console %lu devices %d remote %d", &childSession, &childConsole, &devices,
                    &remote);
            ResetEvent(again);
            ok(devices == 1 && remote == 1,
               "session %lu, which has its display, took the one made for the next session: %d devices, %d remote\n",
               session, devices, remote);
            if (second && devices == 1)
            {
                next = StartChildSession(port, &nextCsrss, &nextInitial, &devices, &remote);
                if (next != MAXULONG)
                {
                    ok(devices == 1 && remote == 1, "the next session %lu sees %d display devices, %d remote\n",
                       next, devices, remote);
                    StopChildSession(port, next, nextCsrss, nextInitial);
                }
            }
            StopChildSession(port, session, csrss, initial);
            if (second)
                SwDeviceClose(second);
        }
    }
    DeleteReport(CHILD_REPORT);
    DeleteReport(L"\\Temp\\session_child2.txt");
    if (port)
        NtClose(port);
    if (first)
        SwDeviceClose(first);
    if (again)
        CloseHandle(again);
}

START_TEST(DisconnectedSession)
{
    WCHAR commandLine[MAX_PATH], report[1024];
    UNICODE_STRING command;
    HANDLE port = NULL, csrss = NULL, initial = NULL;
    ULONG ownSession = MAXULONG, sessionId = MAXULONG, childSession = MAXULONG, childConsole = MAXULONG, wait;
    ULONG width = 0, height = 0;
    DWORD start, elapsed, desktopError = 0;
    int devices = -1, remote = -1, disconnected = -1, desktop = -1, screenWidth = 0, screenHeight = 0;
    NTSTATUS status;

    ProcessIdToSessionId(GetCurrentProcessId(), &ownSession);
    status = SmConnectToSm(NULL, NULL, 0, &port);
    if (!NT_SUCCESS(status))
    {
        skip("Cannot connect to the session manager: 0x%lx\n", status);
        return;
    }
    if (WTSGetActiveConsoleSessionId() != ownSession || SessionSeesRemoteAdapter())
    {
        skip("The test needs to run at the console, which is session %lu\n", WTSGetActiveConsoleSessionId());
        NtClose(port);
        return;
    }

    DeleteReport(CHILD_REPORT);
    GetModuleFileNameW(NULL, commandLine, MAX_PATH);
    lstrcpyW(wcsrchr(commandLine, L'\\') + 1, L"session_child.exe");
    RtlInitUnicodeString(&command, commandLine);
    start = GetTickCount();
    status = SmStartCsr(port, &sessionId, &command, &csrss, &initial);
    ok(status == STATUS_SUCCESS, "SmStartCsr returned 0x%lx\n", status);
    if (NT_SUCCESS(status))
    {
        for (wait = 0; wait < 400 && !ReadChildReport(report, ARRAYSIZE(report)); wait++) Sleep(100);
        elapsed = GetTickCount() - start;
        ok(ReadChildReport(report, ARRAYSIZE(report)), "the child in session %lu wrote no report\n", sessionId);
        swscanf(report, L"session %lu console %lu devices %d remote %d screen %dx%d mode %lux%lu desktop %d error %lu "
                        L"disconnected %d",
                &childSession, &childConsole, &devices, &remote, &screenWidth, &screenHeight, &width, &height,
                &desktop, &desktopError, &disconnected);
        ok(elapsed < 10000, "session %lu waited %lu ms for a display\n", sessionId, elapsed);
        ok(childSession == sessionId, "the child ran in session %lu, not %lu\n", childSession, sessionId);
        ok(childConsole == ownSession, "session %lu saw console %lu\n", sessionId, childConsole);
        ok(devices == 1 && disconnected == 1 && remote == 0,
           "session %lu sees %d display devices, %d disconnected, %d remote\n", sessionId, devices, disconnected,
           remote);
        ok(desktop == 1, "session %lu could not create its desktop: %lu\n", sessionId, desktopError);
        ok(screenWidth > 0 && screenHeight > 0, "session %lu has a %dx%d screen\n", sessionId, screenWidth,
           screenHeight);
        ok(WTSGetActiveConsoleSessionId() == ownSession, "the console moved to session %lu\n",
           WTSGetActiveConsoleSessionId());
        status = SmStopCsr(port, sessionId);
        ok(status == STATUS_SUCCESS, "SmStopCsr(%lu) returned 0x%lx\n", sessionId, status);
        if (!NT_SUCCESS(status))
        {
            EndProcessById(initial);
            EndProcessById(csrss);
        }
    }
    DeleteReport(CHILD_REPORT);
    NtClose(port);
}

typedef struct _EXIT_STOP
{
    HANDLE Port;
    ULONG SessionId;
    NTSTATUS Status;
} EXIT_STOP;

static DWORD WINAPI StopSessionWorker(LPVOID parameter)
{
    EXIT_STOP *stop = parameter;

    stop->Status = SmStopCsr(stop->Port, stop->SessionId);
    return 0;
}

static HANDLE SessionEvent(PCWSTR format, ULONG sessionId, BOOL set)
{
    WCHAR name[160];

    _snwprintf(name, ARRAYSIZE(name), format, sessionId, L"LntRetirePauseExit");
    name[ARRAYSIZE(name) - 1] = 0;
    return CreateEventW(NULL, TRUE, set, name);
}

static BOOL WaitSignal(HANDLE event, DWORD timeout)
{
    return event && WaitForSingleObject(event, timeout) == WAIT_OBJECT_0;
}

static void RunLateClose(HANDLE port, ULONG ownSession, BOOL afterExit)
{
    STARTED_SESSION session = { MAXULONG };
    SESSION_CHILD_REPORT report;
    EXIT_STOP stop;
    HANDLE hold, created, closeNow, worker = NULL;
    HANDLE closeArrived = NULL, closeRelease = NULL, exitArrived = NULL, exitRelease = NULL;
    HANDLE queued = NULL, retired = NULL, after = NULL, deleteArrived = NULL, deleteRelease = NULL, deleteDone = NULL;
    BOOL ready;

    hold = CreateEventW(NULL, TRUE, TRUE, L"Global\\LntDeskExitHold");
    created = CreateEventW(NULL, TRUE, FALSE, L"Global\\LntDeskExitCreated");
    closeNow = CreateEventW(NULL, TRUE, FALSE, L"Global\\LntDeskExitClose");
    ok(hold && created && closeNow, "creating the child's events failed: %lu\n", GetLastError());
    if (!hold || !created || !closeNow || !StartExtraSession(port, ownSession, &session))
        goto cleanup;
    ready = WaitForChildReport(&session, 0, &report);
    ok(ready, "the child in session %lu wrote no report\n", session.Id);
    ok(WaitSignal(created, 10000), "the child in session %lu did not create its desktop\n", session.Id);

    closeArrived = SessionEvent(L"Global\\LiberNTDesktopClosePauseArrived-%lu", session.Id, FALSE);
    closeRelease = SessionEvent(L"Global\\LiberNTDesktopClosePauseRelease-%lu", session.Id, FALSE);
    deleteArrived = SessionEvent(L"Global\\LiberNTDesktopDeleteArrived-%lu-%ls", session.Id, FALSE);
    deleteRelease = SessionEvent(L"Global\\LiberNTDesktopDeleteRelease-%lu-%ls", session.Id, TRUE);
    deleteDone = SessionEvent(L"Global\\LiberNTDesktopDeleteDone-%lu-%ls", session.Id, FALSE);
    if (afterExit)
    {
        after = SessionEvent(L"Global\\LiberNTDesktopExitAfter-%lu", session.Id, FALSE);
        retired = SessionEvent(L"Global\\LiberNTDesktopRetiredAfterExit-%lu", session.Id, FALSE);
    }
    else
    {
        exitArrived = SessionEvent(L"Global\\LiberNTDesktopExitDuringArrived-%lu", session.Id, FALSE);
        exitRelease = SessionEvent(L"Global\\LiberNTDesktopExitDuringRelease-%lu", session.Id, FALSE);
        queued = SessionEvent(L"Global\\LiberNTDesktopQueuedInExit-%lu", session.Id, FALSE);
    }
    ok(closeArrived && closeRelease && deleteArrived && deleteRelease && deleteDone &&
       (afterExit ? after && retired : exitArrived && exitRelease && queued),
       "creating the kernel barriers failed: %lu\n", GetLastError());

    SetEvent(closeNow);
    if (!WaitSignal(closeArrived, 10000))
    {
        skip("This build has no desktop close pause hook\n");
        goto cleanup;
    }

    stop.Port = port;
    stop.SessionId = session.Id;
    stop.Status = STATUS_PENDING;
    worker = CreateThread(NULL, 0, StopSessionWorker, &stop, 0, NULL);
    ok(worker != NULL, "CreateThread failed: %lu\n", GetLastError());

    if (afterExit)
    {
        ok(WaitSignal(after, 8000), "the desktop thread of session %lu did not complete its exit\n", session.Id);
        SetEvent(closeRelease);
        ok(WaitSignal(retired, 5000), "the late close did not retire the desktop directly after the exit\n");
    }
    else
    {
        ok(WaitSignal(exitArrived, 8000), "the desktop thread of session %lu did not reach its exit\n", session.Id);
        SetEvent(closeRelease);
        ok(WaitSignal(queued, 5000), "the close during the exit did not queue its desktop with its roots\n");
        SetEvent(exitRelease);
    }
    ok(WaitSignal(deleteDone, 15000), "the desktop closed %s the exit was never deleted\n", afterExit ? "after" : "during");

cleanup:
    if (closeRelease) SetEvent(closeRelease);
    if (exitRelease) SetEvent(exitRelease);
    if (deleteRelease) SetEvent(deleteRelease);
    if (closeNow) SetEvent(closeNow);
    if (worker)
    {
        ok(WaitForSingleObject(worker, 60000) == WAIT_OBJECT_0, "stopping session %lu did not return\n", session.Id);
        CloseHandle(worker);
        FinishStoppedSession(port, &session, stop.Status);
    }
    else
    {
        StopExtraSession(port, &session);
    }
    if (hold) CloseHandle(hold);
    if (created) CloseHandle(created);
    if (closeNow) CloseHandle(closeNow);
    if (closeArrived) CloseHandle(closeArrived);
    if (closeRelease) CloseHandle(closeRelease);
    if (exitArrived) CloseHandle(exitArrived);
    if (exitRelease) CloseHandle(exitRelease);
    if (queued) CloseHandle(queued);
    if (retired) CloseHandle(retired);
    if (after) CloseHandle(after);
    if (deleteArrived) CloseHandle(deleteArrived);
    if (deleteRelease) CloseHandle(deleteRelease);
    if (deleteDone) CloseHandle(deleteDone);
}

START_TEST(DesktopExitClose)
{
    HSWDEVICE adapter;
    HANDLE port = NULL;
    DWORD ownSession = 0;
    NTSTATUS status;

    ProcessIdToSessionId(GetCurrentProcessId(), &ownSession);
    adapter = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession_ExitClose");
    if (!adapter)
    {
        skip("no display adapter for a new session\n");
        return;
    }
    status = SmConnectToSm(NULL, NULL, 0, &port);
    ok(status == STATUS_SUCCESS, "SmConnectToSm returned 0x%lx\n", status);
    if (NT_SUCCESS(status))
    {
        RunLateClose(port, ownSession, FALSE);
        RunLateClose(port, ownSession, TRUE);
        NtClose(port);
    }
    SwDeviceClose(adapter);
}
