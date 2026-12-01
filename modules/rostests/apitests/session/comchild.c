/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Register and look up local server class objects for the session API test
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <stdio.h>
#include "class_report.h"

static SERVICE_STATUS_HANDLE ServiceHandle;
static HANDLE ServiceStop;

static DWORD CurrentSession(void)
{
    DWORD Id = MAXDWORD;

    ProcessIdToSessionId(GetCurrentProcessId(), &Id);
    return Id;
}

static HRESULT WINAPI Factory_QueryInterface(IClassFactory *This, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory))
    {
        *ppv = This;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Factory_AddRef(IClassFactory *This)
{
    return 2;
}

static ULONG WINAPI Factory_Release(IClassFactory *This)
{
    return 1;
}

static HRESULT WINAPI Factory_CreateInstance(IClassFactory *This, IUnknown *Outer, REFIID riid, void **ppv)
{
    DWORD Identity[2] = { GetCurrentProcessId(), CurrentSession() };
    IStream *Stream;
    HRESULT hr;

    *ppv = NULL;
    if (Outer)
        return CLASS_E_NOAGGREGATION;
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    if (FAILED(hr))
        return hr;
    hr = IStream_Write(Stream, Identity, sizeof(Identity), NULL);
    if (SUCCEEDED(hr))
        hr = IStream_QueryInterface(Stream, riid, ppv);
    IStream_Release(Stream);
    return hr;
}

static HRESULT WINAPI Factory_LockServer(IClassFactory *This, BOOL Lock)
{
    return S_OK;
}

static IClassFactoryVtbl FactoryVtbl = { Factory_QueryInterface, Factory_AddRef, Factory_Release,
                                         Factory_CreateInstance, Factory_LockServer };
static IClassFactory Factory = { &FactoryVtbl };

static void LookUp(REFCLSID Clsid, CLASS_LOOKUP *Lookup)
{
    IClassFactory *Remote = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = { { 0 } };
    DWORD Identity[2] = { 0, MAXDWORD };
    ULONG Read = 0;

    Lookup->Create = E_PENDING;
    Lookup->Get = CoGetClassObject(Clsid, CLSCTX_LOCAL_SERVER, NULL, &IID_IClassFactory, (void **)&Remote);
    if (FAILED(Lookup->Get))
        return;
    Lookup->Create = IClassFactory_CreateInstance(Remote, NULL, &IID_IStream, (void **)&Stream);
    if (SUCCEEDED(Lookup->Create))
    {
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
        if (FAILED(IStream_Read(Stream, Identity, sizeof(Identity), &Read)) || Read != sizeof(Identity))
            Lookup->Create = E_UNEXPECTED;
        IStream_Release(Stream);
    }
    Lookup->ServerPid = Identity[0];
    Lookup->ServerSession = Identity[1];
    IClassFactory_Release(Remote);
}

static BOOL WriteReport(PCWSTR Path, CLASS_CHILD_REPORT *Report)
{
    DWORD Written;
    HANDLE File;
    BOOL Success;

    Report->Sequence++;
    File = CreateFileW(Path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = WriteFile(File, Report, sizeof(*Report), &Written, NULL) && Written == sizeof(*Report);
    CloseHandle(File);
    return Success;
}

static void SetServiceState(DWORD State)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_OWN_PROCESS, State, State == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP : 0 };

    SetServiceStatus(ServiceHandle, &Status);
}

static DWORD WINAPI ServiceControl(DWORD Control, DWORD Type, PVOID Data, PVOID Context)
{
    if (Control != SERVICE_CONTROL_STOP)
        return ERROR_CALL_NOT_IMPLEMENTED;
    SetServiceState(SERVICE_STOP_PENDING);
    SetEvent(ServiceStop);
    return NO_ERROR;
}

static void WINAPI ServiceMain(DWORD Argc, PWSTR *Argv)
{
    DWORD Cookie = 0, SystemCookie = 0;
    HRESULT hr;

    if (!(ServiceHandle = RegisterServiceCtrlHandlerExW(CLASS_SERVICE_NAME, ServiceControl, NULL)))
        return;
    ServiceStop = CreateEventW(NULL, TRUE, FALSE, NULL);
    hr = ServiceStop ? CoInitializeEx(NULL, COINIT_MULTITHREADED) : E_OUTOFMEMORY;
    if (SUCCEEDED(hr))
    {
        hr = CoRegisterClassObject(&CLSID_ServiceClass, (IUnknown *)&Factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE,
                                   &Cookie);
        if (SUCCEEDED(hr))
            hr = CoRegisterClassObject(&CLSID_SystemClass, (IUnknown *)&Factory, CLSCTX_LOCAL_SERVER,
                                       REGCLS_MULTIPLEUSE, &SystemCookie);
        if (SUCCEEDED(hr))
        {
            SetServiceState(SERVICE_RUNNING);
            WaitForSingleObject(ServiceStop, INFINITE);
        }
        if (SystemCookie) CoRevokeClassObject(SystemCookie);
        if (Cookie) CoRevokeClassObject(Cookie);
        CoUninitialize();
    }
    SetServiceState(SERVICE_STOPPED);
}

int WINAPI wWinMain(HINSTANCE Instance, HINSTANCE Previous, LPWSTR CommandLine, int Show)
{
    static const SERVICE_TABLE_ENTRYW Services[] = { { CLASS_SERVICE_NAME, ServiceMain }, { NULL, NULL } };
    CLASS_CHILD_REPORT Report = { 0 };
    WCHAR Nonce[SESSION_REPORT_NONCE_LENGTH + 1], Path[MAX_PATH];
    PCWSTR Mode;
    DWORD Cookie = 0, InteractiveCookie = 0;
    HRESULT hr;

    if (!wcscmp(CommandLine, L"service"))
        return StartServiceCtrlDispatcherW(Services) ? 0 : 1;

    lstrcpynW(Nonce, CommandLine, ARRAYSIZE(Nonce));
    Mode = CommandLine + wcslen(Nonce);
    while (*Mode == L' ')
        Mode++;
    Report.ProcessId = GetCurrentProcessId();
    Report.SessionId = CurrentSession();
    Report.Register = E_PENDING;
    if (!ChildReportPath(Path, Nonce))
        return 1;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr))
    {
        Report.Register = Report.Session.Get = Report.Service.Get = hr;
        WriteReport(Path, &Report);
        return 1;
    }
    if (!wcscmp(Mode, L"reg") || !wcscmp(Mode, L"decoy"))
    {
        Report.Register = CoRegisterClassObject(!wcscmp(Mode, L"reg") ? &CLSID_SessionClass : &CLSID_ServiceClass,
                                                (IUnknown *)&Factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &Cookie);
        if (SUCCEEDED(Report.Register) && !wcscmp(Mode, L"reg"))
            Report.Register = CoRegisterClassObject(&CLSID_InteractiveClass, (IUnknown *)&Factory, CLSCTX_LOCAL_SERVER,
                                                    REGCLS_MULTIPLEUSE, &InteractiveCookie);
        WriteReport(Path, &Report);
        Sleep(INFINITE);
    }
    LookUp(&CLSID_SessionClass, &Report.Session);
    LookUp(&CLSID_InteractiveClass, &Report.Interactive);
    LookUp(&CLSID_ServiceClass, &Report.Service);
    LookUp(&CLSID_ServiceClass, &Report.ServiceRunning);
    LookUp(&CLSID_SystemClass, &Report.System);
    WriteReport(Path, &Report);
    CoUninitialize();
    if (!wcscmp(Mode, L"get"))
        return 0;
    Sleep(INFINITE);
    return 0;
}
