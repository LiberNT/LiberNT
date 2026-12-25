/*
 * PROJECT:     LiberNT net command
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NET START, NET STOP, NET PAUSE and NET CONTINUE
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "net.h"
#include "startwait.h"

#define POLL_MS     100
#define QUIET_MS    1000    /* a service that is this quick needs no "is stopping" */
#define DOT_MS      2500
#define PATIENCE_MS 30000   /* without any progress, unless the service asks for more */

#define EXIT_REFUSED 2

typedef struct _NET_SERVICE
{
    SC_HANDLE Manager;
    SC_HANDLE Service;
    WCHAR Name[256];
    WCHAR Display[256];
} NET_SERVICE, *PNET_SERVICE;

static VOID PrintError(DWORD Id, PWSTR Insert)
{
    WCHAR Number[16];

    PrintErrorString(hModuleNetMsg, Id, Insert);
    StringCchPrintfW(Number, ARRAYSIZE(Number), L"%lu", Id);
    PrintErrorString(hModuleNetMsg, 3514, Number);
}

/* the network messages have their own words for these */
static INT Refuse(DWORD Error)
{
    switch (Error)
    {
        case ERROR_SERVICE_DOES_NOT_EXIST:
        case ERROR_INVALID_NAME:
            Error = NERR_BadServiceName;
            break;
        case ERROR_SERVICE_ALREADY_RUNNING:
            Error = NERR_ServiceInstalled;
            break;
        case ERROR_SERVICE_REQUEST_TIMEOUT:
            Error = NERR_ServiceCtlTimeout;
            break;
        case ERROR_SERVICE_DATABASE_LOCKED:
            Error = NERR_ServiceTableLocked;
            break;
        case ERROR_SERVICE_NOT_ACTIVE:
            Error = NERR_ServiceNotInstalled;
            break;
        case ERROR_INVALID_SERVICE_CONTROL:
            Error = NERR_ServiceCtlNotValid;
            break;
        case ERROR_SERVICE_CANNOT_ACCEPT_CTRL:
            Error = NERR_ServiceNotCtrl;
            break;
    }
    PrintErrorMessage(Error);
    return EXIT_REFUSED;
}

static VOID CloseService(PNET_SERVICE Service)
{
    if (Service->Service != NULL)
        CloseServiceHandle(Service->Service);
    if (Service->Manager != NULL)
        CloseServiceHandle(Service->Manager);
}

/* Name is the name of the service or the one it is shown by */
static DWORD OpenNamedService(PNET_SERVICE Service, PCWSTR Name, DWORD Access)
{
    DWORD Length = ARRAYSIZE(Service->Name), Error;

    ZeroMemory(Service, sizeof(*Service));
    Service->Manager = OpenSCManagerW(NULL, SERVICES_ACTIVE_DATABASE, SC_MANAGER_CONNECT);
    if (Service->Manager == NULL)
        return GetLastError();
    if (FAILED(StringCchCopyW(Service->Name, ARRAYSIZE(Service->Name), Name)))
        Error = ERROR_INVALID_NAME;
    else
    {
        Service->Service = OpenServiceW(Service->Manager, Name, Access);
        Error = Service->Service != NULL ? NO_ERROR : GetLastError();
        if ((Error == ERROR_SERVICE_DOES_NOT_EXIST || Error == ERROR_INVALID_NAME) &&
            GetServiceKeyNameW(Service->Manager, Name, Service->Name, &Length))
        {
            Service->Service = OpenServiceW(Service->Manager, Service->Name, Access);
            Error = Service->Service != NULL ? NO_ERROR : GetLastError();
        }
    }
    if (Error != NO_ERROR)
    {
        CloseService(Service);
        return Error;
    }
    Length = ARRAYSIZE(Service->Display);
    if (!GetServiceDisplayNameW(Service->Manager, Service->Name, Service->Display, &Length))
        StringCchCopyW(Service->Display, ARRAYSIZE(Service->Display), Service->Name);
    return NO_ERROR;
}

/* Waits until the service is in the state Wanted, or for a start in any that is not on the way to it. FALSE if it stopped
 * making progress. Message Id tells the user about the wait, with a dot from time to time. */
static BOOL WaitForService(PNET_SERVICE Service, DWORD Wanted, DWORD Id, SERVICE_STATUS *Status)
{
    ULONGLONG Begun = GetTickCount64(), Progress = Begun, Dot = Begun + QUIET_MS, Now;
    DWORD State = 0, CheckPoint = 0;
    BOOL Told = FALSE, Arrived;

    for (;;)
    {
        if (!QueryServiceStatus(Service->Service, Status))
        {
            Arrived = FALSE;
            break;
        }
        Arrived = Status->dwCurrentState == Wanted ||
                  (Wanted == SERVICE_RUNNING && Status->dwCurrentState == SERVICE_STOPPED);
        if (Arrived)
            break;
        Now = GetTickCount64();
        if (Status->dwCurrentState != State || Status->dwCheckPoint != CheckPoint)
        {
            State = Status->dwCurrentState;
            CheckPoint = Status->dwCheckPoint;
            Progress = Now;
        }
        if (Now - Progress >= max(Status->dwWaitHint, PATIENCE_MS))
            break;
        if (Now >= Dot)
        {
            if (!Told)
                PrintMessageStringV(Id, Service->Display);
            ConPuts(StdOut, L".");
            Told = TRUE;
            Dot = Now + DOT_MS;
        }
        Sleep(POLL_MS);
    }
    if (Told)
        ConPuts(StdOut, L"\n");
    else if (Status->dwCurrentState == Wanted)
        ConPuts(StdOut, L"\n");
    return Arrived;
}

static VOID PrintDone(DWORD Id, PNET_SERVICE Service)
{
    PrintMessageStringV(Id, Service->Display);
    ConPuts(StdOut, L"\n");
}

static INT StartNamedService(INT argc, WCHAR **argv)
{
    SERVICE_STATUS Status;
    NET_SERVICE Service;
    WCHAR Number[16];
    DWORD Error;

    Error = OpenNamedService(&Service, argv[2], SERVICE_START | SERVICE_QUERY_STATUS);
    if (Error != NO_ERROR)
        return Refuse(Error);
    if (!StartServiceW(Service.Service, argc - 2, (LPCWSTR *)(argv + 2)))
    {
        Error = GetLastError();
        CloseService(&Service);
        return Refuse(Error);
    }
    PrintMessageStringV(3522, Service.Display);
    Error = WaitForServiceStart(Service.Service, &Status);
    ConPuts(StdOut, L"\n");
    if (Error == NO_ERROR && Status.dwCurrentState == SERVICE_RUNNING)
    {
        PrintDone(3524, &Service);
        CloseService(&Service);
        return 0;
    }
    PrintErrorString(hModuleNetMsg, 3523, Service.Display);
    CloseService(&Service);
    if (Error != NO_ERROR)
        return Refuse(Error);
    if (Status.dwWin32ExitCode == ERROR_SERVICE_SPECIFIC_ERROR)
    {
        StringCchPrintfW(Number, ARRAYSIZE(Number), L"%lu", Status.dwServiceSpecificExitCode);
        PrintError(3547, Number);
    }
    else if (Status.dwWin32ExitCode == NO_ERROR)
        PrintError(3534, NULL);
    else
    {
        PrintErrorString(hModuleNetMsg, 3056, NULL);
        PrintErrorMessage(Status.dwWin32ExitCode);
    }
    return EXIT_REFUSED;
}

/* the running services that need this one, the ones to stop first at the front */
static DWORD GetDependents(PNET_SERVICE Service, ENUM_SERVICE_STATUSW **List, PDWORD Count)
{
    DWORD Size = 0, Needed = 0, Error;

    *List = NULL;
    *Count = 0;
    while (!EnumDependentServicesW(Service->Service, SERVICE_ACTIVE, *List, Size, &Needed, Count))
    {
        Error = GetLastError();
        if (*List != NULL)
            HeapFree(GetProcessHeap(), 0, *List);
        *List = NULL;
        *Count = 0;
        if (Error != ERROR_MORE_DATA || Needed <= Size)
            return Error;
        Size = Needed;
        *List = HeapAlloc(GetProcessHeap(), 0, Size);
        if (*List == NULL)
            return ERROR_NOT_ENOUGH_MEMORY;
    }
    return NO_ERROR;
}

static INT StopOpenService(PNET_SERVICE Service)
{
    SERVICE_STATUS Status;

    if (!ControlService(Service->Service, SERVICE_CONTROL_STOP, &Status))
        return Refuse(GetLastError());
    if (!WaitForService(Service, SERVICE_STOPPED, 3527, &Status))
    {
        PrintDone(3528, Service);
        return 0;
    }
    PrintDone(3529, Service);
    return 0;
}

static INT StopNamedService(PCWSTR Name, BOOL Yes, BOOL No)
{
    ENUM_SERVICE_STATUSW *List = NULL;
    NET_SERVICE Service, Dependent;
    SERVICE_STATUS Status;
    DWORD Error, Count = 0, i;
    INT Result = 0;

    Error = OpenNamedService(&Service, Name, SERVICE_STOP | SERVICE_QUERY_STATUS | SERVICE_ENUMERATE_DEPENDENTS);
    if (Error != NO_ERROR)
        return Refuse(Error);
    if (!QueryServiceStatus(Service.Service, &Status))
        Result = Refuse(GetLastError());
    else if (Status.dwCurrentState == SERVICE_STOPPED)
    {
        if (_wcsicmp(Service.Name, L"LanmanWorkstation") == 0)
            PrintErrorMessage(NERR_WkstaNotStarted);
        else
            PrintError(3521, Service.Display);
        Result = EXIT_REFUSED;
    }
    else if (Status.dwCurrentState == SERVICE_START_PENDING || Status.dwCurrentState == SERVICE_STOP_PENDING)
    {
        PrintErrorMessage(3533);
        Result = EXIT_REFUSED;
    }
    else if (!(Status.dwControlsAccepted & SERVICE_ACCEPT_STOP))
        Result = Refuse(ERROR_INVALID_SERVICE_CONTROL);
    else if ((Error = GetDependents(&Service, &List, &Count)) != NO_ERROR)
        Result = Refuse(Error);
    if (Result == 0 && Count != 0)
    {
        PrintDone(3530, &Service);
        for (i = 0; i < Count; i++)
            ConPrintf(StdOut, L"   %s\n", List[i].lpDisplayName);
        ConPuts(StdOut, L"\n");
        if (No)
            Result = EXIT_REFUSED;
        else if (!Yes && !Confirm(5284))
            Result = -1;
    }
    for (i = 0; i < Count && Result == 0; i++)
    {
        Error = OpenNamedService(&Dependent, List[i].lpServiceName, SERVICE_STOP | SERVICE_QUERY_STATUS);
        if (Error != NO_ERROR)
        {
            Result = Refuse(Error);
            break;
        }
        Result = StopOpenService(&Dependent);
        CloseService(&Dependent);
    }
    if (Result == 0)
        Result = StopOpenService(&Service);
    if (List != NULL)
        HeapFree(GetProcessHeap(), 0, List);
    CloseService(&Service);
    return Result;
}

static INT PauseNamedService(PCWSTR Name, BOOL Pause)
{
    SERVICE_STATUS Status;
    NET_SERVICE Service;
    DWORD Error;

    Error = OpenNamedService(&Service, Name, SERVICE_PAUSE_CONTINUE | SERVICE_QUERY_STATUS);
    if (Error != NO_ERROR)
        return Refuse(Error);
    if (!ControlService(Service.Service, Pause ? SERVICE_CONTROL_PAUSE : SERVICE_CONTROL_CONTINUE, &Status))
    {
        Error = GetLastError();
        CloseService(&Service);
        return Refuse(Error);
    }
    if (!WaitForService(&Service, Pause ? SERVICE_PAUSED : SERVICE_RUNNING, Pause ? 3541 : 3540, &Status) ||
        Status.dwCurrentState == SERVICE_STOPPED)
    {
        PrintErrorString(hModuleNetMsg, Pause ? 3539 : 3538, Service.Display);
        CloseService(&Service);
        return EXIT_REFUSED;
    }
    PrintDone(Pause ? 3537 : 3536, &Service);
    CloseService(&Service);
    return 0;
}

static int __cdecl CompareServices(const void *First, const void *Second)
{
    return CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE, ((const ENUM_SERVICE_STATUSW *)First)->lpDisplayName, -1,
                          ((const ENUM_SERVICE_STATUSW *)Second)->lpDisplayName, -1) - CSTR_EQUAL;
}

static INT ListServices(VOID)
{
    ENUM_SERVICE_STATUSW *List = NULL;
    DWORD Size = 0, Needed = 0, Count = 0, Resume = 0, Error = NO_ERROR, i;
    SC_HANDLE Manager = OpenSCManagerW(NULL, SERVICES_ACTIVE_DATABASE, SC_MANAGER_ENUMERATE_SERVICE);

    if (Manager == NULL)
        return Refuse(GetLastError());
    /* the size that is asked for is only good for the moment */
    while (!EnumServicesStatusW(Manager, SERVICE_WIN32, SERVICE_ACTIVE, List, Size, &Needed, &Count, &Resume))
    {
        Error = GetLastError();
        if (List != NULL)
            HeapFree(GetProcessHeap(), 0, List);
        List = NULL;
        Resume = 0;
        if (Error != ERROR_MORE_DATA || Needed == 0)
            break;
        Size += Needed;
        List = HeapAlloc(GetProcessHeap(), 0, Size);
        if (List == NULL)
        {
            Error = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        Error = NO_ERROR;
    }
    CloseServiceHandle(Manager);
    if (Error != NO_ERROR)
        return Refuse(Error);
    qsort(List, Count, sizeof(*List), CompareServices);
    PrintMessageString(3520);
    ConPuts(StdOut, L"\n");
    for (i = 0; i < Count; i++)
        ConPrintf(StdOut, L"   %s\n", List[i].lpDisplayName);
    ConPuts(StdOut, L"\n");
    PrintErrorMessage(ERROR_SUCCESS);
    if (List != NULL)
        HeapFree(GetProcessHeap(), 0, List);
    return 0;
}

static BOOL WantsHelp(INT argc, WCHAR **argv, DWORD Syntax, DWORD Help)
{
    INT i;

    for (i = 2; i < argc; i++)
        if (_wcsicmp(argv[i], L"/help") == 0)
        {
            PrintMessageString(4381);
            ConPuts(StdOut, L"\n");
            PrintNetMessage(Syntax);
            PrintNetMessage(Help);
            return TRUE;
        }
    return FALSE;
}

static INT PrintSyntax(DWORD Syntax)
{
    PrintMessageString(4381);
    ConPuts(StdOut, L"\n");
    PrintNetMessage(Syntax);
    return 1;
}

INT cmdStart(INT argc, WCHAR **argv)
{
    if (argc == 2)
        return ListServices();
    if (WantsHelp(argc, argv, MSG_START_SYNTAX, MSG_START_HELP))
        return 1;
    return StartNamedService(argc, argv);
}

INT cmdStop(INT argc, WCHAR **argv)
{
    BOOL Yes = FALSE, No = FALSE;
    PCWSTR Name = NULL;
    INT i;

    if (WantsHelp(argc, argv, MSG_STOP_SYNTAX, MSG_STOP_HELP))
        return 1;
    for (i = 2; i < argc; i++)
    {
        if (_wcsicmp(argv[i], L"/y") == 0 || _wcsicmp(argv[i], L"/yes") == 0)
            Yes = TRUE;
        else if (_wcsicmp(argv[i], L"/n") == 0 || _wcsicmp(argv[i], L"/no") == 0)
            No = TRUE;
        else if (Name == NULL)
            Name = argv[i];
        else
            return PrintSyntax(MSG_STOP_SYNTAX);
    }
    return Name != NULL ? StopNamedService(Name, Yes, No) : PrintSyntax(MSG_STOP_SYNTAX);
}

INT cmdPause(INT argc, WCHAR **argv)
{
    if (WantsHelp(argc, argv, MSG_PAUSE_SYNTAX, MSG_PAUSE_HELP))
        return 1;
    return argc == 3 ? PauseNamedService(argv[2], TRUE) : PrintSyntax(MSG_PAUSE_SYNTAX);
}

INT cmdContinue(INT argc, WCHAR **argv)
{
    if (WantsHelp(argc, argv, MSG_CONTINUE_SYNTAX, MSG_CONTINUE_HELP))
        return 1;
    return argc == 3 ? PauseNamedService(argv[2], FALSE) : PrintSyntax(MSG_CONTINUE_SYNTAX);
}
