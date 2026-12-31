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

#define WDFLDR_TAG 'LfdW'

#define DIAGFLAG_ENABLED                0x00000001
#define DIAGFLAG_VERBOSE_LOGGING        0x00000002
#define DIAGFLAG_TRACE_FUNCTION_ENTRY   0x00000004
#define DIAGFLAG_TRACE_FUNCTION_EXIT    0x00000008

typedef struct _WDFLDR_DIAGS
{
    ULONG DiagFlags;
} WDFLDR_DIAGS, *PWDFLDR_DIAGS;

#define WDFLDR_MESSAGE(...) DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, __VA_ARGS__)

#define WDFLDR_PRINT(Flag, Kind, Message) \
    do \
    { \
        if (WdfLdrDiags.DiagFlags & (Flag)) \
        { \
            DbgPrint("WdfLdr: " Kind "%s - ", __FUNCTION__); \
            WDFLDR_MESSAGE Message; \
        } \
    } while (0)

#define WDFLDR_TRACE(Flag, Kind) \
    do \
    { \
        if (WdfLdrDiags.DiagFlags & (Flag)) \
            DbgPrint("WdfLdr: " Kind ": %s\n", __FUNCTION__); \
    } while (0)

#define __DBGPRINT(Message)     WDFLDR_PRINT(DIAGFLAG_ENABLED, "", Message)
#define DPRINT(Message)         WDFLDR_PRINT(DIAGFLAG_ENABLED, "", Message)
#define DPRINT_ERROR(Message)   WDFLDR_PRINT(DIAGFLAG_ENABLED, "ERROR: ", Message)
#define DPRINT_VERBOSE(Message) WDFLDR_PRINT(DIAGFLAG_VERBOSE_LOGGING, "", Message)
#define DPRINT_TRACE_ENTRY()    WDFLDR_TRACE(DIAGFLAG_TRACE_FUNCTION_ENTRY, "ENTER")
#define DPRINT_TRACE_EXIT()     WDFLDR_TRACE(DIAGFLAG_TRACE_FUNCTION_EXIT, "EXIT")

typedef struct _LIBRARY_MODULE
{
    LIST_ENTRY LibraryListEntry;
    LONG LibraryRefCount;
    LONG ClientRefCount;
    UNICODE_STRING ServicePath;
    UNICODE_STRING ImageName;
    PVOID ImageAddress;
    ULONG ImageSize;
    BOOLEAN IsBootDriver;
    BOOLEAN ImplicitlyLoaded;
    PFILE_OBJECT LibraryFileObject;
    PDRIVER_OBJECT LibraryDriverObject;
    PWDF_LIBRARY_INFO LibraryInfo;
    WDF_VERSION Version;
    ERESOURCE ClientsListLock;
    LIST_ENTRY ClientsListHead;
    KEVENT LoaderEvent;
    PKTHREAD LoaderThread;
    LIST_ENTRY ClassListHead;
} LIBRARY_MODULE;

typedef struct _CLIENT_MODULE
{
    LIST_ENTRY LibListEntry;
    PWDF_BIND_INFO Info;
    PVOID Globals;
    PVOID Context;
    UNICODE_STRING ImageName;
    PVOID ImageAddr;
    ULONG ImageSize;
    LIST_ENTRY ClassListHead;
} CLIENT_MODULE, *PCLIENT_MODULE;

typedef struct _CLASS_MODULE
{
    LIST_ENTRY LibraryLinkage;
    PLIBRARY_MODULE Library;
    LONG ClassRefCount;
    LONG ClientRefCount;
    UNICODE_STRING Service;
    UNICODE_STRING ImageName;
    PVOID ImageAddress;
    ULONG ImageSize;
    BOOLEAN IsBootDriver;
    BOOLEAN ImplicitlyLoaded;
    PFILE_OBJECT ClassFileObject;
    PDRIVER_OBJECT ClassDriverObject;
    PWDF_CLASS_LIBRARY_INFO ClassLibraryInfo;
    WDF_CLASS_VERSION Version;
    ERESOURCE ClientsListLock;
    LIST_ENTRY ClientsListHead;
    KEVENT LoaderEvent;
} CLASS_MODULE, *PCLASS_MODULE;

typedef struct _CLASS_CLIENT_MODULE
{
    LIST_ENTRY ClientLinkage;
    LIST_ENTRY ClassLinkage;
    PCLIENT_MODULE Client;
    PCLASS_MODULE Class;
    PWDF_CLASS_BIND_INFO ClientClassBindInfo;
} CLASS_CLIENT_MODULE, *PCLASS_CLIENT_MODULE;

typedef struct _WDF_LDR_GLOBALS
{
    ERESOURCE LoadedModulesListLock;
    LIST_ENTRY LoadedModulesList;
    OSVERSIONINFOEXW OsVersion;
} WDF_LDR_GLOBALS, *PWDF_LDR_GLOBALS;

extern WDF_LDR_GLOBALS WdfLdrGlobals;
extern WDFLDR_DIAGS WdfLdrDiags;

typedef struct _WDF_LOADER_INTERFACE_DIAGNOSTIC
{
    WDF_INTERFACE_HEADER Header;
    PWDF_LDR_DIAGNOSTICS_VALUE_BY_NAME_AS_ULONG DiagnosticsValueByNameAsULONG;
} WDF_LOADER_INTERFACE_DIAGNOSTIC, *PWDF_LOADER_INTERFACE_DIAGNOSTIC;

typedef struct _WDF_LOADER_INTERFACE_CLASS_BIND
{
    WDF_INTERFACE_HEADER Header;
    PFN_WDF_VERSION_BIND_CLASS ClassBind;
    PFN_WDF_VERSION_UNBIND_CLASS ClassUnbind;
} WDF_LOADER_INTERFACE_CLASS_BIND, *PWDF_LOADER_INTERFACE_CLASS_BIND;

VOID
FxLdrAcquireLoadedModuleLock(VOID);

VOID
FxLdrReleaseLoadedModuleLock(VOID);

VOID
GetNameFromPath(
    _In_ PCUNICODE_STRING Path,
    _Out_ PUNICODE_STRING Name);

NTSTATUS
GetImageName(
    _In_ PCUNICODE_STRING ServicePath,
    _Out_ PUNICODE_STRING ImageName);

NTSTATUS
GetImageInfo(
    _In_ PCUNICODE_STRING ImageName,
    _Out_ PVOID* ImageBase,
    _Out_ PULONG ImageSize);

NTSTATUS
FxLdrQueryUlong(
    _In_ HANDLE KeyHandle,
    _In_ PUNICODE_STRING ValueName,
    _Out_ PULONG Value);

NTSTATUS
FxLdrQueryData(
    _In_ HANDLE KeyHandle,
    _In_ PUNICODE_STRING ValueName,
    _In_ ULONG Tag,
    _Out_ PKEY_VALUE_PARTIAL_INFORMATION* KeyValPartialInfo);

NTSTATUS
BuildServicePath(
    _In_ PKEY_VALUE_PARTIAL_INFORMATION KeyValueInformation,
    _In_ PUNICODE_STRING ServicePath);

NTSTATUS
GetVersionServicePath(
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PUNICODE_STRING ServicePath);

NTSTATUS
GetClassServicePath(
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PUNICODE_STRING ServicePath);

BOOLEAN
ServiceCheckBootStart(
    _In_ PUNICODE_STRING Service);

NTSTATUS
LibraryCreate(
    _In_opt_ PWDF_LIBRARY_INFO LibraryInfo,
    _In_ PCUNICODE_STRING ServicePath,
    _Out_ PLIBRARY_MODULE* OutLibraryModule);

VOID
LibraryFree(
    _In_ PLIBRARY_MODULE LibModule);

NTSTATUS
LibraryOpen(
    _Inout_ PLIBRARY_MODULE LibModule,
    _In_ PCUNICODE_STRING ObjectName);

VOID
LibraryClose(
    _Inout_ PLIBRARY_MODULE LibModule);

VOID
LibraryReference(
    _In_ PLIBRARY_MODULE LibModule);

VOID
LibraryDereference(
    _In_ PLIBRARY_MODULE LibModule);

NTSTATUS
LibraryFindOrLoad(
    _In_ PCUNICODE_STRING ServicePath,
    _Out_ PLIBRARY_MODULE* LibModule);

VOID
LibraryUnload(
    _In_ PLIBRARY_MODULE LibModule);

PLIBRARY_MODULE
FindLibraryByServicePathLocked(
    _In_ PCUNICODE_STRING ServicePath);

NTSTATUS
NTAPI
FindModuleByClientService(
    _In_ PUNICODE_STRING RegistryPath,
    _Out_ PLIBRARY_MODULE* Library);

BOOLEAN
LibraryAcquireClientLock(
    _In_ PLIBRARY_MODULE LibModule);

VOID
LibraryReleaseClientLock(
    _In_ PLIBRARY_MODULE LibModule);

NTSTATUS
LibraryLinkInClient(
    _In_ PLIBRARY_MODULE LibModule,
    _In_ PUNICODE_STRING ServicePath,
    _In_ PWDF_BIND_INFO BindInfo,
    _In_ PVOID Context,
    _Out_ PCLIENT_MODULE* OutClientModule);

BOOLEAN
LibraryUnlinkClient(
    _In_ PLIBRARY_MODULE LibModule,
    _In_ PWDF_BIND_INFO BindInfo);

NTSTATUS
ClassCreate(
    _In_opt_ PWDF_CLASS_LIBRARY_INFO ClassLibInfo,
    _In_ PLIBRARY_MODULE LibModule,
    _In_ PUNICODE_STRING ServicePath,
    _Out_ PCLASS_MODULE* ClassModule);

VOID
ClassSetLibraryInfo(
    _Inout_ PCLASS_MODULE ClassModule,
    _In_ PWDF_CLASS_LIBRARY_INFO ClassLibInfo);

NTSTATUS
ClassOpen(
    _Inout_ PCLASS_MODULE ClassModule,
    _In_opt_ PUNICODE_STRING ObjectName);

VOID
ClassClose(
    _Inout_ PCLASS_MODULE ClassModule);

VOID
ClassReference(
    _In_ PCLASS_MODULE ClassModule);

VOID
ClassDereference(
    _In_ PCLASS_MODULE ClassModule);

VOID
ClassReleaseLoaderLock(
    _In_ PCLASS_MODULE ClassModule);

PCLASS_MODULE
FindClassByServicePathLocked(
    _In_ PUNICODE_STRING ServicePath);

VOID
LibraryUnloadClasses(
    _In_ PLIBRARY_MODULE LibModule);

PCLASS_CLIENT_MODULE
ClassClientCreate(VOID);

NTSTATUS
ClassLinkInClient(
    _In_ PCLASS_MODULE ClassModule,
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
    _In_ PWDF_BIND_INFO BindInfo,
    _Inout_ PCLASS_CLIENT_MODULE ClassClientModule);

VOID
ClassUnlinkClient(
    _In_ PCLASS_MODULE ClassModule,
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo);

NTSTATUS
ReferenceClassVersion(
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PCLASS_MODULE* ClassModule);

VOID
DereferenceClassVersion(
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
    _In_ PWDF_COMPONENT_GLOBALS Globals);
