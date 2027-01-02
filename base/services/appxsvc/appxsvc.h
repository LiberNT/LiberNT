/*
 * PROJECT:     LiberNT AppX Deployment Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared declarations of the service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define COBJMACROS
#define WIN32_NO_STATUS
#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winnls.h>
#include <objbase.h>
#include <strsafe.h>
#include <appxindex.h>
#include "stage.h"

#define APPX_MANIFEST_MAX_SIZE (16 * 1024 * 1024)
#define APPX_HASH_SIZE 32

#define APPX_APPLICATION_ID_SIZE 65
#define APPX_EXECUTABLE_SIZE 257
#define APPX_ENTRY_POINT_SIZE 257
#define APPX_MAX_APPLICATIONS 100
#define APPX_DISPLAY_NAME_SIZE 257
#define APPX_ASSOCIATION_NAME_SIZE 65
#define APPX_ASSOCIATION_GROUP_SIZE 101
#define APPX_PARAMETERS_SIZE 1025
#define APPX_MAX_ASSOCIATIONS 4096
#define APPX_ALIAS_SIZE 256
#define APPX_MAX_ALIASES 1000
#define APPX_FULL_TRUST_ENTRY_POINT L"Windows.FullTrustApplication"

typedef struct _APPX_APPLICATION
{
    WCHAR Id[APPX_APPLICATION_ID_SIZE];
    WCHAR Executable[APPX_EXECUTABLE_SIZE];
    WCHAR EntryPoint[APPX_ENTRY_POINT_SIZE];
    WCHAR DisplayName[APPX_DISPLAY_NAME_SIZE];
} APPX_APPLICATION, *PAPPX_APPLICATION;

typedef struct _APPX_ASSOCIATION
{
    struct _APPX_ASSOCIATION *Next;
    ULONG Application;
    BOOL IsProtocol;
    WCHAR Group[APPX_ASSOCIATION_GROUP_SIZE];
    WCHAR Name[APPX_ASSOCIATION_NAME_SIZE];
    WCHAR Parameters[APPX_PARAMETERS_SIZE];
} APPX_ASSOCIATION, *PAPPX_ASSOCIATION;

typedef struct _APPX_ALIAS
{
    struct _APPX_ALIAS *Next;
    ULONG Application;
    WCHAR Name[APPX_ALIAS_SIZE];
} APPX_ALIAS, *PAPPX_ALIAS;

typedef struct _APPX_MANIFEST
{
    WCHAR Name[51];
    WCHAR Publisher[8193];
    WCHAR Version[24];
    WCHAR Architecture[8];
    WCHAR ResourceId[31];
    WCHAR DisplayName[257];
    WCHAR PublisherDisplayName[257];
    WCHAR Description[2049];
    WCHAR Logo[257];
    /* The lowest MinVersion of the device families this system belongs to, 0 when there is none */
    ULONGLONG MinVersion;
    BOOL HasDesktopFamily;
    WCHAR Dependency[51];
    /* The name of a feature the package needs and the service does not have, empty when there is none */
    WCHAR Unsupported[64];
    ULONG ApplicationCount;
    PAPPX_APPLICATION Applications;
    ULONG AssociationCount;
    PAPPX_ASSOCIATION Associations;
    ULONG AliasCount;
    PAPPX_ALIAS Aliases;
} APPX_MANIFEST, *PAPPX_MANIFEST;

typedef struct _APPX_INDEX_ENTRY
{
    PCWSTR FullName;
    PCWSTR Path;
    const APPX_MANIFEST *Manifest;
    BYTE ManifestHash[APPX_HASH_SIZE];
    /* Both NULL for a package that is registered from the folder of a developer */
    const BYTE *BlockMapHash;
    PCWSTR StagedFolder;
} APPX_INDEX_ENTRY, *PAPPX_INDEX_ENTRY;

/* manifest.c */
HRESULT AppxParseManifest(_In_ IStream *Stream, _Out_ PAPPX_MANIFEST Manifest);
VOID AppxFreeManifest(_Inout_ PAPPX_MANIFEST Manifest);
PCWSTR AppxFindReserved(_In_ const APPX_MANIFEST *Manifest);
BOOL AppxParseVersion(_In_ PCWSTR Text, _Out_ PULONGLONG Version);

/* index.c */
LONG AppxIndexStage(_In_ const APPX_INDEX_ENTRY *Entry);
LONG AppxIndexRegister(_In_ PCWSTR Sid, _In_ PCWSTR FullName, _In_ ULONGLONG InstallTime);
LONG AppxIndexUnregister(_In_ PCWSTR Sid, _In_ PCWSTR FullName);
LONG AppxIndexUpdate(_In_ PCWSTR Sid, _In_ const APPX_INDEX_ENTRY *Entry, _In_opt_ PCWSTR OldFullName, _In_ ULONGLONG InstallTime);
LONG AppxIndexCreate(VOID);
LONG AppxIndexRecover(VOID);
BOOL AppxIndexSameManifest(_In_ PCWSTR FullName, _In_reads_(APPX_HASH_SIZE) const BYTE *Hash);

/* deploy.c */
/* Held shared by a launch, so that the package cannot change before its process exists */
extern SRWLOCK AppxDeploymentLock;
HRESULT AppxDeployRegister(_In_ HANDLE Token, _In_ PCWSTR ManifestPath, _In_ DWORD Options, _Out_ HRESULT *Detail, _Outptr_result_maybenull_ PWSTR *Text);
HRESULT AppxDeployAdd(_In_ HANDLE Token, _In_ PCWSTR PackagePath, _In_ DWORD Options, _Out_ HRESULT *Detail, _Outptr_result_maybenull_ PWSTR *Text);
HRESULT AppxDeployRemove(_In_ HANDLE Token, _In_ PCWSTR FullName, _In_ DWORD Options, _Out_ HRESULT *Detail, _Outptr_result_maybenull_ PWSTR *Text);

HRESULT LastErrorResult(VOID);
LONG AppxReadCallerSid(_In_ HANDLE Token, _Out_writes_(APPX_INDEX_NAME_SIZE) PWSTR Sid);

/* extensions.c */
LONG AppxExtensionsRegister(_In_ HANDLE Token, _In_ PCWSTR FullName, _In_ PCWSTR Folder, _In_ const APPX_MANIFEST *Manifest);
LONG AppxExtensionsRemove(_In_ HANDLE Token, _In_ PCWSTR FullName);

/* aliases.c */
LONG AppxAliasesRegister(_In_ HANDLE Token, _In_ PCWSTR Sid, _In_ PCWSTR FullName, _In_ PCWSTR Folder,
                         _In_ const APPX_MANIFEST *Manifest);
LONG AppxAliasesRemove(_In_ HANDLE Token, _In_ PCWSTR Sid, _In_ PCWSTR FullName);

/* launch.c */
HRESULT AppxLaunch(_In_ HANDLE CallerToken, _In_ PCWSTR ApplicationUserModelId, _In_opt_ PCWSTR Arguments,
                   _In_ PCWSTR CallerDirectory, _Out_ DWORD *ProcessId);
HRESULT AppxOpenApplicationToken(_In_ HANDLE CallerToken, _In_ PCWSTR Family, _In_ PCWSTR ApplicationUserModelId,
                                 _In_ PCWSTR Program, _Out_ PHANDLE Token);

/* rpcserver.c */
DWORD AppxStartRpcServer(VOID);
VOID AppxStopRpcServer(VOID);
