/*
 * PROJECT:     LiberNT package queue
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Download queue feeding an install queue, shared by the setup wizards
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <windows.h>
#include <commctrl.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum _PKGQ_STATE
{
    PkgqQueued,
    PkgqDownloading,
    PkgqDownloaded,
    PkgqInstalling,
    PkgqInstalled,
    PkgqFailed,
    PkgqCancelled,
    PkgqStateCount
} PKGQ_STATE;

/* The item installs only once every download of the queue has ended, as a network driver must. */
#define PKGQ_ITEM_INSTALL_LAST 0x00000001

#define PKGQ_DOWNLOAD_SLOTS 2

#define PKGQ_NO_REQUIREMENT ((ULONG)-1)

/* Scheduler state. Downloads start in list order, PKGQ_DOWNLOAD_SLOTS at a time; installs run one at a time,
 * downloaded items in the order their downloads ended, items marked PKGQ_ITEM_INSTALL_LAST last.
 * An item that requires another installs only once that one is installed, failed or cancelled. */
typedef struct _PKGQ_CORE
{
    ULONG Count;
    ULONG NextDownload;
    ULONG Downloading;
    ULONG ReadyCount;
    BOOLEAN Installing;
    BOOLEAN Cancelled;
    const ULONG *Flags;
    PKGQ_STATE *States;
    PULONG Ready;
    PULONG Requires;
} PKGQ_CORE, *PPKGQ_CORE;

VOID
PkgqCoreInit(
    _Out_ PPKGQ_CORE Core,
    _In_ ULONG Count,
    _In_reads_opt_(Count) const ULONG *Flags,
    _Out_writes_(Count) PKGQ_STATE *States,
    _Out_writes_(Count) PULONG ReadyStorage,
    _Out_writes_opt_(Count) PULONG RequiresStorage);

BOOLEAN
PkgqCoreRequire(
    _Inout_ PPKGQ_CORE Core,
    _In_ ULONG Index,
    _In_ ULONG Required);

BOOLEAN
PkgqCoreNextDownload(
    _Inout_ PPKGQ_CORE Core,
    _Out_ PULONG Index);

VOID
PkgqCoreDownloadDone(
    _Inout_ PPKGQ_CORE Core,
    _In_ ULONG Index,
    _In_ BOOLEAN Succeeded);

BOOLEAN
PkgqCoreNextInstall(
    _Inout_ PPKGQ_CORE Core,
    _Out_ PULONG Index);

VOID
PkgqCoreInstallDone(
    _Inout_ PPKGQ_CORE Core,
    _In_ ULONG Index,
    _In_ BOOLEAN Succeeded);

VOID
PkgqCoreCancel(
    _Inout_ PPKGQ_CORE Core);

BOOLEAN
PkgqCoreDownloadsEnded(
    _In_ const PKGQ_CORE *Core);

BOOLEAN
PkgqCoreFinished(
    _In_ const PKGQ_CORE *Core);

typedef struct _PKGQ_QUEUE PKGQ_QUEUE, *PPKGQ_QUEUE;

typedef struct _PKGQ_CALLBACKS
{
    PVOID Context;
    /* Both return 0 on success. Download runs on one of the download threads, possibly beside another Download,
     * Install on the thread that runs the queue. */
    DWORD (CALLBACK *Download)(_In_ PVOID Context, _In_ PPKGQ_QUEUE Queue, _In_ ULONG Index);
    DWORD (CALLBACK *Install)(_In_ PVOID Context, _In_ PPKGQ_QUEUE Queue, _In_ ULONG Index);
    /* Called from either thread on every state or progress change; Percent is (ULONG)-1 when unknown. */
    VOID (CALLBACK *Changed)(_In_ PVOID Context, _In_ ULONG Index, _In_ PKGQ_STATE State, _In_ ULONG Percent,
                             _In_ DWORD Result);
} PKGQ_CALLBACKS, *PPKGQ_CALLBACKS;

PPKGQ_QUEUE
PkgqCreate(
    _In_ ULONG Count,
    _In_reads_opt_(Count) const ULONG *Flags,
    _In_ const PKGQ_CALLBACKS *Callbacks);

/* Before PkgqRun; the Install callback of Index decides what the outcome of Required means for it. */
BOOLEAN
PkgqRequire(
    _Inout_ PPKGQ_QUEUE Queue,
    _In_ ULONG Index,
    _In_ ULONG Required);

/* Runs the queue to its end on the calling thread, with PKGQ_DOWNLOAD_SLOTS download threads beside it. */
DWORD
PkgqRun(
    _Inout_ PPKGQ_QUEUE Queue);

/* Called by a Download callback; reports progress of the item it downloads. */
VOID
PkgqReportProgress(
    _In_ PPKGQ_QUEUE Queue,
    _In_ ULONG Index,
    _In_ ULONG Percent);

/* Stops starting new work; running callbacks finish, items not started become PkgqCancelled. */
VOID
PkgqCancel(
    _Inout_ PPKGQ_QUEUE Queue);

BOOLEAN
PkgqIsCancelled(
    _In_ PPKGQ_QUEUE Queue);

PKGQ_STATE
PkgqGetState(
    _In_ PPKGQ_QUEUE Queue,
    _In_ ULONG Index);

DWORD
PkgqGetResult(
    _In_ PPKGQ_QUEUE Queue,
    _In_ ULONG Index);

VOID
PkgqDestroy(
    _In_opt_ PPKGQ_QUEUE Queue);

/* The download cache the installers share: one folder per downloaded file, named after a hash of its URL,
 * under %SystemRoot%\Temp, open to SYSTEM and administrators only. A committed file is reused by any installer
 * that downloads the same URL; the installer still verifies it before use. */
#define PKGQ_CACHE_FOLDER L"LiberNT Packages"
#define PKGQ_CACHE_KEEP_DAYS 14

DWORD
PkgqCachePath(
    _In_ PCWSTR Url,
    _In_ PCWSTR FileName,
    _Out_writes_(cchPath) PWSTR Path,
    _In_ SIZE_T cchPath);

BOOLEAN
PkgqCacheReady(
    _In_ PCWSTR Path);

DWORD
PkgqCacheCommit(
    _In_ PCWSTR Path);

VOID
PkgqCacheDiscard(
    _In_ PCWSTR Path);

/* Removes a folder a cached package was extracted to, inside its cache entry. */
VOID
PkgqCacheDiscardFolder(
    _In_ PCWSTR Folder);

VOID
PkgqCacheCleanup(
    _In_ ULONG Days);

BOOLEAN
PkgqDirectoryTrusted(
    _In_ PCWSTR Path);

DWORD
PkgqCreateTrustedDirectory(
    _In_ PCWSTR Path);

DWORD
PkgqAdoptTrustedDirectory(
    _In_ PCWSTR Path);

/* A list of the queue's packages: a summary line, then one row per package with its status icon, name and
 * status, the row's background filled as far as its download went, and filled whole while it installs. */
#define WC_PKGQLISTW L"LiberNT.PackageList"

typedef struct _PKGQ_VIEW_TEXT
{
    PCWSTR SummaryFormat;   /* "%lu of %lu installed" */
    PCWSTR ActiveFormat;    /* "%lu in progress", appended to the summary while work runs */
    PCWSTR PercentFormat;   /* "Downloading %lu%%" */
    PCWSTR State[PkgqStateCount];
    HICON Icons[PkgqStateCount];
} PKGQ_VIEW_TEXT, *PPKGQ_VIEW_TEXT;

/* The strings and icons stay owned by the caller and must outlive the window. */
HWND
PkgqViewCreate(
    _In_ HWND Parent,
    _In_ UINT Id,
    _In_ const RECT *Rect,
    _In_ const PKGQ_VIEW_TEXT *Text,
    _In_opt_ HFONT Font);

int
PkgqViewAddItem(
    _In_ HWND View,
    _In_ PCWSTR Title);

VOID
PkgqViewSetTitle(
    _In_ HWND View,
    _In_ int Item,
    _In_ PCWSTR Title);

VOID
PkgqViewSetState(
    _In_ HWND View,
    _In_ int Item,
    _In_ PKGQ_STATE State,
    _In_ ULONG Percent,
    _In_opt_ PCWSTR Detail);

#ifdef __cplusplus
}
#endif
