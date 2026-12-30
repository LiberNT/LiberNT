/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The WDF loader unloads a framework library once, after its last client, and frees its module last
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wdfldrstubs.h"

static VOID LastClientUnloadsLibrary(VOID)
{
    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    HOST_CHECK(Bind(&Second) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Loads == 1 && Commissions == 1 && Registered == 2, "two clients did not share one library");
    HOST_CHECK(First.Info.Module == Second.Info.Module);
    Unbind(&First);
    HOST_CHECK_MSG(Unloads == 0 && Decommissions == 0 && LibraryLoaded, "the library went with a client left");
    Unbind(&Second);
    HOST_CHECK_MSG(Unloads == 1 && Decommissions == 1 && !LibraryLoaded, "%u unloads and %u decommissions for the last client",
                   Unloads, Decommissions);
    CheckNothingLeft("last client");
}

static VOID LibraryComesBack(VOID)
{
    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    Unbind(&First);
    CheckNothingLeft("first round");
    InitializeListHead(&WdfLdrGlobals.LoadedModulesList);
    HOST_CHECK_MSG(Bind(&First) == STATUS_SUCCESS, "no client could bind after the library was unloaded");
    HOST_CHECK(Loads == 2 && LibraryLoaded);
    Unbind(&First);
    HOST_CHECK(Unloads == 2 && Decommissions == 2);
    CheckNothingLeft("second round");
}

static VOID LibraryLoadedFirst(VOID)
{
    Start(3);
    HOST_CHECK(ZwLoadDriver(&LIBRARY->Path) == STATUS_SUCCESS);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Loads == 1, "a registered library was loaded again");
    Unbind(&First);
    HOST_CHECK(Unloads == 1 && Decommissions == 1);
    CheckNothingLeft("library loaded before its client");
}

static VOID BootLibraryStays(VOID)
{
    PLIBRARY_MODULE Library;

    Start(0);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    Library = First.Info.Module;
    Unbind(&First);
    HOST_CHECK_MSG(Unloads == 0 && Decommissions == 0 && LibraryLoaded, "a boot library was unloaded");
    HOST_CHECK(Bind(&Second) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Loads == 1 && Second.Info.Module == Library, "a boot library was not reused");
    Unbind(&Second);
    HOST_CHECK(!IsListEmpty(&WdfLdrGlobals.LoadedModulesList) && !IsFreed(Library));
    HOST_CHECK(Library->LibraryRefCount == 1 && Library->ClientRefCount == 0);
}

static VOID UnknownClient(VOID)
{
    PLIBRARY_MODULE Library;

    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    Library = First.Info.Module;
    HOST_CHECK_MSG(!LibraryUnlinkClient(Library, &Second.Info), "a client that was never bound was unlinked");
    HOST_CHECK(Unloads == 0 && Library->ClientRefCount == 1 && Library->LibraryRefCount == 1);
    Unbind(&First);
    CheckNothingLeft("unknown client");
}

static VOID LoadFailure(VOID)
{
    Start(3);
    LoadFails = TRUE;
    HOST_CHECK(Bind(&First) == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK(Loads == 1 && Unloads == 0 && Decommissions == 0);
    CheckNothingLeft("library that cannot be loaded");
    Start(3);
    RegistersNothing = TRUE;
    HOST_CHECK(Bind(&First) == STATUS_NOT_SAFE_MODE_DRIVER);
    HOST_CHECK(Decommissions == 0);
    CheckNothingLeft("library that does not register");
}

static VOID RegistrationFailure(PBOOLEAN Failure, NTSTATUS Expected, ULONG Calls, PCSTR What)
{
    NTSTATUS Status;

    Start(3);
    *Failure = TRUE;
    Status = Bind(&First);
    HOST_CHECK_MSG(Status == Expected, "%s, loaded for a client: status %#x", What, (unsigned)Status);
    HOST_CHECK_MSG(Loads == 1 && Commissions == Calls && Decommissions == 0 && Unloads == 0 && !First.Info.Module,
                   "%s, loaded for a client: %u starts, %u stops, %u unloads", What, Commissions, Decommissions, Unloads);
    CheckNothingLeft(What);
    *Failure = AuxFails = FALSE;
    HOST_CHECK_MSG(Bind(&First) == STATUS_SUCCESS, "%s: no client could bind after the failure", What);
    Unbind(&First);
    CheckNothingLeft(What);
    if (Failure == &AuxFailsInLibrary)
        return;
    Start(3);
    *Failure = TRUE;
    Status = ZwLoadDriver(&LIBRARY->Path);
    HOST_CHECK_MSG(Status == Expected && Commissions == Calls, "%s, loaded on its own: status %#x, %u starts", What,
                   (unsigned)Status, Commissions);
    CheckNothingLeft(What);
}

static VOID LibraryKnowsItsClient(VOID)
{
    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    HOST_CHECK_MSG(ClientPath == &First.Service->Path, "the library was not told the service path of its client");
    Unbind(&First);
    CheckNothingLeft("library that knows its client");
}

static VOID LinkFailure(VOID)
{
    Start(3);
    HOST_CHECK(ZwLoadDriver(&LIBRARY->Path) == STATUS_SUCCESS);
    AuxFails = TRUE;
    HOST_CHECK(Bind(&First) == STATUS_UNSUCCESSFUL);
    HOST_CHECK_MSG(Unloads == 1 && Decommissions == 1, "the library stayed after its only client could not be linked");
    CheckNothingLeft("client that cannot be linked");
}

static VOID LoaderUnload(VOID)
{
    Start(3);
    HOST_CHECK(ZwLoadDriver(&LIBRARY->Path) == STATUS_SUCCESS);
    HOST_CHECK(DllUnload() == STATUS_SUCCESS);
    HOST_CHECK(Unloads == 1 && Decommissions == 1);
    HOST_CHECK(DllUnload() == STATUS_SUCCESS);
    CheckNothingLeft("loader unload");
}

static VOID ClassRegistration(VOID)
{
    BOOLEAN *Failures[] = { &OpenFails, &ClassStartFails };
    ULONG i;

    Start(3);
    HOST_CHECK_MSG(!NT_SUCCESS(LoadClass()), "a class library was registered without a library");
    CheckNothingLeft("class library without a library");

    Start(3);
    HOST_CHECK(ZwLoadDriver(&LIBRARY->Path) == STATUS_SUCCESS);
    HOST_CHECK(LoadClass() == STATUS_SUCCESS && ClassStarts == 1);
    DllUnload();
    HOST_CHECK(ClassStops == 1 && !ClassLoaded && Unloads == 1);
    CheckNothingLeft("class library");

    for (i = 0; i < RTL_NUMBER_OF(Failures); i++)
    {
        Start(3);
        HOST_CHECK(ZwLoadDriver(&LIBRARY->Path) == STATUS_SUCCESS);
        *Failures[i] = TRUE;
        HOST_CHECK_MSG(!NT_SUCCESS(LoadClass()), "failure %u of a class library was lost", i);
        DllUnload();
        HOST_CHECK_MSG(ClassStops == 0, "a class library that did not start was stopped");
        CheckNothingLeft("class library that fails to start");
    }
}

static VOID ClassClientBinds(VOID)
{
    WDF_CLASS_BIND_INFO Info;
    BOOLEAN *Failures[] = { &ClassMissing, &ClassStartFails, &ClassBindFails };
    ULONG i;

    for (i = 0; i <= RTL_NUMBER_OF(Failures); i++)
    {
        BOOLEAN Fails = i < RTL_NUMBER_OF(Failures);
        NTSTATUS Status;

        Start(3);
        HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
        if (Fails)
            *Failures[i] = TRUE;
        memset(&Info, 0, sizeof(Info));
        Info.Size = sizeof(Info);
        Info.ClassName = L"TestCx";
        Info.Version.Major = 1;
        Status = WdfVersionBindClass(&First.Info, First.Globals, &Info);
        HOST_CHECK_MSG(NT_SUCCESS(Status) == !Fails, "class bind %u: status %#x", i, (unsigned)Status);
        HOST_CHECK(ClassClients == !Fails && HeldResources == 0 && OpenKeys == 0);
        if (NT_SUCCESS(Status))
            WdfVersionUnbindClass(&First.Info, First.Globals, &Info);
        HOST_CHECK(ClassClients == 0 && Info.ClassModule == NULL);
        HOST_CHECK(IsListEmpty(&((PCLIENT_MODULE)CONTAINING_RECORD(((PLIBRARY_MODULE)First.Info.Module)->ClientsListHead.Flink,
                                                                  CLIENT_MODULE, LibListEntry))->ClassListHead));
    }
}

static VOID InterfaceQuery(VOID)
{
    WDF_LOADER_INTERFACE Standard = { { &GUID_WDF_LOADER_INTERFACE_STANDARD, sizeof(Standard) } };
    WDF_LOADER_INTERFACE_CLASS_BIND Class = { { &GUID_WDF_LOADER_INTERFACE_CLASS_BIND, sizeof(Class) } };
    WDF_LOADER_INTERFACE_DIAGNOSTIC Diagnostic = { { &GUID_WDF_LOADER_INTERFACE_DIAGNOSTIC, sizeof(Diagnostic) } };
    static const GUID Unknown = { 0x12345678 };
    WDF_INTERFACE_HEADER Other = { &Unknown, sizeof(Other) };

    HOST_CHECK(WdfLdrQueryInterface(&Standard.Header) == STATUS_SUCCESS && Standard.VersionBind == WdfVersionBind);
    HOST_CHECK(WdfLdrQueryInterface(&Class.Header) == STATUS_SUCCESS && Class.ClassUnbind == WdfVersionUnbindClass);
    HOST_CHECK(WdfLdrQueryInterface(&Diagnostic.Header) == STATUS_SUCCESS && Diagnostic.DiagnosticsValueByNameAsULONG);
    Standard.Header.InterfaceSize += 8;
    HOST_CHECK_MSG(WdfLdrQueryInterface(&Standard.Header) == STATUS_INVALID_PARAMETER, "an interface of another size was filled in");
    HOST_CHECK(WdfLdrQueryInterface(&Other) == STATUS_NOINTERFACE);
    HOST_CHECK(WdfLdrQueryInterface(NULL) == STATUS_INVALID_PARAMETER);
}

static VOID UnbindFirst(VOID) { Unbind(&First); }

static VOID LastClientLeavesWhileAnotherBinds(VOID)
{
    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    WhenSecondIsRead = UnbindFirst;
    HOST_CHECK_MSG(Bind(&Second) == STATUS_SUCCESS, "a client could not bind while the other one left");
    HOST_CHECK_MSG(Unloads == 0 && LibraryLoaded, "the library was unloaded under a client that was binding");
    if (Second.Info.Module)
        Unbind(&Second);
    HOST_CHECK(Unloads == 1 && Decommissions == 1);
    CheckNothingLeft("client leaving while another binds");
}

static VOID BindSecond(VOID)
{
    HOST_CHECK_MSG(Bind(&Second) == STATUS_IMAGE_ALREADY_LOADED, "a client was bound to a library that was going away");
}

static VOID ClientBindsDuringUnload(VOID)
{
    Start(3);
    HOST_CHECK(Bind(&First) == STATUS_SUCCESS);
    WhenLibraryUnloads = BindSecond;
    Unbind(&First);
    HOST_CHECK(Unloads == 1 && Decommissions == 1);
    CheckNothingLeft("client binding during the unload");
    HOST_CHECK(Bind(&Second) == STATUS_SUCCESS);
    Unbind(&Second);
    CheckNothingLeft("client binding after the unload");
}

int main(void)
{
    LastClientUnloadsLibrary();
    LibraryComesBack();
    LibraryLoadedFirst();
    BootLibraryStays();
    UnknownClient();
    LoadFailure();
    RegistrationFailure(&OpenFails, STATUS_OBJECT_NAME_NOT_FOUND, 0, "library without its device");
    RegistrationFailure(&AuxFailsInLibrary, STATUS_UNSUCCESSFUL, 0, "library whose image is not found");
    RegistrationFailure(&CommissionFails, STATUS_UNSUCCESSFUL, 1, "library that fails to start");
    LibraryKnowsItsClient();
    LinkFailure();
    LoaderUnload();
    ClassRegistration();
    ClassClientBinds();
    InterfaceQuery();
    LastClientLeavesWhileAnotherBinds();
    ClientBindsDuringUnload();
    return HOST_CHECK_DONE();
}
