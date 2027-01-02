/*
 * PROJECT:     LiberNT AppX Deployment Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Package files, from the signed package to the folder of installed packages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* No type of appxsvc.h here: the package reader has its own for manifests */

typedef struct _APPX_SOURCE *PAPPX_SOURCE;

/* What the signature vouches for */
typedef struct _APPX_SOURCE_INFO
{
    /* The subject of the certificate, written the way a manifest names its publisher */
    PCWSTR Signer;
    /* The manifest of the package to install; for a bundle, of the one that suits this system */
    const BYTE *Manifest;
    DWORD ManifestSize;
    /* Names the files of the package and the hash of their contents, but not the signature and the code integrity catalog */
    BYTE BlockMapHash[APPX_BLOCK_MAP_HASH_SIZE];
} APPX_SOURCE_INFO, *PAPPX_SOURCE_INFO;

/* Opens the file as the caller and refuses it unless its signature is good and trusted by the system */
HRESULT AppxSourceOpen(_In_ HANDLE Token, _In_ PCWSTR Path, _Outptr_ PAPPX_SOURCE *Source, _Out_ HRESULT *Detail);
VOID AppxSourceGetInfo(_In_ PAPPX_SOURCE Source, _Out_ PAPPX_SOURCE_INFO Info);
VOID AppxSourceClose(_In_opt_ PAPPX_SOURCE Source);

/* Writes the files to a new folder below the one for deleted packages. AppxStageDiscard frees the name. */
HRESULT AppxStageExtract(_In_ PAPPX_SOURCE Source, _In_ PCWSTR FullName, _Outptr_ PWSTR *Folder);
VOID AppxStageDiscard(_In_opt_ PWSTR Folder);
/* Gives the folder its final name */
LONG AppxStageCommit(_In_ PCWSTR Folder, _In_ PCWSTR FullName);
/* Takes the folder away at once and deletes its files later, since there can be many */
LONG AppxStageRemove(_In_ PCWSTR FullName);
BOOL AppxStageExists(_In_ PCWSTR FullName);
/* Deletes later all that is below the folder for deleted packages, so no extraction may run yet */
VOID AppxStageSweep(VOID);
HRESULT AppxStageGetPath(_In_opt_ PCWSTR FullName, _Out_writes_(Size) PWSTR Path, _In_ SIZE_T Size);
/* Waits for a file whose user leaves the break of an oplock unanswered */
HRESULT AppxDeleteTree(_In_ PCWSTR Path);
LONG AppxDeleteOpenFile(_In_ HANDLE File);

/* deploy.c */
BOOL AppxIsArchitectureSupported(_In_ PCWSTR Architecture);
