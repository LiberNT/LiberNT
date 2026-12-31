/*
 * PROJECT:     ReactOS WdfLdr driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WdfLdr driver - library functions
 * COPYRIGHT:   Copyright 2019 Max Korostil <mrmks04@yandex.ru>
 *              Copyright 2021 Victor Perevertkin <victor.perevertkin@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <fxldr.h>
#include <aux_klib.h>
#include <ntintsafe.h>
#include <ntstrsafe.h>

#define LOADER_TAG 'LfdW'

/* Each kind of message has a value in the Diagnostics key that switches it on */
#define LOADER_ERRORS   0x1 /* DbgPrintOn */
#define LOADER_DETAILS  0x2 /* VerboseLogging */
#define LOADER_CALLS    0x4 /* TraceEntry */

extern ULONG LoaderMessages;

#define LoaderPrint(Kind, ...) \
    ((LoaderMessages & (Kind)) ? \
     (VOID)DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "WdfLdr: " __VA_ARGS__) : (VOID)0)

#define LoaderError(...)    LoaderPrint(LOADER_ERRORS, __VA_ARGS__)
#define LoaderDetail(...)   LoaderPrint(LOADER_DETAILS, __VA_ARGS__)
#define LoaderCall()        LoaderPrint(LOADER_CALLS, "%s\n", __FUNCTION__)

#define FOR_EACH_ENTRY(Item, List, Type, Field) \
    for (Item = CONTAINING_RECORD((List)->Flink, Type, Field); \
         &Item->Field != (List); \
         Item = CONTAINING_RECORD(Item->Field.Flink, Type, Field))

/* The driver of a library. It is the first member of the library, and the two are one allocation */
typedef struct _LOADER_DRIVER
{
    LIST_ENTRY ListEntry;
    LONG References;
    LONG Clients;
    UNICODE_STRING Service;
    UNICODE_STRING Image;
    PVOID ImageBase;
    ULONG ImageSize;
    BOOLEAN IsBootStart;
    PFILE_OBJECT Device;
    ERESOURCE ClientLock;
    LIST_ENTRY ClientList;
} LOADER_DRIVER, *PLOADER_DRIVER;

/* A framework library. The name of the structure comes from fxldr.h */
typedef struct _LIBRARY_MODULE
{
    LOADER_DRIVER Driver;
    PWDF_LIBRARY_INFO Interface;
    WDF_VERSION Version; /* That of the driver file, the interface has its own */
    LIST_ENTRY ClassList;
} LIBRARY_MODULE;

/* A driver that is bound to a framework library */
typedef struct _LIBRARY_CLIENT
{
    LIST_ENTRY ListEntry;
    PWDF_BIND_INFO BindInfo;
    UNICODE_STRING Image;
    PVOID ImageBase;
    ULONG ImageSize;
    LIST_ENTRY UseList;
} LIBRARY_CLIENT, *PLIBRARY_CLIENT;

/* A class library extends one framework library */
typedef struct _CLASS_LIBRARY
{
    LOADER_DRIVER Driver;
    PLIBRARY_MODULE Library;
    PWDF_CLASS_LIBRARY_INFO Interface;
    WDF_CLASS_VERSION Version;
    KEVENT LoadLock;
} CLASS_LIBRARY, *PCLASS_LIBRARY;

/* A client of a framework library that is bound to a class library too */
typedef struct _CLASS_USE
{
    LIST_ENTRY InClass;
    LIST_ENTRY InClient;
    PWDF_CLASS_BIND_INFO BindInfo;
} CLASS_USE, *PCLASS_USE;

/* The lock covers the lists of libraries and of their class libraries, and the references of both */
typedef struct _LOADER_STATE
{
    ERESOURCE Lock;
    LIST_ENTRY LibraryList;
} LOADER_STATE;

extern LOADER_STATE Loader;

typedef struct _WDF_LOADER_INTERFACE_DIAGNOSTIC
{
    WDF_INTERFACE_HEADER Common;
    PWDF_LDR_DIAGNOSTICS_VALUE_BY_NAME_AS_ULONG ReadNumber;
} WDF_LOADER_INTERFACE_DIAGNOSTIC;

typedef struct _WDF_LOADER_INTERFACE_CLASS_BIND
{
    WDF_INTERFACE_HEADER Common;
    WDF_BIND_CLASS *Bind;
    WDF_UNBIND_CLASS *Unbind;
} WDF_LOADER_INTERFACE_CLASS_BIND;

/* A thread that is suspended with one of the locks would stop every bind and unbind */
FORCEINLINE
VOID
LoaderLock(
    _Inout_ PERESOURCE Resource)
{
    ExEnterCriticalRegionAndAcquireResourceExclusive(Resource);
}

FORCEINLINE
VOID
LoaderUnlock(
    _Inout_ PERESOURCE Resource)
{
    ASSERT(ExIsResourceAcquiredExclusiveLite(Resource));
    ExReleaseResourceAndLeaveCriticalRegion(Resource);
}

/* registry.c */

NTSTATUS
RegistryOpenKey(
    _In_opt_ HANDLE RootKey,
    _In_ PCUNICODE_STRING Name,
    _In_ ACCESS_MASK Access,
    _Out_ PHANDLE Key);

NTSTATUS
RegistryReadNumber(
    _In_ HANDLE Key,
    _In_ PUNICODE_STRING Name,
    _Out_ PULONG Number);

/* The caller frees the value */
NTSTATUS
RegistryReadValue(
    _In_ HANDLE Key,
    _In_ PUNICODE_STRING Name,
    _Outptr_ PKEY_VALUE_PARTIAL_INFORMATION *Value);

/* The string is the text inside the value, without a terminator */
NTSTATUS
RegistryGetText(
    _In_ PKEY_VALUE_PARTIAL_INFORMATION Value,
    _Out_ PUNICODE_STRING Text);

NTSTATUS
ServiceFromValue(
    _In_ PKEY_VALUE_PARTIAL_INFORMATION Value,
    _Out_ PUNICODE_STRING Service);

NTSTATUS
ServiceOfLibrary(
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PUNICODE_STRING Service);

NTSTATUS
ServiceOfClass(
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PUNICODE_STRING Service);

BOOLEAN
ServiceIsBootStart(
    _In_ PCUNICODE_STRING Service);

/* common.c */

NTSTATUS
ServiceReadImageName(
    _In_ PCUNICODE_STRING Service,
    _Out_ PUNICODE_STRING Image);

NTSTATUS
ImageFind(
    _In_ PCUNICODE_STRING Image,
    _Inout_ PVOID *Base,
    _Inout_ PULONG Size);

NTSTATUS
DriverCreate(
    _In_ SIZE_T Size,
    _In_ PCUNICODE_STRING Service,
    _Outptr_ PVOID *Module);

/* FALSE if another thread was faster */
BOOLEAN
DriverLeaveList(
    _Inout_ PLOADER_DRIVER Driver);

VOID
DriverReference(
    _Inout_ PLOADER_DRIVER Driver);

VOID
DriverRelease(
    _In_ PLOADER_DRIVER Driver);

PVOID
DriverFind(
    _In_ PLIST_ENTRY List,
    _In_ PCUNICODE_STRING Service);

NTSTATUS
DriverOpenDevice(
    _Inout_ PLOADER_DRIVER Driver,
    _In_opt_ PCUNICODE_STRING DeviceName);

VOID
DriverCloseDevice(
    _Inout_ PLOADER_DRIVER Driver);

VOID
DriverUnload(
    _Inout_ PLOADER_DRIVER Driver);

/* library.c */

NTSTATUS
LibraryRegister(
    _In_ PCUNICODE_STRING Service,
    _In_ PWDF_LIBRARY_INFO Interface,
    _In_opt_ PCUNICODE_STRING DeviceName);

/* Finds the library or loads it, and counts a client */
NTSTATUS
LibraryGet(
    _In_ PCUNICODE_STRING Service,
    _Outptr_ PLIBRARY_MODULE *Library);

NTSTATUS
LibraryAddClient(
    _Inout_ PLIBRARY_MODULE Library,
    _In_ PCUNICODE_STRING ClientService,
    _In_ PWDF_BIND_INFO BindInfo);

/* FALSE if there is no such client */
BOOLEAN
LibraryRemoveClient(
    _Inout_ PLIBRARY_MODULE Library,
    _In_ PWDF_BIND_INFO BindInfo);

/* Called with the client lock of the library */
PLIBRARY_CLIENT
LibraryFindClient(
    _In_ PLIBRARY_MODULE Library,
    _In_ PWDF_BIND_INFO BindInfo);

/* The library whose client the driver is. Called with the lock of the loader */
NTSTATUS
LibraryOfClient(
    _In_ PCUNICODE_STRING ClientService,
    _Outptr_ PLIBRARY_MODULE *Library);

VOID
LibraryUnload(
    _Inout_ PLIBRARY_MODULE Library);

/* class.c */

NTSTATUS
ClassRegister(
    _In_ PCUNICODE_STRING Service,
    _In_ PWDF_CLASS_LIBRARY_INFO Interface,
    _In_opt_ PCUNICODE_STRING DeviceName);

NTSTATUS
ClassAddClient(
    _In_ PWDF_BIND_INFO BindInfo,
    _In_ PWDF_COMPONENT_GLOBALS Globals,
    _Inout_ PWDF_CLASS_BIND_INFO ClassBindInfo);

VOID
ClassRemoveClient(
    _In_ PWDF_COMPONENT_GLOBALS Globals,
    _Inout_ PWDF_CLASS_BIND_INFO ClassBindInfo);

VOID
ClassUnloadAll(
    _Inout_ PLIBRARY_MODULE Library);
