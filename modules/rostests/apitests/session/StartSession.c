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
#include <initguid.h>
#include <ntddvdeo.h>
#include <d3dkmthk.h>
#include <drivers/directx/rdpvdd.h>
#include "display_report.h"
#include "class_report.h"
#include <winsvc.h>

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
    ok(report->Drawn, "session %lu could not draw to its screen\n", report->SessionId);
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

static BOOL StartExtraSessionImage(HANDLE port, ULONG ownSession, STARTED_SESSION *session, PCWSTR image)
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
        ARRAYSIZE(path) - (name + 1 - path) <= wcslen(image))
    {
        ok(0, "could not find %ls next to the test\n", image);
        return FALSE;
    }

    lstrcpyW(name + 1, image);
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

    observedChildPid = SessionProcessId(id, image);
    ok(observedChildPid == session->ChildPid,
       "session %lu has child PID %lu, returned %lu\n", id, observedChildPid, session->ChildPid);
    return observedChildPid == session->ChildPid;
}

static BOOL StartExtraSession(HANDLE port, ULONG ownSession, STARTED_SESSION *session)
{
    return StartExtraSessionImage(port, ownSession, session, L"session_child.exe");
}

static BOOL FinishStoppedSession(HANDLE port, STARTED_SESSION *session, NTSTATUS status, BOOL retained)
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
    if (session->CsrssPid && retained)
    {
        ok(!ProcessObjectGone(session->CsrssPid, sessionId), "the retained session %lu released its csrss (%lu)\n",
           sessionId, session->CsrssPid);
    }
    else if (session->CsrssPid)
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

static BOOL StopExtraSessionEx(HANDLE port, STARTED_SESSION *session, BOOL retained)
{
    if (session->Id == MAXULONG) return FALSE;
    return FinishStoppedSession(port, session, SmStopCsr(port, session->Id), retained);
}

static BOOL StopExtraSession(HANDLE port, STARTED_SESSION *session)
{
    return StopExtraSessionEx(port, session, FALSE);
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
    HANDLE refused;
    BOOL ready;

    if (!StartExtraSession(port, ownSession, &first)) goto cleanup;
    ready = WaitForChildReport(&first, 0, &firstReport);
    ok(ready, "the first concurrent session %lu wrote no report\n", first.Id);
    if (!ready) goto cleanup;
    CheckChildReport(&firstReport, ownSession);

    refused = CreateEventW(NULL, TRUE, FALSE, L"Global\\LiberNTDisplayClaimRefused");
    ok(refused != NULL, "the claim acknowledgement event could not be created: %lu\n", GetLastError());
    secondAdapter = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession_2");
    if (refused)
    {
        ok(WaitForSingleObject(refused, 30000) == WAIT_OBJECT_0,
           "session %lu never had its claim on the second adapter refused\n", first.Id);
        CloseHandle(refused);
    }
    if (!secondAdapter) goto cleanup;
    ready = WaitForChildReport(&first, firstReport.Sequence, &survivingReport) &&
            WaitForChildReport(&first, survivingReport.Sequence, &survivingReport);
    ok(ready, "session %lu did not enumerate its displays after the second adapter arrived\n", first.Id);
    if (!ready) goto cleanup;
    ok(survivingReport.RemoteCount == 1, "session %lu holds %lu remote adapters after a second one arrived\n",
       first.Id, survivingReport.RemoteCount);
    if (!StartExtraSession(port, ownSession, &second)) goto cleanup;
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
    ok(survivingReport.RemoteCount == 1 && secondReport.RemoteCount == 1,
       "sessions %lu and %lu hold %lu and %lu remote adapters\n", first.Id, second.Id, survivingReport.RemoteCount,
       secondReport.RemoteCount);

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

static BOOL DistinctKeys(const SESSION_CHILD_REPORT *a, const SESSION_CHILD_REPORT *b)
{
    return lstrcmpiW(a->DeviceKey, b->DeviceKey) != 0;
}

static HANDLE ArmFault(PCWSTR name)
{
    WCHAR path[64];
    HANDLE fault;

    wsprintfW(path, L"Global\\%ls", name);
    fault = CreateEventW(NULL, TRUE, FALSE, path);
    ok(fault != NULL, "the %ls fault event could not be created: %lu\n", name, GetLastError());
    return fault;
}

static BOOL StartReporting(HANDLE port, ULONG ownSession, STARTED_SESSION *session, SESSION_CHILD_REPORT *report)
{
    BOOL ready;

    if (!StartExtraSession(port, ownSession, session)) return FALSE;
    ready = WaitForChildReport(session, 0, report);
    ok(ready, "session %lu wrote no report\n", session->Id);
    if (ready) CheckChildReport(report, ownSession);
    return ready;
}

static void RunAdapterPool(HANDLE port, ULONG ownSession)
{
    STARTED_SESSION holder = { MAXULONG }, faulted = { MAXULONG }, freed = { MAXULONG }, reuse = { MAXULONG };
    STARTED_SESSION early = { MAXULONG };
    SESSION_CHILD_REPORT holderReport, faultedReport, freedReport, reuseReport, earlyReport, explicitReport;
    HSWDEVICE adapters[3] = { NULL, NULL, NULL }, explicitAdapter = NULL;
    HANDLE fault = NULL, abandoned = NULL;
    WCHAR instance[64];
    ULONG i;
    BOOL ready;

    adapters[0] = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession_P1");
    adapters[1] = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession_P2");
    if (!adapters[0] || !adapters[1]) goto cleanup;
    if (!StartReporting(port, ownSession, &holder, &holderReport)) goto cleanup;
    adapters[2] = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession_P3");
    if (!adapters[2]) goto cleanup;

    abandoned = ArmFault(L"LiberNTDisplayClaimAbandoned");
    fault = ArmFault(L"LiberNTDisplayCallbackFail");
    if (!fault || !abandoned) goto cleanup;
    if (!StartReporting(port, ownSession, &faulted, &faultedReport)) goto cleanup;
    ok(WaitForSingleObject(fault, 0) == WAIT_OBJECT_0, "the callback registration fault never fired\n");
    ok(WaitForSingleObject(abandoned, 0) == WAIT_OBJECT_0,
       "session %lu did not give back the claim of its failed registration\n", faulted.Id);
    CloseHandle(fault);
    fault = NULL;
    if (!StartReporting(port, ownSession, &freed, &freedReport)) goto cleanup;
    ok(DistinctKeys(&holderReport, &faultedReport) && DistinctKeys(&holderReport, &freedReport) &&
       DistinctKeys(&faultedReport, &freedReport),
       "sessions %lu, %lu and %lu do not each own a distinct adapter (%ls, %ls, %ls)\n", holder.Id, faulted.Id,
       freed.Id, holderReport.DeviceKey, faultedReport.DeviceKey, freedReport.DeviceKey);

    if (!StopExtraSession(port, &holder)) goto cleanup;
    if (!StartReporting(port, ownSession, &reuse, &reuseReport)) goto cleanup;
    ok(lstrcmpiW(reuseReport.DeviceKey, holderReport.DeviceKey) == 0,
       "session %lu took %ls, not %ls freed by stopping session %lu\n", reuse.Id, reuseReport.DeviceKey,
       holderReport.DeviceKey, holder.Id);

    wsprintfW(instance, L"RdpVdd_RemoteDisplay&SessionId_%lu", reuse.Id);
    explicitAdapter = CreateNewSessionAdapter(instance);
    if (explicitAdapter)
    {
        explicitReport = reuseReport;
        for (i = 0, ready = FALSE; i < 10 && !ready; i++)
        {
            if (!WaitForChildReport(&reuse, explicitReport.Sequence, &explicitReport)) break;
            ready = explicitReport.RemoteCount == 2;
        }
        ok(ready, "session %lu holds %lu remote adapters after its own explicit adapter arrived\n", reuse.Id,
           explicitReport.RemoteCount);
        ok(explicitReport.Drawn, "session %lu could not draw after its explicit adapter arrived\n", reuse.Id);
    }

    StopExtraSession(port, &faulted);
    StopExtraSession(port, &freed);
    fault = ArmFault(L"LiberNTDisplayStringFail");
    if (!fault) goto cleanup;
    if (!StartReporting(port, ownSession, &early, &earlyReport)) goto cleanup;
    ok(WaitForSingleObject(fault, 0) == WAIT_OBJECT_0, "the registration allocation fault never fired\n");
    ok(DistinctKeys(&earlyReport, &reuseReport), "sessions %lu and %lu share %ls\n", early.Id, reuse.Id,
       earlyReport.DeviceKey);

cleanup:
    if (fault) CloseHandle(fault);
    if (abandoned) CloseHandle(abandoned);
    StopExtraSession(port, &early);
    StopExtraSession(port, &reuse);
    StopExtraSession(port, &freed);
    StopExtraSession(port, &faulted);
    StopExtraSession(port, &holder);
    if (explicitAdapter) SwDeviceClose(explicitAdapter);
    for (i = 0; i < ARRAYSIZE(adapters); i++)
        if (adapters[i]) SwDeviceClose(adapters[i]);
}

typedef struct _LOADER_START
{
    HANDLE Port;
    ULONG OwnSession;
    STARTED_SESSION *Session;
    BOOL Raw;
    NTSTATUS Status;
    BOOL Started;
} LOADER_START;

static DWORD WINAPI LoaderStartThread(PVOID parameter)
{
    LOADER_START *start = parameter;
    UNICODE_STRING command;
    HANDLE csrss = NULL, initial = NULL;
    ULONG id = MAXULONG;

    if (!start->Raw)
    {
        start->Started = StartExtraSession(start->Port, start->OwnSession, start->Session);
        return 0;
    }
    RtlInitUnicodeString(&command, L"\\SystemRoot\\System32\\LntNoSuchProgram.exe");
    start->Status = SmStartCsr(start->Port, &id, &command, &csrss, &initial);
    if (NT_SUCCESS(start->Status)) start->Session->Id = id;
    return 0;
}

static HANDLE StartLoaderThread(LOADER_START *start)
{
    HANDLE thread = CreateThread(NULL, 0, LoaderStartThread, start, 0, NULL);

    ok(thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    return thread;
}

static BOOL JoinLoaderThread(HANDLE thread)
{
    BOOL joined;

    if (!thread) return TRUE;
    joined = WaitForSingleObject(thread, 180000) == WAIT_OBJECT_0;
    ok(joined, "the session start did not return\n");
    if (joined) CloseHandle(thread);
    return joined;
}

#define LOADER_PAUSE_IDS 64

static void ArmPausedLoadNames(HANDLE names[LOADER_PAUSE_IDS], ULONG first)
{
    WCHAR name[64];
    ULONG i;

    for (i = 0; i < LOADER_PAUSE_IDS; i++)
    {
        wsprintfW(name, L"Global\\LiberNTWin32kLoadPaused-%lu", first + i);
        names[i] = CreateEventW(NULL, TRUE, FALSE, name);
    }
}

static ULONG PausedLoadSession(HANDLE names[LOADER_PAUSE_IDS], ULONG first)
{
    ULONG i, id = MAXULONG;

    for (i = 0; i < LOADER_PAUSE_IDS; i++)
    {
        if (names[i] && id == MAXULONG && WaitForSingleObject(names[i], 0) == WAIT_OBJECT_0)
            id = first + i;
        if (names[i]) CloseHandle(names[i]);
        names[i] = NULL;
    }
    return id;
}

static void RunLoaderCases(HANDLE port, ULONG ownSession)
{
    STARTED_SESSION detached = { MAXULONG }, ending = { MAXULONG }, after = { MAXULONG }, retried = { MAXULONG };
    LOADER_START detachStart = { port, ownSession, &detached, FALSE }, endingStart = { port, ownSession, &ending, TRUE };
    SESSION_CHILD_REPORT report;
    HSWDEVICE adapter;
    HANDLE arrived = NULL, release = NULL, detach = NULL, refused = NULL, missing = NULL, failed = NULL, thread;
    HANDLE member = NULL, left = NULL, raise = NULL, unloaded = NULL;
    STARTED_SESSION raised = { MAXULONG }, survivor = { MAXULONG }, entered = { MAXULONG }, afterEntry = { MAXULONG };
    LOADER_START raiseStart = { port, ownSession, &raised, TRUE }, enteredStart = { port, ownSession, &entered, TRUE };
    HANDLE names[LOADER_PAUSE_IDS];
    ULONG id, lastId = ownSession;

    adapter = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession_L");
    if (!adapter) return;

    arrived = ArmFault(L"LiberNTWin32kLoadPauseArrived");
    release = ArmFault(L"LiberNTWin32kLoadPauseRelease");
    detach = ArmFault(L"LiberNTSmssDetachDuringLoad");
    refused = ArmFault(L"LiberNTSmssDetachRefused");
    if (!arrived || !release || !detach || !refused) goto cleanup;
    thread = StartLoaderThread(&detachStart);
    if (!thread) goto cleanup;
    ok(WaitForSingleObject(arrived, 60000) == WAIT_OBJECT_0, "no window manager load paused before publication\n");
    ok(WaitForSingleObject(refused, 30000) == WAIT_OBJECT_0,
       "a second thread of the loading leader was not refused its detach while the load held the session\n");
    ok(WaitForSingleObject(detach, 0) == WAIT_OBJECT_0, "the leader never ran its detach during the load\n");
    SetEvent(release);
    if (!JoinLoaderThread(thread)) goto cleanup;
    ok(detachStart.Started, "the session whose leader was refused a detach during the load did not start\n");
    if (detachStart.Started) lastId = detached.Id;
    if (detachStart.Started && WaitForChildReport(&detached, 0, &report))
        CheckChildReport(&report, ownSession);
    else
        ok(0, "session %lu wrote no report after the refused detach\n", detached.Id);
    StopExtraSession(port, &detached);
    CloseHandle(arrived); CloseHandle(release); CloseHandle(detach); CloseHandle(refused);
    arrived = release = detach = refused = NULL;

    arrived = ArmFault(L"LiberNTWin32kLoadPauseArrived");
    release = ArmFault(L"LiberNTWin32kLoadPauseRelease");
    member = ArmFault(L"LiberNTSmssMemberDuringLoad");
    left = ArmFault(L"LiberNTSmssMemberLeft");
    if (!arrived || !release || !member || !left) goto cleanup;
    ArmPausedLoadNames(names, lastId + 1);
    thread = StartLoaderThread(&endingStart);
    if (!thread) goto cleanup;
    ok(WaitForSingleObject(arrived, 60000) == WAIT_OBJECT_0, "no window manager load paused before publication\n");
    id = PausedLoadSession(names, lastId + 1);
    ok(id != MAXULONG, "the paused load did not name its session\n");
    ok(WaitForSingleObject(left, 60000) == WAIT_OBJECT_0,
       "no member joined and left session %lu while its window manager loaded\n", id);
    ok(WaitForSingleObject(member, 0) == WAIT_OBJECT_0, "the leader never started the member\n");
    SetEvent(release);
    if (!JoinLoaderThread(thread)) goto cleanup;
    ok(endingStart.Status == STATUS_PROCESS_IS_TERMINATING,
       "the session that ended during its window manager load started with 0x%lx\n", endingStart.Status);
    if (NT_SUCCESS(endingStart.Status)) SmStopCsr(port, ending.Id);
    CloseHandle(arrived); CloseHandle(release); CloseHandle(member); CloseHandle(left);
    arrived = release = member = left = NULL;
    if (StartReporting(port, ownSession, &after, &report))
        StopExtraSession(port, &after);

    raise = ArmFault(L"LiberNTWin32kLoadRaise");
    if (!raise) goto cleanup;
    thread = StartLoaderThread(&raiseStart);
    if (!thread || !JoinLoaderThread(thread)) goto cleanup;
    ok(WaitForSingleObject(raise, 0) == WAIT_OBJECT_0, "the window manager load never raised\n");
    ok(raiseStart.Status == STATUS_DATA_ERROR,
       "a window manager load that raised after its claim returned 0x%lx\n", raiseStart.Status);
    if (NT_SUCCESS(raiseStart.Status)) SmStopCsr(port, raised.Id);
    CloseHandle(raise);
    raise = NULL;
    if (StartReporting(port, ownSession, &survivor, &report))
        StopExtraSession(port, &survivor);

    raise = ArmFault(L"LiberNTWin32kLoadRaiseAfterEntry");
    unloaded = ArmFault(L"LiberNTWin32kUnloaded");
    if (!raise || !unloaded) goto cleanup;
    thread = StartLoaderThread(&enteredStart);
    if (!thread || !JoinLoaderThread(thread)) goto cleanup;
    ok(WaitForSingleObject(raise, 0) == WAIT_OBJECT_0, "the window manager load never raised after DriverEntry\n");
    ok(enteredStart.Status == STATUS_DATA_ERROR,
       "a window manager load that raised after DriverEntry returned 0x%lx\n", enteredStart.Status);
    ok(WaitForSingleObject(unloaded, 0) == WAIT_OBJECT_0,
       "the window manager that raised after DriverEntry was never unloaded\n");
    if (NT_SUCCESS(enteredStart.Status)) SmStopCsr(port, entered.Id);
    CloseHandle(raise);
    CloseHandle(unloaded);
    raise = unloaded = NULL;
    if (StartReporting(port, ownSession, &afterEntry, &report))
        StopExtraSession(port, &afterEntry);

    missing = ArmFault(L"LiberNTSmssLoadMissingFirst");
    failed = ArmFault(L"LiberNTSmssLoadMissingFailed");
    if (!missing || !failed) goto cleanup;
    if (StartReporting(port, ownSession, &retried, &report))
    {
        ok(WaitForSingleObject(missing, 0) == WAIT_OBJECT_0, "the leader never tried the missing window manager\n");
        ok(WaitForSingleObject(failed, 0) == WAIT_OBJECT_0,
           "loading a missing window manager did not fail after its claim\n");
        StopExtraSession(port, &retried);
    }

cleanup:
    if (release) SetEvent(release);
    if (arrived) CloseHandle(arrived);
    if (release) CloseHandle(release);
    if (detach) CloseHandle(detach);
    if (refused) CloseHandle(refused);
    if (missing) CloseHandle(missing);
    if (failed) CloseHandle(failed);
    if (member) CloseHandle(member);
    if (left) CloseHandle(left);
    if (raise) CloseHandle(raise);
    if (unloaded) CloseHandle(unloaded);
    StopExtraSession(port, &afterEntry);
    StopExtraSession(port, &survivor);
    StopExtraSession(port, &retried);
    StopExtraSession(port, &after);
    StopExtraSession(port, &detached);
    SwDeviceClose(adapter);
}

static ULONG_PTR Win32kImageBase(void)
{
    PRTL_PROCESS_MODULES modules;
    ULONG size = 1 << 20, length = 0, i;
    ULONG_PTR base = 0;

    modules = HeapAlloc(GetProcessHeap(), 0, size);
    if (modules && NT_SUCCESS(NtQuerySystemInformation(SystemModuleInformation, modules, size, &length)))
    {
        for (i = 0; i < modules->NumberOfModules; i++)
        {
            PRTL_PROCESS_MODULE_INFORMATION module = &modules->Modules[i];

            if (!lstrcmpiA((PCSTR)module->FullPathName + module->OffsetToFileName, "win32k.sys"))
            {
                base = (ULONG_PTR)module->ImageBase;
                break;
            }
        }
    }
    if (modules) HeapFree(GetProcessHeap(), 0, modules);
    return base;
}

static void RunFailedEntryKeepsImage(HANDLE port, ULONG ownSession)
{
    STARTED_SESSION healthy = { MAXULONG }, failed = { MAXULONG }, later = { MAXULONG };
    LOADER_START failedStart = { port, ownSession, &failed, TRUE };
    SESSION_CHILD_REPORT report, again;
    HSWDEVICE adapter, laterAdapter = NULL;
    HANDLE fail = NULL, published = NULL, thread;
    ULONG_PTR before, after;
    BOOL ready;

    adapter = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession_E");
    if (!adapter) return;
    if (!StartReporting(port, ownSession, &healthy, &report)) goto cleanup;
    before = Win32kImageBase();
    ok(before != 0, "win32k.sys is not in the module list\n");

    published = ArmFault(L"LiberNTWin32kPublishSeen");
    fail = ArmFault(L"LiberNTWin32kEntryFail");
    if (!published || !fail) goto cleanup;
    thread = StartLoaderThread(&failedStart);
    if (!thread || !JoinLoaderThread(thread)) goto cleanup;
    ok(WaitForSingleObject(fail, 0) == WAIT_OBJECT_0, "the window manager load never reached its DriverEntry fault\n");
    ok(failedStart.Status == STATUS_UNSUCCESSFUL,
       "a window manager load whose DriverEntry failed returned 0x%lx\n", failedStart.Status);
    if (NT_SUCCESS(failedStart.Status)) SmStopCsr(port, failed.Id);
    ok(WaitForSingleObject(published, 0) == WAIT_TIMEOUT, "the session whose DriverEntry failed published a window manager\n");

    ready = WaitForChildReport(&healthy, report.Sequence, &again);
    ok(ready, "session %lu stopped reporting after another session's window manager failed to start\n", healthy.Id);
    if (ready) CheckChildReport(&again, ownSession);
    ok(Win32kImageBase() == before, "win32k.sys moved or left the module list after a failed DriverEntry\n");

    laterAdapter = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession_E2");
    if (laterAdapter && StartReporting(port, ownSession, &later, &report))
    {
        ok(WaitForSingleObject(published, 0) == WAIT_OBJECT_0, "the next session did not publish its window manager\n");
        after = Win32kImageBase();
        ok(after == before, "the next session loaded win32k.sys at %p instead of %p\n", (PVOID)after, (PVOID)before);
    }

cleanup:
    if (fail) CloseHandle(fail);
    if (published) CloseHandle(published);
    StopExtraSession(port, &later);
    StopExtraSession(port, &healthy);
    if (laterAdapter) SwDeviceClose(laterAdapter);
    SwDeviceClose(adapter);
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
        RunAdapterPool(port, ownSession);
        RunLoaderCases(port, ownSession);
        RunFailedEntryKeepsImage(port, ownSession);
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
        FinishStoppedSession(port, &session, stop.Status, FALSE);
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

START_TEST(RetireEnabled)
{
    STARTED_SESSION session = { MAXULONG };
    SESSION_CHILD_REPORT report;
    HSWDEVICE adapter;
    HANDLE enable, port = NULL, child, unloaded, keep;
    HWINSTA station = NULL;
    HDESK desktop = NULL;
    ULONG previous = MAXULONG;
    DWORD ownSession = 0;
    NTSTATUS status;

    ProcessIdToSessionId(GetCurrentProcessId(), &ownSession);
    enable = CreateEventW(NULL, TRUE, FALSE, L"Global\\LiberNTWin32RetireEnable");
    ok(enable != NULL, "could not create the retirement enable event: %lu\n", GetLastError());
    if (!enable) return;
    adapter = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession");
    if (!adapter) { CloseHandle(enable); return; }
    keep = CreateEventW(NULL, TRUE, FALSE, L"Global\\LiberNTWin32RetireKeepStation");
    ok(keep != NULL, "could not create the station survivor: %lu\n", GetLastError());
    status = SmConnectToSm(NULL, NULL, 0, &port);
    ok(status == STATUS_SUCCESS, "SmConnectToSm returned 0x%lx\n", status);
    if (NT_SUCCESS(status))
    {
        if (StartReporting(port, ownSession, &session, &report))
        {
            BOOLEAN wasEnabled;

            status = RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, TRUE, FALSE, &wasEnabled);
            ok(status == STATUS_SUCCESS, "could not enable the debug privilege: 0x%lx\n", status);
            child = OpenProcess(PROCESS_DUP_HANDLE, FALSE, session.ChildPid);
            ok(child != NULL, "could not open the child of session %lu: %lu\n", session.Id, GetLastError());
            if (child)
            {
                SetLastError(0);
                ok(!DuplicateHandle(child, ULongToHandle(report.StationHandle), GetCurrentProcess(), (PHANDLE)&station,
                                    READ_CONTROL, FALSE, 0) && GetLastError() == ERROR_ACCESS_DENIED,
                   "duplicating the station of session %lu into session %lu gave %lu\n", session.Id, ownSession,
                   GetLastError());
                SetLastError(0);
                ok(!DuplicateHandle(child, ULongToHandle(report.DesktopHandle), GetCurrentProcess(), (PHANDLE)&desktop,
                                    0, FALSE, DUPLICATE_SAME_ACCESS) && GetLastError() == ERROR_ACCESS_DENIED,
                   "duplicating the desktop of session %lu into session %lu gave %lu\n", session.Id, ownSession,
                   GetLastError());
                CloseHandle(child);
            }
        }
        unloaded = CreateEventW(NULL, TRUE, FALSE, L"Global\\LiberNTWin32kUnloaded");
        ok(unloaded != NULL, "could not create the unload signal: %lu\n", GetLastError());
        StopExtraSession(port, &session);
        ok(unloaded && WaitForSingleObject(unloaded, 60000) == WAIT_OBJECT_0,
           "the window manager of session %lu did not finish its retirement\n", session.Id);
        if (unloaded) CloseHandle(unloaded);
        if (keep) CloseHandle(keep);
        keep = NULL;
        if (desktop) CloseDesktop(desktop);
        if (station) CloseWindowStation(station);
        RunSession(port, ownSession, &previous);
        RunSession(port, ownSession, &previous);
        NtClose(port);
    }
    SwDeviceClose(adapter);
    if (keep) CloseHandle(keep);
    CloseHandle(enable);
}

START_TEST(RetireRetained)
{
    STARTED_SESSION session = { MAXULONG };
    SESSION_CHILD_REPORT report;
    HSWDEVICE adapter;
    HANDLE enable, port = NULL, fault = NULL, keep = NULL, retained, unloaded;
    WCHAR name[64] = { 0 };
    ULONG id = MAXULONG;
    ULONG previous = MAXULONG;
    DWORD ownSession = 0;
    NTSTATUS status;

    ProcessIdToSessionId(GetCurrentProcessId(), &ownSession);
    enable = CreateEventW(NULL, TRUE, FALSE, L"Global\\LiberNTWin32RetireEnable");
    ok(enable != NULL, "could not create the retirement enable event: %lu\n", GetLastError());
    if (!enable) return;
    adapter = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession");
    if (!adapter) { CloseHandle(enable); return; }
    status = SmConnectToSm(NULL, NULL, 0, &port);
    ok(status == STATUS_SUCCESS, "SmConnectToSm returned 0x%lx\n", status);
    if (NT_SUCCESS(status))
    {
        keep = CreateEventW(NULL, TRUE, FALSE, L"Global\\LiberNTWin32RetireKeepStation");
        ok(keep != NULL, "could not create the station survivor: %lu\n", GetLastError());
        if (StartReporting(port, ownSession, &session, &report))
        {
            _snwprintf(name, ARRAYSIZE(name) - 1, L"Global\\LiberNTWin32RetireFailCutoff-%lu", session.Id);
            fault = CreateEventW(NULL, TRUE, FALSE, name);
            ok(fault != NULL, "could not create the cutoff fault for session %lu: %lu\n", session.Id, GetLastError());
            id = session.Id;
        }
        _snwprintf(name, ARRAYSIZE(name) - 1, L"Global\\LiberNTWin32DriverObjectRetained-%lu", id);
        retained = CreateEventW(NULL, TRUE, FALSE, name);
        unloaded = CreateEventW(NULL, TRUE, FALSE, L"Global\\LiberNTWin32kUnloaded");
        ok(retained != NULL && unloaded != NULL, "could not create the retirement signals: %lu\n", GetLastError());
        StopExtraSessionEx(port, &session, TRUE);
        ok(retained && WaitForSingleObject(retained, 60000) == WAIT_OBJECT_0,
           "MM did not retain the window manager driver object and registry of session %lu after its failed cutoff\n", id);
        ok(unloaded && WaitForSingleObject(unloaded, 0) == WAIT_TIMEOUT,
           "the window manager of session %lu finished its teardown after a failed cutoff\n", id);
        if (fault) CloseHandle(fault);
        if (keep) CloseHandle(keep);
        if (retained) CloseHandle(retained);
        if (unloaded) CloseHandle(unloaded);
        RunSession(port, ownSession, &previous);
        RunSession(port, ownSession, &previous);
        NtClose(port);
    }
    SwDeviceClose(adapter);
    CloseHandle(enable);
}

typedef NTSTATUS (APIENTRY *PFN_OPEN_FROM_DEVICE_NAME)(D3DKMT_OPENADAPTERFROMDEVICENAME *);
typedef NTSTATUS (APIENTRY *PFN_ESCAPE)(const D3DKMT_ESCAPE *);
typedef NTSTATUS (APIENTRY *PFN_CLOSE_ADAPTER)(const D3DKMT_CLOSEADAPTER *);

static PFN_ESCAPE pEscape;

static D3DKMT_HANDLE OpenRemoteAdapter(PCWSTR instance, PFN_OPEN_FROM_DEVICE_NAME openFromDeviceName)
{
    D3DKMT_OPENADAPTERFROMDEVICENAME open = { 0 };
    WCHAR interfaces[512];
    DWORD wait;

    for (wait = 0; wait < 150; wait++)
    {
        if (CM_Get_Device_Interface_ListW((LPGUID)&GUID_DISPLAY_DEVICE_ARRIVAL, (DEVINSTID_W)instance, interfaces,
                                          ARRAYSIZE(interfaces), CM_GET_DEVICE_INTERFACE_LIST_PRESENT) == CR_SUCCESS &&
            interfaces[0])
        {
            open.pDeviceName = interfaces;
            if (NT_SUCCESS(openFromDeviceName(&open))) return open.hAdapter;
        }
        Sleep(100);
    }
    return 0;
}

static NTSTATUS ResizeRemoteDisplay(D3DKMT_HANDLE adapter, ULONG width, ULONG height)
{
    RDPVDD_ESCAPE request = { RDPVDD_ESCAPE_SET_MODE, width, height };
    D3DKMT_ESCAPE escape = { 0 };

    escape.hAdapter = adapter;
    escape.Type = D3DKMT_ESCAPE_DRIVERPRIVATE;
    escape.pPrivateDriverData = &request;
    escape.PrivateDriverDataSize = sizeof(request);
    return pEscape(&escape);
}

static BOOL WaitForDisplayReport(const STARTED_SESSION *session, DWORD stage, DISPLAY_REPORT *report)
{
    DISPLAY_REPORT read;
    HANDLE file;
    DWORD wait, bytes;
    BOOL success;

    ZeroMemory(report, sizeof(*report));
    for (wait = 0; wait < 300; wait++)
    {
        file = CreateFileW(session->ReportPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
        if (file != INVALID_HANDLE_VALUE)
        {
            success = ReadFile(file, &read, sizeof(read), &bytes, NULL) && bytes == sizeof(read);
            CloseHandle(file);
            if (success && read.SessionId == session->Id && read.ProcessId == session->ChildPid &&
                (read.Stage == stage || read.Stage == MAXDWORD))
            {
                *report = read;
                return read.Stage == stage;
            }
        }
        Sleep(100);
    }
    return FALSE;
}

static const char *DisplayDesktopNames[DISPLAY_DESKTOPS] = { "input desktop", "second desktop", "other window station" };

static void CheckDisplayDesktop(const DISPLAY_REPORT *report, ULONG index, PCSTR step, LONG expected,
                                ULONG width, ULONG height)
{
    const DISPLAY_DESKTOP_REPORT *desktop = &report->Desktop[index];

    ok(desktop->Received == expected, "%s, %s: %ld WM_DISPLAYCHANGE, expected %ld\n", step,
       DisplayDesktopNames[index], desktop->Received, expected);
    ok(desktop->QueriedRect.left == 0 && desktop->QueriedRect.top == 0 &&
       desktop->QueriedRect.right == (LONG)width && desktop->QueriedRect.bottom == (LONG)height,
       "%s, %s: desktop window %s, expected %lux%lu\n", step, DisplayDesktopNames[index],
       wine_dbgstr_rect(&desktop->QueriedRect), width, height);
}

static void CheckDisplayMessage(const DISPLAY_REPORT *report, ULONG index, PCSTR step, ULONG width, ULONG height)
{
    const DISPLAY_DESKTOP_REPORT *desktop = &report->Desktop[index];

    ok(desktop->Bits == report->ModeBits && desktop->Size == (DWORD)MAKELPARAM(width, height),
       "%s, %s: WM_DISPLAYCHANGE %lu %ux%u, expected %lu %lux%lu\n", step, DisplayDesktopNames[index],
       desktop->Bits, LOWORD(desktop->Size), HIWORD(desktop->Size), report->ModeBits, width, height);
    ok(desktop->MessageRect.right - desktop->MessageRect.left == (LONG)width &&
       desktop->MessageRect.bottom - desktop->MessageRect.top == (LONG)height,
       "%s, %s: desktop window %s at WM_DISPLAYCHANGE, expected %lux%lu\n", step, DisplayDesktopNames[index],
       wine_dbgstr_rect(&desktop->MessageRect), width, height);
}

START_TEST(SessionDisplayChange)
{
    static const WCHAR instance[] = L"SWD\\RemoteDisplayEnum\\RdpVdd_RemoteDisplay&NewSession_D";
    STARTED_SESSION session = { MAXULONG };
    PFN_OPEN_FROM_DEVICE_NAME openFromDeviceName;
    PFN_CLOSE_ADAPTER closeAdapter;
    D3DKMT_CLOSEADAPTER close;
    D3DKMT_HANDLE remote = 0;
    DISPLAY_REPORT report = { 0 };
    HSWDEVICE adapter;
    HANDLE port = NULL, step = NULL;
    HMODULE gdi;
    WCHAR name[64];
    DWORD ownSession = 0;
    ULONG width, height;
    NTSTATUS status;

    gdi = LoadLibraryW(L"gdi32.dll");
    openFromDeviceName = (PFN_OPEN_FROM_DEVICE_NAME)GetProcAddress(gdi, "D3DKMTOpenAdapterFromDeviceName");
    pEscape = (PFN_ESCAPE)GetProcAddress(gdi, "D3DKMTEscape");
    closeAdapter = (PFN_CLOSE_ADAPTER)GetProcAddress(gdi, "D3DKMTCloseAdapter");
    ok(openFromDeviceName && pEscape && closeAdapter, "gdi32 has no D3DKMT open, escape or close\n");
    if (!openFromDeviceName || !pEscape || !closeAdapter) return;

    ProcessIdToSessionId(GetCurrentProcessId(), &ownSession);
    adapter = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession_D");
    if (!adapter) return;
    status = SmConnectToSm(NULL, NULL, 0, &port);
    ok(status == STATUS_SUCCESS, "SmConnectToSm returned 0x%lx\n", status);
    if (!NT_SUCCESS(status)) goto done;
    if (!StartExtraSessionImage(port, ownSession, &session, L"session_display.exe")) goto stop;
    DisplayStepEventName(name, session.Id);
    step = CreateEventW(NULL, FALSE, FALSE, name);
    ok(step != NULL, "could not create the display step event: %lu\n", GetLastError());
    if (!step) goto stop;

    if (!WaitForDisplayReport(&session, 1, &report))
    {
        ok(0, "the display child of session %lu did not set up (stage %lu, error %lu)\n",
           session.Id, report.Stage, report.Error);
        goto stop;
    }
    trace("session %lu: %lu remote display(s), %lux%lu %lu bpp, %lu mode(s)\n", session.Id, report.RemoteCount,
          report.ModeWidth, report.ModeHeight, report.ModeBits, report.ModeCount);
    ok(report.RemoteCount == 1, "session %lu sees %lu remote displays\n", session.Id, report.RemoteCount);
    ok(report.ModeCount == 1, "the remote display of session %lu lists %lu modes\n", session.Id, report.ModeCount);
    width = report.ModeWidth;
    height = report.ModeHeight;
    ok(width != 0 && height != 0, "session %lu has no current display mode\n", session.Id);
    if (report.RemoteCount != 1 || !width || !height) goto stop;
    CheckDisplayDesktop(&report, DISPLAY_INPUT, "setup", 0, width, height);
    CheckDisplayDesktop(&report, DISPLAY_SECOND, "setup", 0, width, height);
    CheckDisplayDesktop(&report, DISPLAY_OTHER, "setup", 0, width, height);

    remote = OpenRemoteAdapter(instance, openFromDeviceName);
    ok(remote != 0, "session %lu could not open the remote adapter of session %lu\n", ownSession, session.Id);
    if (!remote) goto stop;

    ok_hex(ResizeRemoteDisplay(remote, 800, 600), STATUS_SUCCESS);
    SetEvent(step);
    if (!WaitForDisplayReport(&session, 2, &report))
    {
        ok(0, "no report after the first resize\n");
        goto stop;
    }
    ok(report.ModeWidth == 800 && report.ModeHeight == 600, "session %lu is at %lux%lu after the first resize\n",
       session.Id, report.ModeWidth, report.ModeHeight);
    ok(report.ModeCount == 1, "the remote display lists %lu modes after the first resize\n", report.ModeCount);
    CheckDisplayDesktop(&report, DISPLAY_INPUT, "resize", 1, 800, 600);
    if (report.Desktop[DISPLAY_INPUT].Received == 1) CheckDisplayMessage(&report, DISPLAY_INPUT, "resize", 800, 600);
    CheckDisplayDesktop(&report, DISPLAY_SECOND, "resize", 0, 800, 600);
    CheckDisplayDesktop(&report, DISPLAY_OTHER, "resize", 0, 800, 600);

    SetEvent(step);
    if (!WaitForDisplayReport(&session, 3, &report))
    {
        ok(0, "no report after switching to the second desktop\n");
        goto stop;
    }
    ok(report.Switched, "switching to the second desktop failed\n");
    CheckDisplayDesktop(&report, DISPLAY_INPUT, "switch to the second desktop", 1, 800, 600);
    CheckDisplayDesktop(&report, DISPLAY_SECOND, "switch to the second desktop", 1, 800, 600);
    if (report.Desktop[DISPLAY_SECOND].Received == 1)
        CheckDisplayMessage(&report, DISPLAY_SECOND, "switch to the second desktop", 800, 600);
    CheckDisplayDesktop(&report, DISPLAY_OTHER, "switch to the second desktop", 0, 800, 600);

    ok_hex(ResizeRemoteDisplay(remote, 1280, 800), STATUS_SUCCESS);
    SetEvent(step);
    if (!WaitForDisplayReport(&session, 4, &report))
    {
        ok(0, "no report after the second resize\n");
        goto stop;
    }
    ok(report.ModeWidth == 1280 && report.ModeHeight == 800, "session %lu is at %lux%lu after the second resize\n",
       session.Id, report.ModeWidth, report.ModeHeight);
    CheckDisplayDesktop(&report, DISPLAY_INPUT, "resize on the second desktop", 1, 1280, 800);
    CheckDisplayDesktop(&report, DISPLAY_SECOND, "resize on the second desktop", 2, 1280, 800);
    if (report.Desktop[DISPLAY_SECOND].Received == 2)
        CheckDisplayMessage(&report, DISPLAY_SECOND, "resize on the second desktop", 1280, 800);
    CheckDisplayDesktop(&report, DISPLAY_OTHER, "resize on the second desktop", 0, 1280, 800);

    SetEvent(step);
    if (!WaitForDisplayReport(&session, 5, &report))
    {
        ok(0, "no report after switching back\n");
        goto stop;
    }
    ok(report.Switched, "switching between the desktops failed\n");
    CheckDisplayDesktop(&report, DISPLAY_INPUT, "switch back", 2, 1280, 800);
    if (report.Desktop[DISPLAY_INPUT].Received == 2)
        CheckDisplayMessage(&report, DISPLAY_INPUT, "switch back", 1280, 800);
    CheckDisplayDesktop(&report, DISPLAY_SECOND, "switch back", 2, 1280, 800);
    CheckDisplayDesktop(&report, DISPLAY_OTHER, "switch back", 0, 1280, 800);

stop:
    if (remote)
    {
        close.hAdapter = remote;
        ok_hex(closeAdapter(&close), STATUS_SUCCESS);
    }
    StopExtraSession(port, &session);
    if (step) CloseHandle(step);
    NtClose(port);
done:
    SwDeviceClose(adapter);
}

static HANDLE CreateSessionSignal(PCWSTR prefix, ULONG sessionId)
{
    WCHAR name[96];
    HANDLE event;

    _snwprintf(name, ARRAYSIZE(name), L"Global\\%ls-%lu", prefix, sessionId);
    name[ARRAYSIZE(name) - 1] = 0;
    event = CreateEventW(NULL, TRUE, FALSE, name);
    ok(event != NULL, "creating %ls failed: %lu\n", name, GetLastError());
    return event;
}

static BOOL SignalWait(HANDLE event, DWORD timeout)
{
    return event && WaitForSingleObject(event, timeout) == WAIT_OBJECT_0;
}

START_TEST(RetireCascade)
{
    STARTED_SESSION session = { MAXULONG };
    SESSION_CHILD_REPORT report;
    HSWDEVICE adapter;
    HANDLE enable, keep, port = NULL, cascade, sealed, unloaded;
    ULONG previous = MAXULONG, id;
    DWORD ownSession = 0;
    NTSTATUS status;

    ProcessIdToSessionId(GetCurrentProcessId(), &ownSession);
    enable = CreateEventW(NULL, TRUE, FALSE, L"Global\\LiberNTWin32RetireEnable");
    ok(enable != NULL, "could not create the retirement enable event: %lu\n", GetLastError());
    if (!enable) return;
    keep = OpenEventW(SYNCHRONIZE, FALSE, L"Global\\LiberNTWin32RetireKeepStation");
    ok(keep == NULL, "a station survivor is armed in this boot\n");
    if (keep) CloseHandle(keep);
    adapter = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession");
    if (!adapter) { CloseHandle(enable); return; }
    status = SmConnectToSm(NULL, NULL, 0, &port);
    ok(status == STATUS_SUCCESS, "SmConnectToSm returned 0x%lx\n", status);
    if (NT_SUCCESS(status))
    {
        if (StartReporting(port, ownSession, &session, &report))
        {
            id = session.Id;
            cascade = CreateSessionSignal(L"LiberNTRetireCascade", id);
            sealed = CreateSessionSignal(L"LiberNTWin32RetireSealed", id);
            unloaded = CreateSessionSignal(L"LiberNTWin32kUnloaded", id);
            StopExtraSession(port, &session);
            ok(SignalWait(sealed, 60000), "the cutoff of session %lu did not seal\n", id);
            ok(SignalWait(cascade, 0),
               "no station of session %lu was queued by the cleanup of its desktop during the cutoff and drained with one "
               "cleanup and one free before the seal\n", id);
            ok(SignalWait(unloaded, 60000), "the window manager of session %lu did not unload\n", id);
            if (cascade) CloseHandle(cascade);
            if (sealed) CloseHandle(sealed);
            if (unloaded) CloseHandle(unloaded);
        }
        RunSession(port, ownSession, &previous);
        NtClose(port);
    }
    SwDeviceClose(adapter);
    CloseHandle(enable);
}

START_TEST(RetireSwitchOn)
{
    static const WCHAR instance[] = L"SWD\\RemoteDisplayEnum\\RdpVdd_RemoteDisplay&NewSession_D";
    STARTED_SESSION session = { MAXULONG };
    PFN_OPEN_FROM_DEVICE_NAME openFromDeviceName;
    PFN_CLOSE_ADAPTER closeAdapter;
    D3DKMT_CLOSEADAPTER close;
    D3DKMT_HANDLE remote = 0;
    DISPLAY_REPORT report = { 0 };
    HSWDEVICE adapter;
    HANDLE enable, port = NULL, step = NULL, sealed = NULL, unloaded = NULL, retained = NULL, denied, leaked, admitted, refused, probe;
    HMODULE gdi;
    HDESK desktop;
    WCHAR name[64];
    DWORD ownSession = 0;
    ULONG id = MAXULONG;
    BOOL participating;
    NTSTATUS status;

    enable = OpenEventW(SYNCHRONIZE, FALSE, L"Global\\LiberNTWin32RetireEnable");
    ok(enable == NULL, "the retirement enable event exists in this boot\n");
    if (enable) CloseHandle(enable);
    gdi = LoadLibraryW(L"gdi32.dll");
    openFromDeviceName = (PFN_OPEN_FROM_DEVICE_NAME)GetProcAddress(gdi, "D3DKMTOpenAdapterFromDeviceName");
    pEscape = (PFN_ESCAPE)GetProcAddress(gdi, "D3DKMTEscape");
    closeAdapter = (PFN_CLOSE_ADAPTER)GetProcAddress(gdi, "D3DKMTCloseAdapter");
    ok(openFromDeviceName && pEscape && closeAdapter, "gdi32 has no D3DKMT open, escape or close\n");
    if (!openFromDeviceName || !pEscape || !closeAdapter) return;

    ProcessIdToSessionId(GetCurrentProcessId(), &ownSession);
    denied = CreateSessionSignal(L"LiberNTParseAttachDenied", ownSession);
    leaked = CreateSessionSignal(L"LiberNTParseAttachLeaked", ownSession);
    admitted = CreateSessionSignal(L"LiberNTParseOwnerAdmitted", ownSession);
    refused = CreateSessionSignal(L"LiberNTParseOwnerRefused", ownSession);
    _snwprintf(name, ARRAYSIZE(name), L"Global\\LiberNTParseAttachProbe-%lu", ownSession);
    name[ARRAYSIZE(name) - 1] = 0;
    probe = CreateEventW(NULL, FALSE, TRUE, name);
    ok(probe != NULL, "could not create the probe trigger of session %lu: %lu\n", ownSession, GetLastError());
    desktop = OpenDesktopW(L"Default", 0, FALSE, DESKTOP_READOBJECTS);
    ok(desktop != NULL, "could not open the Default desktop of session %lu: %lu\n", ownSession, GetLastError());
    if (desktop) CloseDesktop(desktop);
    participating = probe && WaitForSingleObject(probe, 0) == WAIT_TIMEOUT;
    if (participating)
    {
        ok(SignalWait(denied, 0) && !SignalWait(leaked, 0),
           "an attached lookup through the boot station of session %lu was not refused\n", ownSession);
        ok(SignalWait(admitted, 0) && !SignalWait(refused, 0),
           "the owner lookup through the boot station of session %lu was not admitted\n", ownSession);
    }
    else
    {
        ok(!SignalWait(denied, 0) && !SignalWait(leaked, 0) && !SignalWait(admitted, 0) && !SignalWait(refused, 0),
           "the probe of session %lu reported without taking its trigger\n", ownSession);
    }
    if (denied) CloseHandle(denied);
    if (leaked) CloseHandle(leaked);
    if (admitted) CloseHandle(admitted);
    if (refused) CloseHandle(refused);
    if (probe) CloseHandle(probe);
    if (!participating)
    {
        skip("window manager retirement is not enabled at boot\n");
        return;
    }
    adapter = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession_D");
    if (!adapter) return;
    status = SmConnectToSm(NULL, NULL, 0, &port);
    ok(status == STATUS_SUCCESS, "SmConnectToSm returned 0x%lx\n", status);
    if (!NT_SUCCESS(status)) goto done;
    if (!StartExtraSessionImage(port, ownSession, &session, L"session_display.exe")) goto stop;
    id = session.Id;
    sealed = CreateSessionSignal(L"LiberNTWin32RetireSealed", id);
    unloaded = CreateSessionSignal(L"LiberNTWin32kUnloaded", id);
    retained = CreateSessionSignal(L"LiberNTWin32DriverObjectRetained", id);

    DisplayStepEventName(name, id);
    step = CreateEventW(NULL, FALSE, FALSE, name);
    ok(step != NULL, "could not create the display step event: %lu\n", GetLastError());
    if (!step) goto stop;
    if (!WaitForDisplayReport(&session, 1, &report))
    {
        ok(0, "the display child of session %lu did not set up (stage %lu, error %lu)\n", id, report.Stage, report.Error);
        goto stop;
    }
    ok(report.RemoteCount == 1 && report.ModeWidth && report.ModeHeight, "session %lu sees %lu remote displays at %lux%lu\n",
       id, report.RemoteCount, report.ModeWidth, report.ModeHeight);
    remote = OpenRemoteAdapter(instance, openFromDeviceName);
    ok(remote != 0, "session %lu could not open the remote adapter of session %lu\n", ownSession, id);
    if (!remote) goto stop;
    ok_hex(ResizeRemoteDisplay(remote, 800, 600), STATUS_SUCCESS);
    SetEvent(step);
    if (!WaitForDisplayReport(&session, 2, &report))
    {
        ok(0, "no report after the resize\n");
        goto stop;
    }
    ok(report.ModeWidth == 800 && report.ModeHeight == 600, "session %lu is at %lux%lu after the resize\n", id,
       report.ModeWidth, report.ModeHeight);
    CheckDisplayDesktop(&report, DISPLAY_INPUT, "resize", 1, 800, 600);
    if (report.Desktop[DISPLAY_INPUT].Received == 1) CheckDisplayMessage(&report, DISPLAY_INPUT, "resize", 800, 600);
    CheckDisplayDesktop(&report, DISPLAY_SECOND, "resize", 0, 800, 600);
    CheckDisplayDesktop(&report, DISPLAY_OTHER, "resize", 0, 800, 600);

stop:
    if (remote)
    {
        close.hAdapter = remote;
        ok_hex(closeAdapter(&close), STATUS_SUCCESS);
    }
    if (StopExtraSession(port, &session))
    {
        ok(SignalWait(sealed, 60000), "the window manager retirement of session %lu did not seal\n", id);
        ok(SignalWait(unloaded, 60000), "the window manager of session %lu did not unload\n", id);
        ok(!SignalWait(retained, 0), "session %lu retained its window manager after a clean teardown\n", id);
    }
    if (step) CloseHandle(step);
    if (sealed) CloseHandle(sealed);
    if (unloaded) CloseHandle(unloaded);
    if (retained) CloseHandle(retained);
    NtClose(port);
done:
    SwDeviceClose(adapter);
}

static BOOL ReadClassReport(PCWSTR path, DWORD pid, CLASS_CHILD_REPORT *report)
{
    HANDLE file;
    DWORD read;
    BOOL success;

    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    success = ReadFile(file, report, sizeof(*report), &read, NULL);
    CloseHandle(file);
    return success && read == sizeof(*report) && report->ProcessId == pid && report->Sequence > 0;
}

static BOOL WaitForClassReport(PCWSTR path, DWORD pid, CLASS_CHILD_REPORT *report)
{
    DWORD wait;

    for (wait = 0; wait < 600; ++wait)
    {
        if (ReadClassReport(path, pid, report)) return TRUE;
        Sleep(100);
    }
    return FALSE;
}

static HANDLE StartClassChild(PCWSTR mode, WCHAR reportPath[MAX_PATH], DWORD *pid)
{
    WCHAR path[MAX_PATH], command[2 * MAX_PATH], nonce[SESSION_REPORT_NONCE_LENGTH + 1], *name;
    STARTUPINFOW startup = { sizeof(startup) };
    PROCESS_INFORMATION process;
    ULONG random[4];
    DWORD length;

    length = GetModuleFileNameW(NULL, path, ARRAYSIZE(path));
    if (!length || length >= ARRAYSIZE(path) || !(name = wcsrchr(path, L'\\')) ||
        ARRAYSIZE(path) - (name + 1 - path) <= wcslen(L"session_comchild.exe"))
        return NULL;
    lstrcpyW(name + 1, L"session_comchild.exe");
    if (!RtlGenRandom(random, sizeof(random))) return NULL;
    _snwprintf(nonce, ARRAYSIZE(nonce), L"%08lx%08lx%08lx%08lx", random[0], random[1], random[2], random[3]);
    if (!ChildReportPath(reportPath, nonce)) return NULL;
    _snwprintf(command, ARRAYSIZE(command), L"\"%ls\" %ls %ls", path, nonce, mode);
    if (!CreateProcessW(path, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process)) return NULL;
    CloseHandle(process.hThread);
    *pid = process.dwProcessId;
    return process.hProcess;
}

static void FormatGuid(const GUID *guid, WCHAR text[39])
{
    _snwprintf(text, 39, L"{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", guid->Data1, guid->Data2,
               guid->Data3, guid->Data4[0], guid->Data4[1], guid->Data4[2], guid->Data4[3], guid->Data4[4],
               guid->Data4[5], guid->Data4[6], guid->Data4[7]);
}

static const struct
{
    const CLSID *Clsid;
    const GUID *AppId;
    PCWSTR Name;
    PCWSTR Value;
} ClassConfigs[] =
{
    { &CLSID_ServiceClass, &APPID_ServiceClass, L"LocalService", CLASS_SERVICE_NAME },
    { &CLSID_InteractiveClass, &APPID_InteractiveClass, L"RunAs", L"Interactive User" },
    { &CLSID_SystemClass, &APPID_SystemClass, L"RunAs", L"NT AUTHORITY\\SYSTEM" },
};

static void ClassKeyPaths(ULONG index, WCHAR clsidKey[MAX_PATH], WCHAR appidKey[MAX_PATH], WCHAR appid[39])
{
    WCHAR clsid[39];

    FormatGuid(ClassConfigs[index].Clsid, clsid);
    FormatGuid(ClassConfigs[index].AppId, appid);
    _snwprintf(clsidKey, MAX_PATH, L"Software\\Classes\\CLSID\\%ls", clsid);
    _snwprintf(appidKey, MAX_PATH, L"Software\\Classes\\AppID\\%ls", appid);
}

static BOOL SetClassValue(PCWSTR keyPath, PCWSTR name, PCWSTR value)
{
    HKEY key;
    LONG error;

    error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, keyPath, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL);
    if (error == ERROR_SUCCESS)
    {
        error = RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *)value, (DWORD)((wcslen(value) + 1) * sizeof(WCHAR)));
        RegCloseKey(key);
    }
    ok(error == ERROR_SUCCESS, "could not set %ls in %ls: %ld\n", name, keyPath, error);
    return error == ERROR_SUCCESS;
}

static BOOL StopClassService(BOOL remove)
{
    SERVICE_STATUS status;
    SC_HANDLE manager, service;
    DWORD wait;
    BOOL stopped = FALSE;

    if ((manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT)))
    {
        if ((service = OpenServiceW(manager, CLASS_SERVICE_NAME, SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE)))
        {
            ControlService(service, SERVICE_CONTROL_STOP, &status);
            for (wait = 0; wait < 100 && QueryServiceStatus(service, &status) && status.dwCurrentState != SERVICE_STOPPED;
                 wait++)
                Sleep(100);
            stopped = QueryServiceStatus(service, &status) && status.dwCurrentState == SERVICE_STOPPED;
            if (remove) DeleteService(service);
            CloseServiceHandle(service);
        }
        CloseServiceHandle(manager);
    }
    return stopped;
}

static void RemoveClassService(void)
{
    WCHAR clsidKey[MAX_PATH], appidKey[MAX_PATH], appid[39];

    ULONG index;

    StopClassService(TRUE);
    for (index = 0; index < ARRAYSIZE(ClassConfigs); index++)
    {
        ClassKeyPaths(index, clsidKey, appidKey, appid);
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, clsidKey);
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, appidKey);
    }
}

static BOOL InstallClassService(void)
{
    WCHAR path[MAX_PATH], command[MAX_PATH + 16], clsidKey[MAX_PATH], appidKey[MAX_PATH], appid[39], *name;
    SC_HANDLE manager, service = NULL;
    DWORD length;
    ULONG index;

    RemoveClassService();
    length = GetModuleFileNameW(NULL, path, ARRAYSIZE(path));
    if (!length || length >= ARRAYSIZE(path) || !(name = wcsrchr(path, L'\\')) ||
        ARRAYSIZE(path) - (name + 1 - path) <= wcslen(L"session_comchild.exe"))
        return FALSE;
    lstrcpyW(name + 1, L"session_comchild.exe");
    _snwprintf(command, ARRAYSIZE(command), L"\"%ls\" service", path);
    if ((manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE)))
    {
        service = CreateServiceW(manager, CLASS_SERVICE_NAME, CLASS_SERVICE_NAME, SERVICE_QUERY_STATUS,
                                 SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, command, NULL,
                                 NULL, NULL, NULL, NULL);
        ok(service != NULL, "could not create the class service: %lu\n", GetLastError());
        if (service) CloseServiceHandle(service);
        CloseServiceHandle(manager);
    }
    else
        ok(0, "could not open the service manager: %lu\n", GetLastError());
    if (!service) return FALSE;
    for (index = 0; index < ARRAYSIZE(ClassConfigs); index++)
    {
        ClassKeyPaths(index, clsidKey, appidKey, appid);
        if (!SetClassValue(clsidKey, L"AppID", appid) ||
            !SetClassValue(appidKey, ClassConfigs[index].Name, ClassConfigs[index].Value))
            return FALSE;
    }
    return TRUE;
}

static void CheckServiceLookup(const CLASS_CHILD_REPORT *report, PCWSTR where)
{
    ok(report->Service.Get == S_OK && report->Service.Create == S_OK,
       "the configured local service class looked up %ls returned 0x%08lx, its instance 0x%08lx\n", where,
       report->Service.Get, report->Service.Create);
    if (report->Service.Get == S_OK && report->Service.Create == S_OK)
        ok(report->Service.ServerSession == 0, "the configured local service class looked up %ls was served by "
           "process %lu in session %lu\n", where, report->Service.ServerPid, report->Service.ServerSession);
    ok(report->ServiceRunning.Get == S_OK && report->ServiceRunning.Create == S_OK &&
       report->ServiceRunning.ServerPid == report->Service.ServerPid && report->ServiceRunning.ServerSession == 0,
       "the running local service looked up again %ls returned 0x%08lx, served by process %lu in session %lu, first by "
       "%lu\n", where, report->ServiceRunning.Get, report->ServiceRunning.ServerPid,
       report->ServiceRunning.ServerSession, report->Service.ServerPid);
}

static void CheckSystemLookup(const CLASS_CHILD_REPORT *report, PCWSTR where)
{
    ok(report->System.Get == S_OK && report->System.Create == S_OK && report->System.ServerSession == 0 &&
       report->System.ServerPid == report->Service.ServerPid,
       "a class run as SYSTEM looked up %ls from the running service returned 0x%08lx, served by process %lu in "
       "session %lu, the service is %lu\n", where, report->System.Get, report->System.ServerPid,
       report->System.ServerSession, report->Service.ServerPid);
}

START_TEST(ClassSession)
{
    STARTED_SESSION session = { MAXULONG };
    CLASS_CHILD_REPORT registered, same, other, decoyed;
    WCHAR registeredPath[MAX_PATH], samePath[MAX_PATH], decoyPath[MAX_PATH];
    HANDLE registrant, client, decoy = NULL, port = NULL;
    HSWDEVICE adapter;
    DWORD ownSession = 0, registrantPid = 0, clientPid = 0, decoyPid = 0;
    NTSTATUS status;

    ProcessIdToSessionId(GetCurrentProcessId(), &ownSession);
    if (!InstallClassService()) goto done;
    registrant = StartClassChild(L"reg", registeredPath, &registrantPid);
    ok(registrant != NULL, "could not start the registering child: %lu\n", GetLastError());
    if (!registrant) goto done;
    if (!WaitForClassReport(registeredPath, registrantPid, &registered))
    {
        ok(0, "the registering child wrote no report\n");
        goto registered;
    }
    ok(registered.Register == S_OK && registered.SessionId == ownSession,
       "the class registration in session %lu returned 0x%08lx\n", registered.SessionId, registered.Register);
    if (registered.Register != S_OK) goto registered;

    client = StartClassChild(L"get", samePath, &clientPid);
    ok(client != NULL, "could not start the same-session client: %lu\n", GetLastError());
    if (client)
    {
        if (WaitForClassReport(samePath, clientPid, &same))
        {
            ok(same.Session.Get == S_OK && same.Session.Create == S_OK,
               "a client in the registering session %lu got 0x%08lx, its instance 0x%08lx\n", same.SessionId,
               same.Session.Get, same.Session.Create);
            ok(same.Session.ServerPid == registrantPid && same.Session.ServerSession == ownSession,
               "a client in session %lu was served by process %lu in session %lu, the registrant is %lu\n",
               same.SessionId, same.Session.ServerPid, same.Session.ServerSession, registrantPid);
            ok(same.Interactive.Get == S_OK && same.Interactive.Create == S_OK &&
               same.Interactive.ServerPid == registrantPid && same.Interactive.ServerSession == ownSession,
               "an interactive user class looked up in its registering session %lu got 0x%08lx, served by process %lu "
               "in session %lu, the registrant is %lu\n", same.SessionId, same.Interactive.Get,
               same.Interactive.ServerPid, same.Interactive.ServerSession, registrantPid);
            CheckServiceLookup(&same, L"from the registering session");
            CheckSystemLookup(&same, L"from the registering session");
        }
        else
            ok(0, "the same-session client wrote no report\n");
        WaitForSingleObject(client, 10000);
        CloseHandle(client);
        DeleteFileW(samePath);
    }

    ok(StopClassService(FALSE), "the class service did not stop\n");
    decoy = StartClassChild(L"decoy", decoyPath, &decoyPid);
    ok(decoy != NULL, "could not start the decoy registrant: %lu\n", GetLastError());
    if (!decoy) goto registered;
    if (!WaitForClassReport(decoyPath, decoyPid, &decoyed) || decoyed.Register != S_OK)
    {
        ok(0, "an ordinary process could not register the service class in session %lu\n", ownSession);
        goto registered;
    }

    adapter = CreateNewSessionAdapter(L"RdpVdd_RemoteDisplay&NewSession");
    if (!adapter) goto registered;
    status = SmConnectToSm(NULL, NULL, 0, &port);
    ok(status == STATUS_SUCCESS, "SmConnectToSm returned 0x%lx\n", status);
    if (NT_SUCCESS(status))
    {
        if (StartExtraSessionImage(port, ownSession, &session, L"session_comchild.exe"))
        {
            if (WaitForClassReport(session.ReportPath, session.ChildPid, &other))
            {
                ok(other.SessionId == session.Id, "the client reported session %lu, started in %lu\n", other.SessionId,
                   session.Id);
                ok(other.Session.Get == REGDB_E_CLASSNOTREG,
                   "a client in session %lu got 0x%08lx for a class registered only in session %lu, served by process "
                   "%lu in session %lu\n", other.SessionId, other.Session.Get, ownSession, other.Session.ServerPid,
                   other.Session.ServerSession);
                CheckServiceLookup(&other, L"from another session");
                ok(other.Interactive.Get == REGDB_E_CLASSNOTREG,
                   "a client in session %lu got 0x%08lx for an interactive user class registered only in session %lu, "
                   "served by process %lu in session %lu\n", other.SessionId, other.Interactive.Get, ownSession,
                   other.Interactive.ServerPid, other.Interactive.ServerSession);
                CheckSystemLookup(&other, L"from another session");
                ok(other.Service.ServerPid != decoyPid,
                   "a client in session %lu reached the ordinary registration of the service class in session %lu\n",
                   other.SessionId, ownSession);
            }
            else
                ok(0, "the client in session %lu wrote no report\n", session.Id);
        }
        StopExtraSession(port, &session);
        NtClose(port);
    }
    SwDeviceClose(adapter);

registered:
    if (decoy)
    {
        TerminateProcess(decoy, 0);
        WaitForSingleObject(decoy, 10000);
        CloseHandle(decoy);
        DeleteFileW(decoyPath);
    }
    TerminateProcess(registrant, 0);
    WaitForSingleObject(registrant, 10000);
    CloseHandle(registrant);
    DeleteFileW(registeredPath);
done:
    RemoveClassService();
}
