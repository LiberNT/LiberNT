/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The WDF loader unloads a framework library once, after its last client, and frees its module last
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/drivers/wdf/wdfldr/common.c"
#include "sdk/lib/drivers/wdf/wdfldr/registry.c"
#include "sdk/lib/drivers/wdf/wdfldr/library.c"
#include "sdk/lib/drivers/wdf/wdfldr/class.c"
#include "sdk/lib/drivers/wdf/wdfldr/wdfldr.c"
#include <hostrt.h>
#include <stdlib.h>

#define SERVICES L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\"
#define FREED 0xDD

typedef struct _BLOCK
{
    PUCHAR Memory;
    SIZE_T Size;
    BOOLEAN Freed;
} BLOCK;

typedef struct _SERVICE
{
    UNICODE_STRING Path;
    PCWSTR ImagePath;
    PCSTR Image;
    ULONG Start;
} SERVICE, *PSERVICE;

typedef struct _CLIENT
{
    PSERVICE Service;
    WDF_BIND_INFO Info;
    PWDF_COMPONENT_GLOBALS Globals;
} CLIENT, *PCLIENT;

static SERVICE Services[] =
{
    { RTL_CONSTANT_STRING(SERVICES L"Wdf01000"), L"system32\\drivers\\Wdf01000.sys", "\\SystemRoot\\system32\\drivers\\Wdf01000.sys", 3 },
    { RTL_CONSTANT_STRING(SERVICES L"First"), L"system32\\drivers\\first.sys", "\\SystemRoot\\system32\\drivers\\first.sys", 3 },
    { RTL_CONSTANT_STRING(SERVICES L"Second"), L"system32\\drivers\\second.sys", "\\SystemRoot\\system32\\drivers\\second.sys", 3 },
};
#define LIBRARY (&Services[0])

static CLIENT First = { &Services[1] };
static CLIENT Second = { &Services[2] };

static BLOCK Blocks[512];
static ULONG BlockCount;
static ULONG HeldResources;
static ULONG OpenKeys, FileReferences;
static ULONG Loads, Unloads, Commissions, Decommissions, Registered;
static BOOLEAN LibraryLoaded, LoadFails, RegistersNothing, AuxFails;
static VOID (*WhenSecondIsRead)(VOID);
static VOID (*WhenLibraryUnloads)(VOID);
static DRIVER_OBJECT LibraryDriver;
static DEVICE_OBJECT LibraryDevice = { .DriverObject = &LibraryDriver };
static FILE_OBJECT LibraryFile;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    BLOCK *Block = &Blocks[BlockCount];

    if (BlockCount == RTL_NUMBER_OF(Blocks))
        HostFail("the test tracks too few blocks");
    Block->Memory = malloc(NumberOfBytes);
    Block->Size = NumberOfBytes;
    Block->Freed = FALSE;
    memset(Block->Memory, 0xA5, NumberOfBytes);
    BlockCount++;
    return Block->Memory;
}

VOID NTAPI ExFreePool(PVOID P)
{
    ULONG i;

    for (i = 0; i < BlockCount; i++)
    {
        if (Blocks[i].Memory == P)
        {
            HOST_CHECK_MSG(!Blocks[i].Freed, "a block of %zu bytes was freed twice", (size_t)Blocks[i].Size);
            Blocks[i].Freed = TRUE;
            memset(P, FREED, Blocks[i].Size);
            return;
        }
    }
    HOST_CHECK_MSG(FALSE, "%p was freed but never allocated", P);
}

static BOOLEAN IsFreed(PVOID Address)
{
    ULONG i;

    for (i = 0; i < BlockCount; i++)
    {
        if ((PUCHAR)Address >= Blocks[i].Memory && (PUCHAR)Address < Blocks[i].Memory + Blocks[i].Size)
            return Blocks[i].Freed;
    }
    return FALSE;
}

BOOLEAN NTAPI ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait)
{
    HOST_CHECK_MSG(!IsFreed(Resource), "a lock in freed memory was taken");
    if (IsFreed(Resource))
        return FALSE;
    HOST_CHECK_MSG(Resource->ActiveCount == 0, "a lock was taken while it was held");
    Resource->ActiveCount++;
    Resource->Flag |= 0x80;
    Resource->OwnerEntry.OwnerThread = (ERESOURCE_THREAD)KeGetCurrentThread();
    HeldResources++;
    return TRUE;
}

VOID NTAPI ExReleaseResourceLite(PERESOURCE Resource)
{
    HeldResources--;
    HOST_CHECK_MSG(!IsFreed(Resource), "a lock in freed memory was released");
    if (IsFreed(Resource))
        return;
    HOST_CHECK_MSG(Resource->ActiveCount == 1, "a lock was released while it was free");
    Resource->ActiveCount = 0;
    Resource->Flag &= ~0x80;
}

NTSTATUS NTAPI ExDeleteResourceLite(PERESOURCE Resource)
{
    HOST_CHECK_MSG(!IsFreed(Resource), "a lock in freed memory was deleted");
    HOST_CHECK_MSG(IsFreed(Resource) || Resource->ActiveCount == 0, "a lock was deleted while it was held");
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    VOID (*Hook)(VOID) = WhenSecondIsRead;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Services); i++)
    {
        if (RtlEqualUnicodeString(ObjectAttributes->ObjectName, &Services[i].Path, TRUE))
        {
            if (Hook && &Services[i] == Second.Service)
            {
                WhenSecondIsRead = NULL;
                Hook();
            }
            OpenKeys++;
            *KeyHandle = (HANDLE)&Services[i];
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    OpenKeys--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName,
                               KEY_VALUE_INFORMATION_CLASS KeyValueInformationClass, PVOID KeyValueInformation,
                               ULONG Length, PULONG ResultLength)
{
    PSERVICE Service = (PSERVICE)KeyHandle;
    PKEY_VALUE_PARTIAL_INFORMATION Info = KeyValueInformation;
    BOOLEAN IsStart = !wcscmp(ValueName->Buffer, L"Start");
    const VOID *Data = IsStart ? (const VOID *)&Service->Start : Service->ImagePath;
    ULONG Size = IsStart ? sizeof(ULONG) : (ULONG)((wcslen(Service->ImagePath) + 1) * sizeof(WCHAR));

    *ResultLength = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + Size;
    if (Length < *ResultLength)
        return STATUS_BUFFER_TOO_SMALL;
    Info->Type = IsStart ? REG_DWORD : REG_EXPAND_SZ;
    Info->DataLength = Size;
    memcpy(Info->Data, Data, Size);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI AuxKlibQueryModuleInformation(PULONG BufferSize, ULONG ElementSize, PAUX_MODULE_EXTENDED_INFO Images)
{
    ULONG i;

    if (AuxFails)
        return STATUS_UNSUCCESSFUL;
    *BufferSize = sizeof(*Images) * RTL_NUMBER_OF(Services);
    for (i = 0; Images && i < RTL_NUMBER_OF(Services); i++)
    {
        Images[i].BasicInfo.ImageBase = &Services[i];
        Images[i].ImageSize = 0x1000 * (i + 1);
        Images[i].FileNameOffset = sizeof("\\SystemRoot\\system32\\drivers\\") - 1;
        strcpy(Images[i].FullPathName, Services[i].Image);
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoGetDeviceObjectPointer(PUNICODE_STRING ObjectName, ACCESS_MASK DesiredAccess, PFILE_OBJECT *FileObject,
                                        PDEVICE_OBJECT *DeviceObject)
{
    FileReferences++;
    *FileObject = &LibraryFile;
    *DeviceObject = &LibraryDevice;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &LibraryFile);
    return --FileReferences;
}

static NTSTATUS NTAPI Commission(VOID)
{
    HOST_CHECK_MSG(HeldResources == 0, "the library was called with a loader lock held");
    Commissions++;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI Decommission(VOID)
{
    HOST_CHECK_MSG(HeldResources == 0, "the library was told to stop with a loader lock held");
    HOST_CHECK_MSG(LibraryLoaded, "a library that is not loaded was called");
    HOST_CHECK_MSG(Registered == 0, "the library was told to stop with clients left");
    Decommissions++;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI RegisterClient(PWDF_BIND_INFO Info, PWDF_COMPONENT_GLOBALS *ComponentGlobals, PVOID *Context)
{
    HOST_CHECK_MSG(LibraryLoaded, "a library that is not loaded was given a client");
    Registered++;
    *ComponentGlobals = (PWDF_COMPONENT_GLOBALS)Info;
    *Context = Info;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI UnregisterClient(PWDF_BIND_INFO Info, PWDF_COMPONENT_GLOBALS DriverGlobals)
{
    Registered--;
    return STATUS_SUCCESS;
}

static WDF_LIBRARY_INFO LibraryInfo =
{
    sizeof(LibraryInfo), Commission, Decommission, RegisterClient, UnregisterClient, { 1, 33, 0 }
};

NTSTATUS NTAPI ZwLoadDriver(PUNICODE_STRING DriverServiceName)
{
    UNICODE_STRING Device = RTL_CONSTANT_STRING(L"\\Device\\KMDF0");
    NTSTATUS Status = STATUS_SUCCESS;

    HOST_CHECK_MSG(HeldResources == 0, "a driver was loaded with a loader lock held");
    HOST_CHECK(RtlEqualUnicodeString(DriverServiceName, &LIBRARY->Path, TRUE));
    Loads++;
    if (LoadFails)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (LibraryLoaded)
        return STATUS_IMAGE_ALREADY_LOADED;
    LibraryLoaded = TRUE;
    if (!RegistersNothing)
        Status = WdfRegisterLibrary(&LibraryInfo, DriverServiceName, &Device);
    if (!NT_SUCCESS(Status))
        LibraryLoaded = FALSE;
    return Status;
}

NTSTATUS NTAPI ZwUnloadDriver(PUNICODE_STRING DriverServiceName)
{
    VOID (*Hook)(VOID) = WhenLibraryUnloads;

    HOST_CHECK_MSG(HeldResources == 0, "a driver was unloaded with a loader lock held");
    HOST_CHECK_MSG(LibraryLoaded, "a driver that is not loaded was unloaded");
    HOST_CHECK(RtlEqualUnicodeString(DriverServiceName, &LIBRARY->Path, TRUE));
    if (Hook)
    {
        WhenLibraryUnloads = NULL;
        Hook();
    }
    Unloads++;
    LibraryLoaded = FALSE;
    return STATUS_SUCCESS;
}

static VOID Start(ULONG LibraryStart)
{
    LIBRARY->Start = LibraryStart;
    memset(&WdfLdrGlobals, 0, sizeof(WdfLdrGlobals));
    InitializeListHead(&WdfLdrGlobals.LoadedModulesList);
    gAlreadyUnloaded = FALSE;
    BlockCount = HeldResources = OpenKeys = FileReferences = 0;
    Loads = Unloads = Commissions = Decommissions = Registered = 0;
    LibraryLoaded = LoadFails = RegistersNothing = AuxFails = FALSE;
}

static NTSTATUS Bind(PCLIENT Client)
{
    static WDFFUNC Functions[1];

    memset(&Client->Info, 0, sizeof(Client->Info));
    Client->Info.Size = sizeof(Client->Info);
    Client->Info.Component = L"KmdfLibrary";
    Client->Info.Version.Major = 1;
    Client->Info.Version.Minor = 33;
    Client->Info.FuncTable = Functions;
    return WdfVersionBind(NULL, &Client->Service->Path, &Client->Info, &Client->Globals);
}

static VOID Unbind(PCLIENT Client)
{
    WdfVersionUnbind(&Client->Service->Path, &Client->Info, Client->Globals);
    HOST_CHECK_MSG(Client->Info.Module == NULL, "an unbound client still points to the library");
}

static VOID CheckNothingLeft(PCSTR What)
{
    ULONG i;
    SIZE_T j;

    HOST_CHECK_MSG(IsListEmpty(&WdfLdrGlobals.LoadedModulesList), "%s: a module stayed on the list", What);
    HOST_CHECK_MSG(HeldResources == 0 && OpenKeys == 0 && FileReferences == 0,
                   "%s: %u locks, %u keys, %u device references left", What, HeldResources, OpenKeys, FileReferences);
    for (i = 0; i < BlockCount; i++)
    {
        HOST_CHECK_MSG(Blocks[i].Freed, "%s: a block of %zu bytes was left behind", What, (size_t)Blocks[i].Size);
        for (j = 0; Blocks[i].Freed && j < Blocks[i].Size && Blocks[i].Memory[j] == FREED; j++)
            ;
        HOST_CHECK_MSG(!Blocks[i].Freed || j == Blocks[i].Size,
                       "%s: a block of %zu bytes was written at offset %zu after it was freed", What,
                       (size_t)Blocks[i].Size, (size_t)j);
    }
}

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
    DllUnload();
    HOST_CHECK(Unloads == 1 && Decommissions == 1);
    CheckNothingLeft("loader unload");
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
    LinkFailure();
    LoaderUnload();
    LastClientLeavesWhileAnotherBinds();
    ClientBindsDuringUnload();
    return HOST_CHECK_DONE();
}
