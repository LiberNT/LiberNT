/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The WDF loader finds, loads, shares and releases class libraries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wdfldrstubs.h"
#include <errno.h>
#include <sys/wait.h>
#include <unistd.h>

#define CLASS_VERSIONS L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Wdf\\Kmdf"

static WDF_CLASS_BIND_INFO FirstClass, SecondClass;
static int CountPipe[2];

/* Every case has a process of its own */
static VOID RunCase(PCSTR Name, VOID (*Case)(VOID))
{
    unsigned int Counts[2] = {0, 0};
    int Status = 0;
    pid_t Child;

    fflush(NULL);
    if (pipe(CountPipe) || (Child = fork()) < 0)
        HostFail("%s: no process", Name);
    if (!Child)
    {
        HostChecks = HostCheckFailures = 0;
        alarm(20);
        Case();
        Counts[0] = HostChecks;
        Counts[1] = HostCheckFailures;
        fflush(NULL);
        _exit(write(CountPipe[1], Counts, sizeof(Counts)) == sizeof(Counts) ? 0 : 3);
    }
    close(CountPipe[1]);
    waitpid(Child, &Status, 0);
    if (read(CountPipe[0], Counts, sizeof(Counts)) != sizeof(Counts) || Status)
    {
        Counts[0]++;
        Counts[1]++;
        fprintf(stderr, "%s: ended early, status %#x\n", Name, Status);
    }
    close(CountPipe[0]);
    HostChecks += Counts[0];
    HostCheckFailures += Counts[1];
    printf("%s: %u checks, %u failures\n", Name, Counts[0], Counts[1]);
}

#define RUN_CASE(Case) RunCase(#Case, Case)

/* Events between real threads */
static ULONG Waiting;

NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    HOST_CHECK_MSG(HeldResources == 0, "a thread waits with a loader lock held");
    pthread_mutex_lock(&StubLock);
    Waiting++;
    pthread_cond_broadcast(&StubChanged);
    while (Header->SignalState <= 0)
        pthread_cond_wait(&StubChanged, &StubLock);
    if (Header->Type != NotificationEvent)
        Header->SignalState--;
    Waiting--;
    pthread_mutex_unlock(&StubLock);
    return STATUS_SUCCESS;
}

LONG KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    pthread_mutex_lock(&StubLock);
    HOST_CHECK_MSG(!IsFreed(Event), "an event in freed memory was set");
    if (!IsFreed(Event))
        Event->Header.SignalState = 1;
    pthread_cond_broadcast(&StubChanged);
    pthread_mutex_unlock(&StubLock);
    return 0;
}

static BOOLEAN NoLock;

NTSTATUS ExInitializeResourceLite(PERESOURCE Resource)
{
    memset(Resource, 0, sizeof(*Resource));
    return NoLock ? STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS;
}

static NTSTATUS BindNamedClass(PCLIENT Client, PWDF_CLASS_BIND_INFO Info, PWSTR Name)
{
    memset(Info, 0, sizeof(*Info));
    Info->Size = sizeof(*Info);
    Info->ClassName = Name;
    Info->Version.Major = 1;
    return WdfVersionBindClass(&Client->Info, Client->Globals, Info);
}

static NTSTATUS BindClass(PCLIENT Client, PWDF_CLASS_BIND_INFO Info)
{
    return BindNamedClass(Client, Info, L"TestCx");
}

static VOID UnbindClass(PCLIENT Client, PWDF_CLASS_BIND_INFO Info)
{
    WdfVersionUnbindClass(&Client->Info, Client->Globals, Info);
    HOST_CHECK_MSG(Info->ClassModule == NULL, "an unbound client still points to the class library");
}

/* A boot library stays after its last client, until the loader itself goes */
static VOID UnloadLoader(VOID)
{
    ULONG i, Left = 0;

    Unbind(&First);
    if (Second.Info.Module)
        Unbind(&Second);
    HOST_CHECK(LibraryLoaded);
    DllUnload();
    for (i = 0; i < BlockCount; i++)
        Left += !Blocks[i].Freed;
    HOST_CHECK_MSG(Left == 3, "%u blocks are left, the boot library has 3", Left);
}

static PLIST_ENTRY ClassesOf(PCLIENT Client)
{
    PLIBRARY_MODULE Library = Client->Info.Module;
    PLIST_ENTRY Entry;

    for (Entry = Library->Driver.ClientList.Flink; Entry != &Library->Driver.ClientList; Entry = Entry->Flink)
    {
        PLIBRARY_CLIENT Module = CONTAINING_RECORD(Entry, LIBRARY_CLIENT, ListEntry);

        if (Module->BindInfo == &Client->Info)
            return &Module->UseList;
    }
    HostFail("the client is unknown to its library");
}

static BOOLEAN NoClassLeft(PCLIENT Client)
{
    return IsListEmpty(&((PLIBRARY_MODULE)Client->Info.Module)->ClassList);
}

/* The class library stays for the next client, and goes with the loader */
static VOID TestOneClient(VOID)
{
    PCLASS_LIBRARY Module;
    ULONG i;

    Start(0);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    for (i = 0; i < 3; i++)
    {
        HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_SUCCESS);
        Module = FirstClass.ClassModule;
        HOST_CHECK(ClassLoads == 1 && ClassStarts == 1 && ClassClients == 1 && ClassLoaded);
        HOST_CHECK(Module && Module->Library == First.Info.Module && Module->Interface == &ClassInfo);
        HOST_CHECK(Module && Module->Driver.Clients == 1 && Module->Driver.Device == &LibraryFile);
        HOST_CHECK(RtlEqualUnicodeString(&Module->Driver.Service, &CLASS->Path, FALSE));
        HOST_CHECK(!IsListEmpty(ClassesOf(&First)) && !IsListEmpty(&Module->Driver.ClientList));
        UnbindClass(&First, &FirstClass);
        HOST_CHECK_MSG(ClassStops == 0 && ClassUnloads == 0 && ClassLoaded, "the class library went with its client");
        HOST_CHECK(ClassClients == 0 && Module->Driver.Clients == 0 && !IsFreed(Module));
        HOST_CHECK(IsListEmpty(ClassesOf(&First)) && IsListEmpty(&Module->Driver.ClientList));
    }
    UnloadLoader();
    HOST_CHECK(ClassStops == 1 && ClassUnloads == 1 && !ClassLoaded);
    HOST_CHECK_MSG(IsFreed(Module), "the module of the class library is left");
}

static VOID TestTwoClients(VOID)
{
    PCLASS_LIBRARY Module;

    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS && Bind(&Second) == STATUS_SUCCESS);
    HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_SUCCESS);
    HOST_CHECK(BindClass(&Second, &SecondClass) == STATUS_SUCCESS);
    Module = FirstClass.ClassModule;
    HOST_CHECK(SecondClass.ClassModule == Module && Module->Driver.Clients == 2 && ClassLoads == 1 && ClassClients == 2);
    UnbindClass(&First, &FirstClass);
    HOST_CHECK(IsListEmpty(ClassesOf(&First)) && !IsListEmpty(ClassesOf(&Second)) && Module->Driver.Clients == 1);
    UnbindClass(&First, &FirstClass);
    HOST_CHECK_MSG(Module->Driver.Clients == 1 && ClassClients == 1, "a client left twice");
    UnbindClass(&Second, &SecondClass);
    HOST_CHECK(IsListEmpty(ClassesOf(&Second)) && IsListEmpty(&Module->Driver.ClientList));
    HOST_CHECK(Module->Driver.Clients == 0 && ClassClients == 0);
}

/* A class library belongs to one framework library, clients of another one are refused and change nothing */
static VOID TestOtherLibrary(VOID)
{
    PCLASS_LIBRARY Module;
    ULONG i;

    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_SUCCESS);
    Module = FirstClass.ClassModule;
    LibraryVersion = 2;
    HOST_CHECK(Bind(&Second) == STATUS_SUCCESS && Second.Info.Module != First.Info.Module);
    OpenOtherKey = NULL;
    for (i = 0; i < 4; i++)
    {
        UNICODE_STRING Name = CLASS->Path;
        NTSTATUS Status;

        Second.Info.Version.Major = 1;
        Status = BindClass(&Second, &SecondClass);
        HOST_CHECK_MSG(Status == STATUS_REVISION_MISMATCH, "client of another library: status %#x", (unsigned)Status);
        HOST_CHECK(!SecondClass.ClassModule && NoClassLeft(&Second) && ClassLoads == 1 && ClassClients == 1);
        HOST_CHECK_MSG(!IsFreed(Module), "a refused client freed the class library of others");
        if (IsFreed(Module))
            return;
        HOST_CHECK(RtlEqualUnicodeString(&Module->Driver.Service, &Name, FALSE) && Module->Driver.Clients == 1);
    }
    UnbindClass(&First, &FirstClass);
}

/* Without the class library the client gets the reason, and nothing is left */
static VOID CheckLoadFailure(PCSTR What, NTSTATUS Expected, ULONG Starts)
{
    ULONG i;

    for (i = 1; i <= 2; i++)
    {
        NTSTATUS Status = BindClass(&First, &FirstClass);

        HOST_CHECK_MSG(Status == Expected, "%s: status %#x", What, (unsigned)Status);
        HOST_CHECK_MSG(ClassLoads == i && ClassStarts == Starts * i && ClassStops == 0 && ClassClients == 0, "%s: %u loads", What,
                       ClassLoads);
        HOST_CHECK(FirstClass.ClassModule == NULL && IsListEmpty(ClassesOf(&First)));
        HOST_CHECK_MSG(NoClassLeft(&First), "%s: the class library stays on the list", What);
    }
    Unbind(&First);
    CheckNothingLeft(What);
}

/* A client that never got a class library may still leave it */
static VOID TestUnbindOnly(VOID)
{
    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    ClassMissing = TRUE;
    memset(&FirstClass, 0, sizeof(FirstClass));
    WdfVersionUnbindClass(&First.Info, First.Globals, &FirstClass);
    HOST_CHECK(ClassClients == 0 && HeldResources == 0);
    Unbind(&First);
    CheckNothingLeft("client without a class library");
}

static VOID TestClassMissing(VOID)
{
    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    ClassMissing = TRUE;
    CheckLoadFailure("missing class library", STATUS_OBJECT_NAME_NOT_FOUND, 0);
}

static VOID TestClassStartFails(VOID)
{
    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    ClassStartFails = TRUE;
    CheckLoadFailure("class library that cannot start", STATUS_UNSUCCESSFUL, 1);
}

static VOID TestClassWithoutDevice(VOID)
{
    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    OpenFails = TRUE;
    CheckLoadFailure("class library without its device", STATUS_OBJECT_NAME_NOT_FOUND, 0);
}

static NTSTATUS RegisterNothing(VOID)
{
    return STATUS_SUCCESS;
}

static VOID TestNotRegistered(VOID)
{
    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    WhenClassLoads = RegisterNothing;
    CheckLoadFailure("class library that does not register", STATUS_NOT_SAFE_MODE_DRIVER, 0);
}

static NTSTATUS RegisterAndFail(VOID)
{
    UNICODE_STRING Device = RTL_CONSTANT_STRING(L"\\Device\\TestCx");

    HOST_CHECK(WdfRegisterClassLibrary(&ClassInfo, &CLASS->Path, &Device) == STATUS_SUCCESS);
    return STATUS_NO_MEMORY;
}

static VOID TestDriverFails(VOID)
{
    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    WhenClassLoads = RegisterAndFail;
    CheckLoadFailure("class library whose driver fails afterwards", STATUS_NO_MEMORY, 1);
}

/* After a failure the class library can be loaded */
static VOID TestLoadedLater(VOID)
{
    Start(0);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    ClassMissing = TRUE;
    HOST_CHECK(!NT_SUCCESS(BindClass(&First, &FirstClass)));
    ClassMissing = FALSE;
    HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_SUCCESS);
    HOST_CHECK(ClassLoads == 2 && ClassClients == 1);
    UnbindClass(&First, &FirstClass);
    UnloadLoader();
    HOST_CHECK(ClassStops == 1 && ClassUnloads == 1);
}

static VOID TestBindFails(VOID)
{
    PCLASS_LIBRARY Module;

    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    ClassBindFails = TRUE;
    HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(FirstClass.ClassModule == NULL && IsListEmpty(ClassesOf(&First)) && ClassLoaded && !NoClassLeft(&First));
    Module = CONTAINING_RECORD(((PLIBRARY_MODULE)First.Info.Module)->ClassList.Flink, CLASS_LIBRARY, Driver.ListEntry);
    HOST_CHECK(Module->Driver.Clients == 0 && IsListEmpty(&Module->Driver.ClientList));
    ClassBindFails = FALSE;
    HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_SUCCESS && ClassLoads == 1);
    UnbindClass(&First, &FirstClass);
}

/* The class library is there before its client, as with a boot driver */
static VOID TestRegisteredFirst(VOID)
{
    Start(0);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    HOST_CHECK(LoadClassAlone() == STATUS_SUCCESS && ClassLoads == 1);
    HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_SUCCESS);
    HOST_CHECK_MSG(ClassLoads == 1 && ClassStarts == 1, "a class library that is there was loaded again");
    UnbindClass(&First, &FirstClass);
    UnloadLoader();
    HOST_CHECK(ClassStops == 1 && ClassUnloads == 1);
}

/* A class library that registers without a client and cannot start is forgotten */
static VOID TestRegistrationFails(VOID)
{
    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    ClassStartFails = TRUE;
    HOST_CHECK(LoadClassAlone() == STATUS_UNSUCCESSFUL);
    HOST_CHECK(NoClassLeft(&First) && FileReferences == 1);
    ClassStartFails = FALSE;
    HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_SUCCESS && ClassLoads == 2 && ClassClients == 1);
    UnbindClass(&First, &FirstClass);
}

static VOID TestRegistrationWithoutLibrary(VOID)
{
    Start(3);
    HOST_CHECK(!NT_SUCCESS(LoadClass()));
    HOST_CHECK(ClassStarts == 0);
    CheckNothingLeft("class library without a framework library");
}

/* A class library that registers without a client belongs to the framework library that its driver is bound to */
static VOID TestRegisteredForItsLibrary(VOID)
{
    PCLASS_LIBRARY Class;

    Start(3);
    HOST_CHECK(Bind(&ClassDriver) == STATUS_SUCCESS);
    LibraryVersion = 2;
    HOST_CHECK(Bind(&Second) == STATUS_SUCCESS && Second.Info.Module != ClassDriver.Info.Module);
    HOST_CHECK(LoadClass() == STATUS_SUCCESS && ClassStarts == 1);
    HOST_CHECK_MSG(NoClassLeft(&Second) && !NoClassLeft(&ClassDriver), "the class library went to another framework library");
    if (NoClassLeft(&ClassDriver))
        return;
    Class = CONTAINING_RECORD(((PLIBRARY_MODULE)ClassDriver.Info.Module)->ClassList.Flink, CLASS_LIBRARY, Driver.ListEntry);
    HOST_CHECK(Class->Library == ClassDriver.Info.Module);
}

/* A class driver that is bound to no framework library cannot offer a class library */
static VOID TestRegisteredByStranger(VOID)
{
    NTSTATUS Status;

    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    Status = LoadClass();
    HOST_CHECK_MSG(Status == STATUS_DRIVER_INTERNAL_ERROR, "class driver without a framework library: status %#x", (unsigned)Status);
    HOST_CHECK(ClassStarts == 0 && NoClassLeft(&First));
    Unbind(&First);
    CheckNothingLeft("class driver without a framework library");
}

static VOID TestTwoClasses(VOID)
{
    Start(0);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_SUCCESS);
    HOST_CHECK(BindNamedClass(&First, &SecondClass, L"OtherCx") == STATUS_SUCCESS);
    HOST_CHECK(ClassLoads == 1 && OtherClassLoaded && ClassClients == 2 && FirstClass.ClassModule != SecondClass.ClassModule);
    HOST_CHECK(((PCLASS_LIBRARY)SecondClass.ClassModule)->Driver.Device == NULL);
    UnbindClass(&First, &FirstClass);
    HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_SUCCESS && ClassLoads == 1);
    UnbindClass(&First, &SecondClass);
    UnbindClass(&First, &FirstClass);
    HOST_CHECK(ClassClients == 0 && IsListEmpty(ClassesOf(&First)));
    UnloadLoader();
    HOST_CHECK(ClassStops == 2 && ClassUnloads == 1 && !OtherClassLoaded);
}

static VOID TestUnknownClient(VOID)
{
    WDF_BIND_INFO Unknown;

    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_SUCCESS);
    UnbindClass(&First, &FirstClass);
    Unknown = First.Info;
    ClassBindFails = TRUE;
    HOST_CHECK(WdfVersionBindClass(&Unknown, First.Globals, &FirstClass) == STATUS_INVALID_DEVICE_STATE);
    HOST_CHECK(FirstClass.ClassModule == NULL && IsListEmpty(ClassesOf(&First)) && !NoClassLeft(&First));
}

static VOID TestUnloadRefused(VOID)
{
    Start(0);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_SUCCESS);
    UnbindClass(&First, &FirstClass);
    ClassUnloadFails = TRUE;
    UnloadLoader();
    HOST_CHECK(ClassStops == 1 && ClassUnloads == 1);
}

static VOID TestNoLock(VOID)
{
    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    NoLock = TRUE;
    HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(FirstClass.ClassModule == NULL && NoClassLeft(&First) && ClassLoads == 0);
    NoLock = FALSE;
    Unbind(&First);
    CheckNothingLeft("no lock");
}

static NTSTATUS RegisterAndClaimLoaded(VOID)
{
    UNICODE_STRING Device = RTL_CONSTANT_STRING(L"\\Device\\TestCx");

    HOST_CHECK(WdfRegisterClassLibrary(&ClassInfo, &CLASS->Path, &Device) == STATUS_SUCCESS);
    return STATUS_IMAGE_ALREADY_LOADED;
}

static VOID TestRegisteredMeanwhile(VOID)
{
    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    WhenClassLoads = RegisterAndClaimLoaded;
    HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_SUCCESS && ClassClients == 1);
    UnbindClass(&First, &FirstClass);
}

/* The module describes the image that was loaded for it */
static VOID TestModuleInformation(VOID)
{
    PCLASS_LIBRARY Module;

    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    ClassInfo.Version.Minor = 7;
    HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_SUCCESS);
    Module = FirstClass.ClassModule;
    HOST_CHECK_MSG(Module->Version.Major == 1 && Module->Version.Minor == 7, "class version %u.%u", (unsigned)Module->Version.Major,
                   (unsigned)Module->Version.Minor);
    HOST_CHECK(Module->Driver.ImageBase == (PVOID)CLASS && Module->Driver.ImageSize == 0x4000);
    HOST_CHECK(Module->Driver.Image.Length == 10 * sizeof(WCHAR) && !memcmp(Module->Driver.Image.Buffer, L"testcx.sys", 20));
    UnbindClass(&First, &FirstClass);
}

static VOID TestBootClassStays(VOID)
{
    Start(0);
    CLASS->Start = 0;
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    HOST_CHECK(BindClass(&First, &FirstClass) == STATUS_SUCCESS);
    UnbindClass(&First, &FirstClass);
    UnloadLoader();
    HOST_CHECK_MSG(ClassStops == 0 && ClassUnloads == 0 && ClassLoaded, "a boot class library was unloaded");
}

/* Every allocation fails once */
static VOID TestNoMemory(VOID)
{
    ULONG Allocation;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    for (Allocation = 1; !NT_SUCCESS(Status) && Allocation < 40; Allocation++)
    {
        Start(3);
        HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
        FailBlock = Allocation;
        Status = BindClass(&First, &FirstClass);
        HOST_CHECK_MSG(FailBlock || Status == STATUS_INSUFFICIENT_RESOURCES || Status == STATUS_NO_MEMORY || Status == STATUS_SUCCESS,
                       "allocation %u: status %#x", Allocation, (unsigned)Status);
        if (NT_SUCCESS(Status) && !FailBlock)
        {
            UnbindClass(&First, &FirstClass);
            Status = STATUS_UNSUCCESSFUL;
            continue;
        }
        if (NT_SUCCESS(Status))
            break;
        FailBlock = 0;
        HOST_CHECK(FirstClass.ClassModule == NULL && NoClassLeft(&First) && IsListEmpty(ClassesOf(&First)) && OpenKeys == 0);
        Unbind(&First);
        CheckNothingLeft("no memory");
    }
    HOST_CHECK(Allocation > 5 && Allocation < 40);
}

/* The service is named in the registry, or it is the class name with both versions */
static PCWSTR ServiceValue;
static ULONG ServiceType, Depth;
static WCHAR Opened[4][128];
static ULONG FailingDepth;

static NTSTATUS OpenClassKey(POBJECT_ATTRIBUTES ObjectAttributes, PHANDLE KeyHandle)
{
    ULONG Level = ObjectAttributes->RootDirectory ? (ULONG)(ULONG_PTR)ObjectAttributes->RootDirectory : 0;

    HOST_CHECK_MSG(ObjectAttributes->Attributes & OBJ_KERNEL_HANDLE, "a key was opened with a user handle");
    if (Level == 0 && (ObjectAttributes->ObjectName->Length != sizeof(CLASS_VERSIONS) - sizeof(WCHAR) ||
                       memcmp(ObjectAttributes->ObjectName->Buffer, CLASS_VERSIONS, sizeof(CLASS_VERSIONS) - sizeof(WCHAR))))
    {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    HOST_CHECK(Level < RTL_NUMBER_OF(Opened) && Level == Depth);
    if (Level == FailingDepth)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    memset(Opened[Level], 0, sizeof(Opened[Level]));
    memcpy(Opened[Level], ObjectAttributes->ObjectName->Buffer, ObjectAttributes->ObjectName->Length);
    Depth = Level + 1;
    *KeyHandle = (HANDLE)(ULONG_PTR)Depth;
    return STATUS_SUCCESS;
}

static BOOLEAN ReadClassKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, ULONG *Type, const VOID **Data, ULONG *Size)
{
    HOST_CHECK((ULONG_PTR)KeyHandle == 4 && !wcscmp(ValueName->Buffer, L"Service"));
    if (!ServiceValue)
        return FALSE;
    *Type = ServiceType;
    *Data = ServiceValue;
    *Size = (ULONG)((wcslen(ServiceValue) + 1) * sizeof(WCHAR));
    return TRUE;
}

static VOID CheckServicePath(PCSTR What, PCWSTR ClassName, ULONG ClassMajor, ULONG Major, NTSTATUS Expected, PCWSTR ExpectedPath)
{
    WDF_CLASS_BIND_INFO Class = {0};
    WDF_BIND_INFO Info = {0};
    UNICODE_STRING Path = {0};
    NTSTATUS Status;
    ULONG i;

    BlockCount = OpenKeys = Depth = 0;
    Class.ClassName = (PWSTR)ClassName;
    Class.Version.Major = ClassMajor;
    Info.Version.Major = Major;
    Status = ServiceOfClass(&Class, &Info, &Path);
    HOST_CHECK_MSG(NT_SUCCESS(Status) == NT_SUCCESS(Expected), "%s: status %#x", What, (unsigned)Status);
    HOST_CHECK_MSG(OpenKeys == 0, "%s: %u keys left", What, OpenKeys);
    if (NT_SUCCESS(Status) && ExpectedPath)
    {
        HOST_CHECK_MSG(Path.Length == wcslen(ExpectedPath) * sizeof(WCHAR) && !memcmp(Path.Buffer, ExpectedPath, Path.Length),
                       "%s: another path", What);
    }
    if (NT_SUCCESS(Status))
        ExFreePool(Path.Buffer);
    for (i = 0; i < BlockCount; i++)
        HOST_CHECK_MSG(Blocks[i].Freed, "%s: a block of %zu bytes is left", What, (size_t)Blocks[i].Size);
}

static VOID StartRegistry(VOID)
{
    Start(3);
    OpenOtherKey = OpenClassKey;
    ReadOtherValue = ReadClassKey;
    ServiceType = REG_SZ;
    ServiceValue = L"SomeCx";
    FailingDepth = 9;
}

static VOID TestServiceFromRegistry(VOID)
{
    StartRegistry();
    CheckServicePath("registry", L"TestCx", 1, 33, STATUS_SUCCESS, SERVICES L"SomeCx");
    HOST_CHECK(!wcscmp(Opened[0], CLASS_VERSIONS) && !wcscmp(Opened[1], L"TestCx\\Versions"));
    HOST_CHECK(!wcscmp(Opened[2], L"1") && !wcscmp(Opened[3], L"33"));
}

static VOID TestDefaultService(VOID)
{
    StartRegistry();
    for (FailingDepth = 0; FailingDepth < 4; FailingDepth++)
        CheckServicePath("key missing", L"TestCx", 1, 1, STATUS_SUCCESS, SERVICES L"TestCx0101");
    FailingDepth = 9;
    ServiceValue = NULL;
    CheckServicePath("value missing", L"TestCx", 1, 2, STATUS_SUCCESS, SERVICES L"TestCx0102");
    ServiceValue = L"SomeCx";
    ServiceType = REG_DWORD;
    CheckServicePath("value of another type", L"TestCx", 12, 34, STATUS_SUCCESS, SERVICES L"TestCx1234");
}

static VOID TestLongVersions(VOID)
{
    StartRegistry();
    FailingDepth = 0;
    CheckServicePath("three digits", L"TestCx", 100, 1, STATUS_SUCCESS, SERVICES L"TestCx10001");
    CheckServicePath("ten digits", L"TestCx", 1234567890, 1234567890, STATUS_SUCCESS, SERVICES L"TestCx12345678901234567890");
}

/* A bind whose version numbers are long fails or finds nothing, it does not free its name twice */
static VOID TestLongVersionBind(VOID)
{
    NTSTATUS Status;

    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    memset(&FirstClass, 0, sizeof(FirstClass));
    FirstClass.Size = sizeof(FirstClass);
    FirstClass.ClassName = L"TestCx";
    FirstClass.Version.Major = 1234567;
    Status = WdfVersionBindClass(&First.Info, First.Globals, &FirstClass);
    HOST_CHECK_MSG(!NT_SUCCESS(Status), "status %#x", (unsigned)Status);
    Unbind(&First);
    CheckNothingLeft("long version");
}

static VOID TestLongNames(VOID)
{
    static WCHAR Name[40000];
    ULONG Lengths[] = {200, 32767, 39999};
    ULONG i, j;

    StartRegistry();
    FailingDepth = 0;
    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        for (j = 0; j < Lengths[i]; j++)
            Name[j] = L'n';
        Name[Lengths[i]] = UNICODE_NULL;
        CheckServicePath("long class name", Name, 1, 1, i ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS, NULL);
    }
}

/* A second client that comes while the class library is being loaded waits for it */
static pthread_t OtherThread;
static NTSTATUS SecondStatus;
static ULONG SecondLoads;
static BOOLEAN SecondDone;

static void *BindSecondClass(void *Argument)
{
    SecondStatus = BindClass(&Second, &SecondClass);
    pthread_mutex_lock(&StubLock);
    SecondDone = TRUE;
    pthread_cond_broadcast(&StubChanged);
    pthread_mutex_unlock(&StubLock);
    HOST_CHECK(HeldResources == 0);
    return NULL;
}

static NTSTATUS LoadWhileOtherBinds(VOID)
{
    UNICODE_STRING Device = RTL_CONSTANT_STRING(L"\\Device\\TestCx");

    if (ClassLoads > 1)
    {
        pthread_mutex_lock(&StubLock);
        SecondLoads++;
        pthread_cond_broadcast(&StubChanged);
        pthread_mutex_unlock(&StubLock);
        return ClassLoaded ? STATUS_IMAGE_ALREADY_LOADED : STATUS_UNSUCCESSFUL;
    }
    pthread_create(&OtherThread, NULL, BindSecondClass, NULL);
    pthread_mutex_lock(&StubLock);
    while (!Waiting && !SecondLoads && !SecondDone)
        pthread_cond_wait(&StubChanged, &StubLock);
    pthread_mutex_unlock(&StubLock);
    HOST_CHECK_MSG(Waiting == 1, "the second client did not wait for the class library");
    if (ClassMissing)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    ClassLoaded = TRUE;
    return WdfRegisterClassLibrary(&ClassInfo, &CLASS->Path, &Device);
}

static VOID CheckTwoThreads(BOOLEAN Missing)
{
    NTSTATUS Status;

    Start(Missing ? 3 : 0);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS && Bind(&Second) == STATUS_SUCCESS);
    ClassMissing = Missing;
    WhenClassLoads = LoadWhileOtherBinds;
    Status = BindClass(&First, &FirstClass);
    pthread_join(OtherThread, NULL);
    HOST_CHECK_MSG(NT_SUCCESS(Status) == !Missing && NT_SUCCESS(SecondStatus) == !Missing, "first %#x, second %#x", (unsigned)Status,
                   (unsigned)SecondStatus);
    HOST_CHECK_MSG(SecondLoads == (Missing ? 1 : 0), "the class library was loaded %u times more", SecondLoads);
    if (!Missing)
    {
        HOST_CHECK(FirstClass.ClassModule == SecondClass.ClassModule && ClassStarts == 1 && ClassClients == 2);
        UnbindClass(&First, &FirstClass);
        UnbindClass(&Second, &SecondClass);
        UnloadLoader();
        return;
    }
    HOST_CHECK(NoClassLeft(&First) && !FirstClass.ClassModule && !SecondClass.ClassModule);
    Unbind(&First);
    Unbind(&Second);
    CheckNothingLeft("two clients without a class library");
}

static VOID TestTwoThreads(VOID)
{
    CheckTwoThreads(FALSE);
}

static VOID TestTwoThreadsMissing(VOID)
{
    CheckTwoThreads(TRUE);
}

int main(void)
{
    RUN_CASE(TestOneClient);
    RUN_CASE(TestTwoClients);
    RUN_CASE(TestOtherLibrary);
    RUN_CASE(TestUnbindOnly);
    RUN_CASE(TestClassMissing);
    RUN_CASE(TestClassStartFails);
    RUN_CASE(TestClassWithoutDevice);
    RUN_CASE(TestNotRegistered);
    RUN_CASE(TestDriverFails);
    RUN_CASE(TestLoadedLater);
    RUN_CASE(TestBindFails);
    RUN_CASE(TestRegisteredFirst);
    RUN_CASE(TestRegisteredMeanwhile);
    RUN_CASE(TestRegistrationFails);
    RUN_CASE(TestRegistrationWithoutLibrary);
    RUN_CASE(TestRegisteredForItsLibrary);
    RUN_CASE(TestRegisteredByStranger);
    RUN_CASE(TestTwoClasses);
    RUN_CASE(TestUnknownClient);
    RUN_CASE(TestUnloadRefused);
    RUN_CASE(TestNoLock);
    RUN_CASE(TestModuleInformation);
    RUN_CASE(TestBootClassStays);
    RUN_CASE(TestNoMemory);
    RUN_CASE(TestServiceFromRegistry);
    RUN_CASE(TestDefaultService);
    RUN_CASE(TestLongVersions);
    RUN_CASE(TestLongVersionBind);
    RUN_CASE(TestLongNames);
    RUN_CASE(TestTwoThreads);
    RUN_CASE(TestTwoThreadsMissing);
    return HOST_CHECK_DONE();
}
