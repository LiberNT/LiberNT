/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the output, the exit codes and the waiting of NET START, STOP, PAUSE and CONTINUE
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The services of the test are this program. A service that is held stays in a pending state until the test lets it go.
 */

#include <apitest.h>
#include <winnls.h>
#include <winsvc.h>
#include <strsafe.h>
#include <stdlib.h>
#include "../include/waitlimit.h"

#define NAME    "LntNetTest"
#define DISPLAY "LiberNT Net Test"
#define DEPNAME "LntNetTestDependent"
#define DEPSHOW "LiberNT Dependent Test"
#define GO      "Global\\LntNetTestGo"
#define HELD    "Global\\LntNetTestHeld"

static HMODULE NetMsg;
static char Output[65536], Lines[65536], Expected[65536];

/* ---- the service ---- */

static SERVICE_STATUS_HANDLE StatusHandle;
static SERVICE_STATUS Status = { SERVICE_WIN32_OWN_PROCESS };
static HANDLE StopEvent;
static char Mode[32];

static void Report(DWORD State)
{
    BOOL Pending = State != SERVICE_RUNNING && State != SERVICE_STOPPED && State != SERVICE_PAUSED;

    Status.dwCurrentState = State;
    Status.dwControlsAccepted = Pending || State == SERVICE_STOPPED || !strcmp(Mode, "refuse") ? 0 :
                                SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_PAUSE_CONTINUE;
    Status.dwWaitHint = Pending ? 60000 : 0;
    Status.dwCheckPoint = Pending ? Status.dwCheckPoint + 1 : 0;
    SetServiceStatus(StatusHandle, &Status);
}

/* the state on the way to another one, for as long as the test says */
static void Pass(DWORD Pending)
{
    HANDLE Go, Held;

    if (strcmp(Mode, "held"))
        return;
    Go = OpenEventA(SYNCHRONIZE, FALSE, GO);
    Held = OpenEventA(EVENT_MODIFY_STATE, FALSE, HELD);
    Report(Pending);
    SetEvent(Held);
    CloseHandle(Held);
    WaitForSingleObject(Go, WAIT_LIMIT);
    CloseHandle(Go);
    CloseHandle(Held);
    FreeLibrary(NetMsg);
}

static DWORD WINAPI Control(DWORD Code, DWORD Type, void *Data, void *Context)
{
    if (Code == SERVICE_CONTROL_STOP)
        SetEvent(StopEvent);
    else if (Code == SERVICE_CONTROL_PAUSE)
        Report(SERVICE_PAUSED);
    else if (Code == SERVICE_CONTROL_CONTINUE)
        Report(SERVICE_RUNNING);
    return NO_ERROR;
}

static void WINAPI ServiceMain(DWORD Count, char **Arguments)
{
    StatusHandle = RegisterServiceCtrlHandlerExA("", Control, NULL);
    StopEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    Report(SERVICE_START_PENDING);
    if (!strcmp(Mode, "system") || !strcmp(Mode, "specific"))
    {
        Status.dwWin32ExitCode = Mode[1] == 'y' ? ERROR_ACCESS_DENIED : ERROR_SERVICE_SPECIFIC_ERROR;
        Status.dwServiceSpecificExitCode = Mode[1] == 'y' ? 0 : 1234;
        Report(SERVICE_STOPPED);
        return;
    }
    if (!strcmp(Mode, "silent"))
    {
        Report(SERVICE_STOPPED);
        return;
    }
    Pass(SERVICE_START_PENDING);
    Report(SERVICE_RUNNING);
    WaitForSingleObject(StopEvent, INFINITE);
    Pass(SERVICE_STOP_PENDING);
    Report(SERVICE_STOPPED);
}

/* ---- the test ---- */

static SC_HANDLE Manager;

static SC_HANDLE Install(const char *Name, const char *Display, const char *HowItRuns, const char *Needs)
{
    char Path[MAX_PATH], Command[MAX_PATH + 64];
    SC_HANDLE Service = OpenServiceA(Manager, Name, SERVICE_ALL_ACCESS);

    if (Service != NULL)
    {
        DeleteService(Service);
        CloseServiceHandle(Service);
    }
    GetModuleFileNameA(NULL, Path, MAX_PATH);
    StringCchPrintfA(Command, sizeof(Command), "\"%s\" NetServiceCommand service %s", Path, HowItRuns);
    Service = CreateServiceA(Manager, Name, Display, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START,
                             SERVICE_ERROR_IGNORE, Command, NULL, NULL, Needs, NULL, NULL);
    ok(Service != NULL, "CreateService(%s) failed: %lu\n", Name, GetLastError());
    return Service;
}

static void SetMode(SC_HANDLE Service, const char *HowItRuns)
{
    char Path[MAX_PATH], Command[MAX_PATH + 64];

    GetModuleFileNameA(NULL, Path, MAX_PATH);
    StringCchPrintfA(Command, sizeof(Command), "\"%s\" NetServiceCommand service %s", Path, HowItRuns);
    ok(ChangeServiceConfigA(Service, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE, Command, NULL, NULL, NULL,
                            NULL, NULL, NULL), "ChangeServiceConfig failed: %lu\n", GetLastError());
}

static DWORD State(SC_HANDLE Service)
{
    SERVICE_STATUS Now = { 0 };

    ok(QueryServiceStatus(Service, &Now), "QueryServiceStatus failed: %lu\n", GetLastError());
    return Now.dwCurrentState;
}

/* Runs NET. A service that is held goes on once NET shows by a dot that it waits; NET must not end before that. */
static DWORD Run(const char *Arguments, SC_HANDLE Held, DWORD Pending)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    char Command[1024];
    HANDLE Read, Write, InRead, InWrite, Go = NULL, IsHeld = NULL, Either[2], Watch;
    char Rest[256];
    BOOL Waiting = Held == NULL;
    DWORD Total = 0, Got, Code = 0xDEAD;

    Output[0] = 0;
    if (Held != NULL)
    {
        Go = OpenEventA(EVENT_MODIFY_STATE, FALSE, GO);
        IsHeld = OpenEventA(SYNCHRONIZE, FALSE, HELD);
    }
    GetSystemDirectoryA(Command, MAX_PATH);
    StringCchCatA(Command, sizeof(Command), "\\net.exe ");
    StringCchCatA(Command, sizeof(Command), Arguments);
    ok(Held == NULL || (Go != NULL && IsHeld != NULL), "no events, error %lu\n", GetLastError());
    if (Held != NULL && (Go == NULL || IsHeld == NULL))
        Waiting = TRUE;
    if (!CreatePipe(&Read, &Write, &Inherit, 0))
    {
        ok(FALSE, "no pipe, error %lu\n", GetLastError());
        return Code;
    }
    if (!CreatePipe(&InRead, &InWrite, &Inherit, 0))
    {
        ok(FALSE, "no pipe, error %lu\n", GetLastError());
        CloseHandle(Read);
        CloseHandle(Write);
        return Code;
    }
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(InWrite, HANDLE_FLAG_INHERIT, 0);
    CloseHandle(InWrite);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = InRead;
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    if (CreateProcessA(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        CloseHandle(Write);
        Write = NULL;
        Watch = LimitProgram(Process.hProcess);
        while (Total < sizeof(Output) - 1 && ReadFile(Read, Output + Total, sizeof(Output) - 1 - Total, &Got, NULL) && Got)
        {
            Total += Got;
            Output[Total] = 0;
            if (!Waiting && strchr(Output, '.') != NULL)
            {
                Either[0] = IsHeld;
                Either[1] = Process.hProcess;
                ok(WaitForMultipleObjects(ARRAYSIZE(Either), Either, FALSE, WAIT_LIMIT) == WAIT_OBJECT_0,
                   "net %s ended before the service was on its way\n", Arguments);
                ok(State(Held) == Pending, "net %s: state %lu, expected %lu\n", Arguments, State(Held), Pending);
                SetEvent(Go);
                Waiting = TRUE;
            }
        }
        ok(Waiting, "net %s ended while the service was on its way: [%s]\n", Arguments, Output);
        if (!Waiting)
            SetEvent(Go);
        while (Total == sizeof(Output) - 1 && ReadFile(Read, Rest, sizeof(Rest), &Got, NULL) && Got)
            ok(FALSE, "%lu bytes more than there is room for\n", Got);
        Code = AwaitProgram(Process.hProcess, Watch);
        CloseHandle(Process.hProcess);
        CloseHandle(Process.hThread);
    }
    Output[Total] = 0;
    if (Write)
        CloseHandle(Write);
    CloseHandle(Read);
    CloseHandle(InRead);
    if (Go)
        CloseHandle(Go);
    if (IsHeld)
        CloseHandle(IsHeld);
    return Code;
}

static void EndProcess(SC_HANDLE Service)
{
    SERVICE_STATUS_PROCESS Now;
    HANDLE Process;
    DWORD Size;

    if (!QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (BYTE *)&Now, sizeof(Now), &Size) || Now.dwProcessId == 0)
    {
        ok(FALSE, "the service has no process, error %lu\n", GetLastError());
        return;
    }
    Process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, Now.dwProcessId);
    ok(Process != NULL, "OpenProcess failed: %lu\n", GetLastError());
    if (Process != NULL)
    {
        ok(TerminateProcess(Process, 0), "TerminateProcess failed: %lu\n", GetLastError());
        ok(WaitForSingleObject(Process, WAIT_LIMIT) == WAIT_OBJECT_0, "the service does not end\n");
        CloseHandle(Process);
    }
}

/* message Id of netmsg.dll or of the system with one insert */
static const char *Text(HMODULE Module, DWORD Id, const char *Insert)
{
    static char Buffers[8][1024];
    static ULONG Next;
    char *Buffer = Buffers[Next++ % 8];
    const char *Inserts[2] = { Insert, "" };

    Buffer[0] = 0;
    FormatMessageA((Module ? FORMAT_MESSAGE_FROM_HMODULE : FORMAT_MESSAGE_FROM_SYSTEM) |
                   (Insert ? FORMAT_MESSAGE_ARGUMENT_ARRAY : FORMAT_MESSAGE_IGNORE_INSERTS),
                   Module, Id, 0, Buffer, 1024, (va_list *)Inserts);
    ok(Buffer[0] != 0, "message %lu is missing\n", Id);
    return Buffer;
}

#define NET1(Id, Insert) Text(NetMsg, Id, Insert)

/* "The ... service is starting", with a dot for each time NET has looked and found it on its way */
static BOOL IsAnnounced(const char *Line, const char *What)
{
    const char *Rest = strstr(Line, What);

    return Rest != NULL && Rest[strlen(What) + strspn(Rest + strlen(What), ".\r\n")] == 0;
}

/* What NET shows while it waits depends on how long that takes: "The ... service is stopping" and dots. Without it and
 * without the empty lines around it. */
static void KeepLines(char *Kept, const char *Printed)
{
    const char *End;
    char *Start;

    for (; *Printed != 0; Printed = End)
    {
        End = strchr(Printed, '\n');
        End = End != NULL ? End + 1 : Printed + strlen(Printed);
        Start = Kept;
        while (Printed < End && *Printed == '.')
            Printed++;
        while (Printed < End)
            *Kept++ = *Printed++;
        *Kept = 0;
        if (!strcmp(Start, "\r\n") || IsAnnounced(Start, " service is starting") || IsAnnounced(Start, " service is stopping"))
            Kept = Start;
    }
    *Kept = 0;
}

static void Check(int Line, const char *Arguments, DWORD Code, SC_HANDLE Held, DWORD Pending)
{
    static char Wanted[65536];
    DWORD Got = Run(Arguments, Held, Pending);

    KeepLines(Lines, Output);
    KeepLines(Wanted, Expected);
    ok_(__FILE__, Line)(Got == Code, "net %s returned %ld, expected %ld\n", Arguments, Got, Code);
    ok_(__FILE__, Line)(!strcmp(Lines, Wanted), "net %s printed\n[%s]\nexpected\n[%s]\n", Arguments, Output, Expected);
}

#define EXPECT(...) StringCchPrintfA(Expected, sizeof(Expected), __VA_ARGS__)
#define CHECK(Arguments, Code) Check(__LINE__, Arguments, Code, NULL, 0)

/* NET refuses with message Id */
static void CheckRefused(int Line, const char *Arguments, DWORD Id, const char *Insert)
{
    char Number[16];

    StringCchPrintfA(Number, sizeof(Number), "%lu", Id);
    if (Id >= 2100)
        EXPECT("%s%s", NET1(Id, Insert), NET1(3514, Number));
    else
        EXPECT("%s%s", NET1(3502, Number), Text(NULL, Id, NULL));
    Check(Line, Arguments, 2, NULL, 0);
}

#define CHECK_REFUSED(Arguments, Id, Insert) CheckRefused(__LINE__, Arguments, Id, Insert)

/* other services come and go: the list is right if it has ours in the right place */
static void TestList(void)
{
    char *Name, *Next, Last[256] = "";
    BOOL Found = FALSE;
    DWORD Code = Run("start", NULL, 0);

    KeepLines(Lines, Output);
    ok(Code == 0, "net start returned %ld\n", Code);
    ok(!strncmp(Lines, NET1(3520, NULL), strlen(NET1(3520, NULL))), "[%s]\n", Lines);
    for (Name = strstr(Lines, "\r\n"); Name != NULL && !strncmp(Name + 2, "   ", 3); Name = Next)
    {
        Name += 5;
        Next = strstr(Name, "\r\n");
        if (Next == NULL)
            break;
        *Next = 0;
        ok(CompareStringA(LOCALE_USER_DEFAULT, NORM_IGNORECASE, Last, -1, Name, -1) != CSTR_GREATER_THAN, "%s is after %s\n", Name, Last);
        StringCchCopyA(Last, sizeof(Last), Name);
        Found = Found || !strcmp(Name, DISPLAY);
        *Next = '\r';
    }
    ok(Found, DISPLAY " is missing in [%s]\n", Output);
    ok(Name != NULL && !strcmp(Name + 2, NET1(3500, NULL)), "the list ends with [%s]\n", Name);
}

START_TEST(NetServiceCommand)
{
    SECURITY_DESCRIPTOR Everyone;
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), &Everyone, FALSE };
    SC_HANDLE Service, Dependent;
    char Question[256], List[1024];
    HANDLE Go, Held;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 4 && !strcmp(Arguments[2], "service"))
    {
        SERVICE_TABLE_ENTRYA Table[] = { { (char *)"", ServiceMain }, { NULL, NULL } };

        StringCchCopyA(Mode, sizeof(Mode), Arguments[3]);
        StartServiceCtrlDispatcherA(Table);
        return;
    }
    Manager = OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (Manager == NULL)
    {
        skip("This account may not create services: %lu\n", GetLastError());
        return;
    }
    InitializeSecurityDescriptor(&Everyone, SECURITY_DESCRIPTOR_REVISION);
    SetSecurityDescriptorDacl(&Everyone, TRUE, NULL, FALSE);
    Go = CreateEventA(&Attributes, FALSE, FALSE, GO);
    Held = CreateEventA(&Attributes, FALSE, FALSE, HELD);
    ok(Go != NULL && Held != NULL, "CreateEvent failed: %lu\n", GetLastError());
    NetMsg = LoadLibraryExA("netmsg.dll", NULL, LOAD_LIBRARY_AS_DATAFILE);
    Service = Install(NAME, DISPLAY, "plain", NULL);
    Dependent = Install(DEPNAME, DEPSHOW, "plain", NAME "\0");

    EXPECT("%s", NET1(3524, DISPLAY));
    CHECK("start " NAME, 0);
    ok(State(Service) == SERVICE_RUNNING, "state %lu\n", State(Service));
    CHECK_REFUSED("start " NAME, 2182, NULL);
    CHECK_REFUSED("start \"" DISPLAY "\"", 2182, NULL);
    TestList();
    EXPECT("%s", NET1(3537, DISPLAY));
    CHECK("pause " NAME, 0);
    ok(State(Service) == SERVICE_PAUSED, "state %lu\n", State(Service));
    CHECK("pause " NAME, 0);
    CHECK_REFUSED("start " NAME, 2182, NULL);
    EXPECT("%s", NET1(3536, DISPLAY));
    CHECK("continue " NAME, 0);
    ok(State(Service) == SERVICE_RUNNING, "state %lu\n", State(Service));
    EXPECT("%s", NET1(3529, DISPLAY));
    CHECK("stop " NAME, 0);
    ok(State(Service) == SERVICE_STOPPED, "state %lu\n", State(Service));
    CHECK_REFUSED("stop " NAME, 3521, DISPLAY);
    CHECK_REFUSED("pause " NAME, 2184, NULL);
    CHECK_REFUSED("continue " NAME, 2184, NULL);
    CHECK_REFUSED("start LntNoSuchService", 2185, NULL);
    CHECK_REFUSED("stop LntNoSuchService", 2185, NULL);

    /* a service that another one needs */
    EXPECT("%s", NET1(3524, DEPSHOW));
    CHECK("start \"" DEPSHOW "\"", 0);
    StringCchPrintfA(List, sizeof(List), "%s   " DEPSHOW "\r\n", NET1(3530, DISPLAY));
    StringCchPrintfA(Question, sizeof(Question), "%s", NET1(5284, NET1(4341, NULL)));
    EXPECT("%s%s\r\n%s", List, Question, NET1(3757, NULL));
    CHECK("stop " NAME, (DWORD)-1);
    EXPECT("%s", List);
    CHECK("stop " NAME " /n", 2);
    ok(State(Service) == SERVICE_RUNNING && State(Dependent) == SERVICE_RUNNING, "a service was stopped\n");
    EXPECT("%s%s%s", List, NET1(3529, DEPSHOW), NET1(3529, DISPLAY));
    CHECK("stop " NAME " /y", 0);
    ok(State(Service) == SERVICE_STOPPED && State(Dependent) == SERVICE_STOPPED, "a service still runs\n");

    /* services that do not start */
    SetMode(Service, "system");
    EXPECT("%s%s%s%s", NET1(3523, DISPLAY), NET1(3056, NULL), NET1(3502, "5"), Text(NULL, ERROR_ACCESS_DENIED, NULL));
    CHECK("start " NAME, 2);
    SetMode(Service, "specific");
    EXPECT("%s%s%s", NET1(3523, DISPLAY), NET1(3547, "1234"), NET1(3514, "3547"));
    CHECK("start " NAME, 2);
    SetMode(Service, "silent");
    EXPECT("%s%s%s", NET1(3523, DISPLAY), NET1(3534, NULL), NET1(3514, "3534"));
    CHECK("start " NAME, 2);

    /* NET ends when the service is there, not before */
    SetMode(Service, "held");
    EXPECT("%s", NET1(3524, DISPLAY));
    Check(__LINE__, "start " NAME, 0, Service, SERVICE_START_PENDING);
    ok(State(Service) == SERVICE_RUNNING, "state %lu\n", State(Service));
    EXPECT("%s", NET1(3529, DISPLAY));
    Check(__LINE__, "stop " NAME, 0, Service, SERVICE_STOP_PENDING);
    ok(State(Service) == SERVICE_STOPPED, "state %lu\n", State(Service));

    /* a service that takes no control ends with its process */
    SetMode(Service, "refuse");
    EXPECT("%s", NET1(3524, DISPLAY));
    CHECK("start " NAME, 0);
    CHECK_REFUSED("stop " NAME, 2191, NULL);
    CHECK_REFUSED("pause " NAME, 2191, NULL);
    EndProcess(Service);

    DeleteService(Dependent);
    DeleteService(Service);
    CloseServiceHandle(Dependent);
    CloseServiceHandle(Service);
    CloseServiceHandle(Manager);
    CloseHandle(Go);
    CloseHandle(Held);
    FreeLibrary(NetMsg);
}
