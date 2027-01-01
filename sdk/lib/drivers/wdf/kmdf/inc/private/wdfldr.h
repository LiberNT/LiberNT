/*
 * PROJECT:     ReactOS WdfLdr driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WdfLdr driver - what drivers and libraries share with the loader
 * COPYRIGHT:   Copyright 2021 Max Korostil (mrmks04@yandex.ru)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntddk.h>

/* fxldr.h has the calls between a driver and its framework library. The names here are those of wdf111.h and later */

typedef ULONG WDF_MAJOR_VERSION, WDF_MINOR_VERSION, WDF_BUILD_NUMBER;

typedef PVOID WDF_COMPONENT_GLOBALS, *PWDF_COMPONENT_GLOBALS;
typedef struct _WDF_CLASS_BIND_INFO *PWDF_CLASS_BIND_INFO;
typedef struct _WDF_LIBRARY_INFO WDF_LIBRARY_INFO, *PWDF_LIBRARY_INFO;
typedef struct _WDF_BIND_INFO WDF_BIND_INFO, *PWDF_BIND_INFO;

/* The caller names the interface it wants and has the room for it behind the header */
typedef struct _WDF_INTERFACE_HEADER WDF_INTERFACE_HEADER, *PWDF_INTERFACE_HEADER;
struct _WDF_INTERFACE_HEADER
{
    LPCGUID InterfaceType;
    ULONG InterfaceSize;
};

typedef NTSTATUS NTAPI WDF_LDR_DIAGNOSTICS_VALUE(_In_ PUNICODE_STRING ValueName, _Out_ PULONG Value);
typedef WDF_LDR_DIAGNOSTICS_VALUE *PWDF_LDR_DIAGNOSTICS_VALUE_BY_NAME_AS_ULONG;

typedef struct _WDF_CLASS_VERSION
{
    WDF_MAJOR_VERSION Major;
    WDF_MINOR_VERSION Minor;
    WDF_BUILD_NUMBER Build;
} WDF_CLASS_VERSION, *PWDF_CLASS_VERSION;

/* What a class library offers to the loader */
typedef NTSTATUS NTAPI WDF_CLASS_LIBRARY_START(VOID);
typedef VOID NTAPI WDF_CLASS_LIBRARY_STOP(VOID);
typedef NTSTATUS NTAPI WDF_CLASS_LIBRARY_ADD_CLIENT(_In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
                                                    _In_ PWDF_COMPONENT_GLOBALS Globals);
typedef VOID NTAPI WDF_CLASS_LIBRARY_REMOVE_CLIENT(_In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
                                                   _In_ PWDF_COMPONENT_GLOBALS Globals);

typedef struct _WDF_CLASS_LIBRARY_INFO
{
    ULONG Size;
    WDF_CLASS_VERSION Version;
    WDF_CLASS_LIBRARY_START *ClassLibraryInitialize;
    WDF_CLASS_LIBRARY_STOP *ClassLibraryDeinitialize;
    WDF_CLASS_LIBRARY_ADD_CLIENT *ClassLibraryBindClient;
    WDF_CLASS_LIBRARY_REMOVE_CLIENT *ClassLibraryUnbindClient;
} WDF_CLASS_LIBRARY_INFO, *PWDF_CLASS_LIBRARY_INFO;

/* A driver can put functions of its own around the bind and the unbind. They get the function of the loader to call */
typedef NTSTATUS NTAPI WDF_BIND_CLASS(_In_ PWDF_BIND_INFO BindInfo, _In_ PWDF_COMPONENT_GLOBALS Globals,
                                      _In_ PWDF_CLASS_BIND_INFO ClassBindInfo);
typedef VOID NTAPI WDF_UNBIND_CLASS(_In_ PWDF_BIND_INFO BindInfo, _In_ PWDF_COMPONENT_GLOBALS Globals,
                                    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo);
typedef NTSTATUS NTAPI WDF_CLIENT_BIND_CLASS(_In_ WDF_BIND_CLASS *BindFunction, _In_ PWDF_BIND_INFO BindInfo,
                                             _In_ PWDF_COMPONENT_GLOBALS Globals,
                                             _In_ PWDF_CLASS_BIND_INFO ClassBindInfo);
typedef VOID NTAPI WDF_CLIENT_UNBIND_CLASS(_In_ WDF_UNBIND_CLASS *UnbindFunction, _In_ PWDF_BIND_INFO BindInfo,
                                           _In_ PWDF_COMPONENT_GLOBALS Globals,
                                           _In_ PWDF_CLASS_BIND_INFO ClassBindInfo);

/* The class library that a driver wants. The class library fills in the function table */
typedef VOID (NTAPI *WDF_CLASS_FUNCTION)(VOID);

typedef struct _WDF_CLASS_BIND_INFO
{
    ULONG Size;
    PWSTR ClassName;
    struct _WDF_CLASS_VERSION Version;
    WDF_CLASS_FUNCTION *FunctionTable;
    ULONG FunctionTableCount;
    PVOID ClassBindInfo;
    WDF_CLIENT_BIND_CLASS *ClientBindClass;
    WDF_CLIENT_UNBIND_CLASS *ClientUnbindClass;
    PVOID ClassModule;
} WDF_CLASS_BIND_INFO;

#if !defined(WDF_STUB_VERSION) || (WDF_STUB_VERSION >= 25)

typedef struct _WDF_CLASS_BIND_INFO2
{
    WDF_CLASS_BIND_INFO V1;
    PULONG MinimumVersionRequired;
    PBOOLEAN ClientVersionHigherThanFramework;
    PULONG FuncCountPtr;
    PULONG StructCountPtr;
    size_t *StructTable;
} WDF_CLASS_BIND_INFO2, *PWDF_CLASS_BIND_INFO2;

#endif

EXTERN_C NTSTATUS NTAPI WdfLdrQueryInterface(_Inout_ PWDF_INTERFACE_HEADER LoaderInterface);
EXTERN_C NTSTATUS NTAPI WdfRegisterClassLibrary(_In_ PWDF_CLASS_LIBRARY_INFO ClassLibraryInfo,
                                                _In_ PUNICODE_STRING ServicePath,
                                                _In_opt_ PUNICODE_STRING DeviceName);
EXTERN_C WDF_LDR_DIAGNOSTICS_VALUE WdfLdrDiagnosticsValueByNameAsULONG;
EXTERN_C WDF_BIND_CLASS WdfVersionBindClass;
EXTERN_C WDF_UNBIND_CLASS WdfVersionUnbindClass;
