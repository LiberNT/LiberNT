/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A framework library, a class library and two clients around the real WDF loader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "sdk/lib/drivers/wdf/wdfldr/common.c"
#include "sdk/lib/drivers/wdf/wdfldr/registry.c"
#include "sdk/lib/drivers/wdf/wdfldr/library.c"
#include "sdk/lib/drivers/wdf/wdfldr/class.c"
#include "sdk/lib/drivers/wdf/wdfldr/wdfldr.c"
#include <hostrt.h>
#include <pthread.h>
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
    { RTL_CONSTANT_STRING(SERVICES L"TestCx0101"), L"system32\\drivers\\testcx.sys", "\\SystemRoot\\system32\\drivers\\testcx.sys", 3 },
    { RTL_CONSTANT_STRING(SERVICES L"Wdf02000"), L"system32\\drivers\\Wdf02000.sys", "\\SystemRoot\\system32\\drivers\\Wdf02000.sys", 3 },
    { RTL_CONSTANT_STRING(SERVICES L"OtherCx0101"), L"system32\\drivers\\othercx.sys", "\\SystemRoot\\system32\\drivers\\othercx.sys", 3 },
};
#define LIBRARY (&Services[0])
#define CLASS (&Services[3])
#define OTHER_LIBRARY (&Services[4])
#define OTHER_CLASS (&Services[5])

static ULONG LibraryVersion = 1;
static CLIENT First = { &Services[1] };
static CLIENT Second = { &Services[2] };
static CLIENT ClassDriver = { &Services[3] };

static pthread_mutex_t StubLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t StubChanged = PTHREAD_COND_INITIALIZER;
static BLOCK Blocks[512];
static ULONG BlockCount, FailBlock;
static _Thread_local ULONG HeldResources;
static ULONG OpenKeys, FileReferences;
static ULONG Loads, Unloads, Commissions, Decommissions, Registered;
static BOOLEAN LibraryLoaded, LoadFails, RegistersNothing, OpenFails, CommissionFails, AuxFails, AuxFailsInLibrary;
static BOOLEAN ClassLoaded, ClassMissing, ClassStartFails, ClassBindFails, ClassUnloadFails, OtherLibraryLoaded, OtherClassLoaded;
static ULONG ClassLoads, ClassUnloads;
static ULONG ClassStarts, ClassStops, ClassClients;
static NTSTATUS Bind(PCLIENT Client);
static VOID Unbind(PCLIENT Client);
static PUNICODE_STRING ClientPath;
static VOID (*WhenSecondIsRead)(VOID);
static VOID (*WhenLibraryUnloads)(VOID);
static NTSTATUS (*WhenClassLoads)(VOID);
static NTSTATUS (*OpenOtherKey)(POBJECT_ATTRIBUTES ObjectAttributes, PHANDLE KeyHandle);
static BOOLEAN (*ReadOtherValue)(HANDLE KeyHandle, PUNICODE_STRING ValueName, ULONG *Type, const VOID **Data, ULONG *Size);
static DRIVER_OBJECT LibraryDriver;
static DEVICE_OBJECT LibraryDevice = { .DriverObject = &LibraryDriver };
static FILE_OBJECT LibraryFile;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    BLOCK *Block;

    pthread_mutex_lock(&StubLock);
    if (FailBlock && --FailBlock == 0)
    {
        pthread_mutex_unlock(&StubLock);
        return NULL;
    }
    if (BlockCount == RTL_NUMBER_OF(Blocks))
        HostFail("the test tracks too few blocks");
    Block = &Blocks[BlockCount++];
    Block->Memory = malloc(NumberOfBytes);
    Block->Size = NumberOfBytes;
    Block->Freed = FALSE;
    memset(Block->Memory, 0xA5, NumberOfBytes);
    pthread_mutex_unlock(&StubLock);
    return Block->Memory;
}

VOID NTAPI ExFreePool(PVOID P)
{
    ULONG i;

    pthread_mutex_lock(&StubLock);
    for (i = 0; i < BlockCount && Blocks[i].Memory != P; i++)
        ;
    HOST_CHECK_MSG(i < BlockCount, "%p was freed but never allocated", P);
    if (i < BlockCount)
    {
        HOST_CHECK_MSG(!Blocks[i].Freed, "a block of %zu bytes was freed twice", (size_t)Blocks[i].Size);
        Blocks[i].Freed = TRUE;
        memset(P, FREED, Blocks[i].Size);
    }
    pthread_mutex_unlock(&StubLock);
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
    BOOLEAN Freed;

    pthread_mutex_lock(&StubLock);
    Freed = IsFreed(Resource);
    HOST_CHECK_MSG(!Freed, "a lock in freed memory was taken");
    if (!Freed)
    {
        while (Resource->ActiveCount && Resource->OwnerEntry.OwnerThread != (ERESOURCE_THREAD)pthread_self())
            pthread_cond_wait(&StubChanged, &StubLock);
        HOST_CHECK_MSG(Resource->ActiveCount == 0, "a lock was taken while it was held");
        Resource->ActiveCount++;
        Resource->Flag |= 0x80;
        Resource->OwnerEntry.OwnerThread = (ERESOURCE_THREAD)pthread_self();
        HeldResources++;
    }
    pthread_mutex_unlock(&StubLock);
    return !Freed;
}

BOOLEAN NTAPI ExIsResourceAcquiredExclusiveLite(PERESOURCE Resource)
{
    return Resource->ActiveCount && Resource->OwnerEntry.OwnerThread == (ERESOURCE_THREAD)pthread_self();
}

VOID NTAPI ExReleaseResourceLite(PERESOURCE Resource)
{
    BOOLEAN Freed;

    pthread_mutex_lock(&StubLock);
    HeldResources--;
    Freed = IsFreed(Resource);
    HOST_CHECK_MSG(!Freed, "a lock in freed memory was released");
    if (!Freed)
    {
        HOST_CHECK_MSG(Resource->ActiveCount == 1, "a lock was released while it was free");
        Resource->ActiveCount = 0;
        Resource->Flag &= ~0x80;
        pthread_cond_broadcast(&StubChanged);
    }
    pthread_mutex_unlock(&StubLock);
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
    if (OpenOtherKey && NT_SUCCESS(OpenOtherKey(ObjectAttributes, KeyHandle)))
    {
        OpenKeys++;
        return STATUS_SUCCESS;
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
    ULONG Type = IsStart ? REG_DWORD : REG_EXPAND_SZ;
    const VOID *Data;
    ULONG Size;

    if (Service >= Services && Service < Services + RTL_NUMBER_OF(Services))
    {
        Data = IsStart ? (const VOID *)&Service->Start : Service->ImagePath;
        Size = IsStart ? sizeof(ULONG) : (ULONG)((wcslen(Service->ImagePath) + 1) * sizeof(WCHAR));
    }
    else if (!ReadOtherValue || !ReadOtherValue(KeyHandle, ValueName, &Type, &Data, &Size))
    {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    *ResultLength = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + Size;
    if (Length < *ResultLength)
        return STATUS_BUFFER_TOO_SMALL;
    Info->Type = Type;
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
    if (OpenFails)
        return STATUS_OBJECT_NAME_NOT_FOUND;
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
    return CommissionFails ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}

static NTSTATUS NTAPI Decommission(VOID)
{
    HOST_CHECK_MSG(HeldResources == 0, "the library was told to stop with a loader lock held");
    HOST_CHECK_MSG(LibraryLoaded || OtherLibraryLoaded, "a library that is not loaded was called");
    HOST_CHECK_MSG(Registered == 0, "the library was told to stop with clients left");
    Decommissions++;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI RegisterClient(PWDF_BIND_INFO Info, PWDF_COMPONENT_GLOBALS *ComponentGlobals, PVOID *Context)
{
    HOST_CHECK_MSG(LibraryLoaded || OtherLibraryLoaded, "a library that is not loaded was given a client");
    Registered++;
    ClientPath = *Context && ((PCLIENT_INFO)*Context)->Size >= sizeof(CLIENT_INFO) ? ((PCLIENT_INFO)*Context)->RegistryPath : NULL;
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

static NTSTATUS NTAPI ClassStart(VOID)
{
    HOST_CHECK_MSG(HeldResources == 0, "the class library was called with a loader lock held");
    ClassStarts++;
    return ClassStartFails ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}

static VOID NTAPI ClassStop(VOID)
{
    ClassStops++;
}

static NTSTATUS NTAPI ClassBind(PWDF_CLASS_BIND_INFO Info, PWDF_COMPONENT_GLOBALS Globals)
{
    HOST_CHECK_MSG(Globals == First.Globals || Globals == Second.Globals, "the class library did not get the globals of the client");
    HOST_CHECK_MSG(HeldResources == 0, "the class library was given a client with a loader lock held");
    if (ClassBindFails)
        return STATUS_UNSUCCESSFUL;
    ClassClients++;
    return STATUS_SUCCESS;
}

static VOID NTAPI ClassUnbind(PWDF_CLASS_BIND_INFO Info, PWDF_COMPONENT_GLOBALS Globals)
{
    HOST_CHECK(Globals == First.Globals || Globals == Second.Globals);
    if (!ClassBindFails)
        ClassClients--;
}

static WDF_CLASS_LIBRARY_INFO ClassInfo = { sizeof(ClassInfo), { 1, 1, 0 }, ClassStart, ClassStop, ClassBind, ClassUnbind };

static NTSTATUS LoadClass(VOID)
{
    UNICODE_STRING Device = RTL_CONSTANT_STRING(L"\\Device\\TestCx");
    NTSTATUS Status;

    HOST_CHECK_MSG(HeldResources == 0, "a class library was loaded with a loader lock held");
    ClassLoads++;
    if (WhenClassLoads)
        return WhenClassLoads();
    if (ClassMissing)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (ClassLoaded)
        return STATUS_IMAGE_ALREADY_LOADED;
    Status = WdfRegisterClassLibrary(&ClassInfo, &CLASS->Path, &Device);
    ClassLoaded = NT_SUCCESS(Status);
    return Status;
}

/* A class driver that is not loaded for a client. It binds to its framework library before it registers */
static NTSTATUS LoadClassAlone(VOID)
{
    NTSTATUS Status = Bind(&ClassDriver);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the class driver is no client, status %#x", (unsigned)Status);
    Status = LoadClass();
    if (!NT_SUCCESS(Status))
        Unbind(&ClassDriver);
    return Status;
}

NTSTATUS NTAPI ZwLoadDriver(PUNICODE_STRING DriverServiceName)
{
    UNICODE_STRING Device = RTL_CONSTANT_STRING(L"\\Device\\KMDF0");
    NTSTATUS Status = STATUS_SUCCESS;

    if (RtlEqualUnicodeString(DriverServiceName, &CLASS->Path, TRUE))
        return LoadClass();
    HOST_CHECK_MSG(HeldResources == 0, "a driver was loaded with a loader lock held");
    if (RtlEqualUnicodeString(DriverServiceName, &OTHER_LIBRARY->Path, TRUE))
    {
        OtherLibraryLoaded = TRUE;
        return WdfRegisterLibrary(&LibraryInfo, DriverServiceName, &Device);
    }
    if (RtlEqualUnicodeString(DriverServiceName, &OTHER_CLASS->Path, TRUE))
    {
        OtherClassLoaded = TRUE;
        return WdfRegisterClassLibrary(&ClassInfo, DriverServiceName, NULL);
    }
    HOST_CHECK(RtlEqualUnicodeString(DriverServiceName, &LIBRARY->Path, TRUE));
    Loads++;
    if (LoadFails)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (LibraryLoaded)
        return STATUS_IMAGE_ALREADY_LOADED;
    LibraryLoaded = TRUE;
    AuxFails |= AuxFailsInLibrary;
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
    if (RtlEqualUnicodeString(DriverServiceName, &CLASS->Path, TRUE))
    {
        HOST_CHECK_MSG(ClassLoaded, "a class library that is not loaded was unloaded");
        ClassUnloads++;
        if (ClassUnloadFails)
            return STATUS_INVALID_DEVICE_REQUEST;
        ClassLoaded = FALSE;
        if (ClassDriver.Info.Module)
            Unbind(&ClassDriver);
        return STATUS_SUCCESS;
    }
    if (RtlEqualUnicodeString(DriverServiceName, &OTHER_CLASS->Path, TRUE))
    {
        HOST_CHECK_MSG(OtherClassLoaded, "a class library that is not loaded was unloaded");
        OtherClassLoaded = FALSE;
        return STATUS_SUCCESS;
    }
    if (RtlEqualUnicodeString(DriverServiceName, &OTHER_LIBRARY->Path, TRUE))
    {
        OtherLibraryLoaded = FALSE;
        return STATUS_SUCCESS;
    }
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
    memset(&Loader, 0, sizeof(Loader));
    InitializeListHead(&Loader.LibraryList);
    Phase = LoaderRunning;
    memset(&ClassDriver.Info, 0, sizeof(ClassDriver.Info));
    BlockCount = HeldResources = OpenKeys = FileReferences = 0;
    Loads = Unloads = Commissions = Decommissions = Registered = 0;
    LibraryLoaded = LoadFails = RegistersNothing = OpenFails = CommissionFails = AuxFails = AuxFailsInLibrary = FALSE;
    ClassLoaded = ClassMissing = ClassStartFails = ClassBindFails = ClassUnloadFails = OtherLibraryLoaded = OtherClassLoaded = FALSE;
    ClassStarts = ClassStops = ClassClients = ClassLoads = ClassUnloads = FailBlock = 0;
    CLASS->Start = 3;
    ClientPath = NULL;
}

static NTSTATUS Bind(PCLIENT Client)
{
    static WDFFUNC Functions[1];

    memset(&Client->Info, 0, sizeof(Client->Info));
    Client->Info.Size = sizeof(Client->Info);
    Client->Info.Component = L"KmdfLibrary";
    Client->Info.Version.Major = LibraryVersion;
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

    HOST_CHECK_MSG(IsListEmpty(&Loader.LibraryList), "%s: a module stayed on the list", What);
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
