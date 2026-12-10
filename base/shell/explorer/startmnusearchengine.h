/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Asynchronous start menu search corpus scanner
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#pragma once

#define SM2M_SEARCHCOMPLETE (WM_APP + 43)
#define SM2M_SHELLCHANGED   (WM_APP + 44)

#include "startmnusearch.h"

struct SM2SEARCHITEMDATA
{
    CStringW Name;
    CStringW Path;
    CStringW TargetPath;
    CStringW Keywords;
    PIDLIST_ABSOLUTE Pidl;
    ULONG NameHash;
    UINT Category;

    SM2SEARCHITEMDATA();
    ~SM2SEARCHITEMDATA();
    SM2SEARCHITEMDATA(const SM2SEARCHITEMDATA &Other);
    SM2SEARCHITEMDATA(SM2SEARCHITEMDATA &&Other) noexcept;
    SM2SEARCHITEMDATA &operator=(const SM2SEARCHITEMDATA &Other);
    SM2SEARCHITEMDATA &operator=(SM2SEARCHITEMDATA &&Other) noexcept;
};

typedef CAtlArray<SM2SEARCHITEMDATA> SM2SEARCHITEMARRAY;

class CSM2SearchEngine
{
public:
    CSM2SearchEngine();
    ~CSM2SearchEngine();

    BOOL Initialize(HWND NotifyWindow);
    VOID Shutdown();
    UINT RequestSearch(PCWSTR Query);
    UINT CancelSearch();
    VOID InvalidateCorpus();
    VOID NoteLaunch(PCWSTR Name);
    BOOL TakeResults(UINT RequestId, SM2SEARCHITEMARRAY &Results, BOOL *Final);

private:
    CRITICAL_SECTION m_Lock;
    HWND m_NotifyWindow;
    HANDLE m_WakeEvent;
    HANDLE m_ExitEvent;
    HANDLE m_Thread;
    volatile LONG m_RequestId;
    volatile LONG m_CompletedRequestId;
    volatile LONG m_ScanGeneration;
    volatile LONG m_Exit;
    BOOL m_ScanRequested;
    BOOL m_FinalResults;
    CStringW m_PendingQuery;
    SM2SEARCHRANKS m_Ranks;
    SM2SEARCHITEMARRAY m_Corpus;
    SM2SEARCHITEMARRAY m_PublishedResults;

    LONG CurrentRequestId();
    LONG CurrentScanGeneration();
    ULONG LookupRank(ULONG Hash);
    VOID PublishResults(UINT RequestId, SM2SEARCHITEMARRAY &Results, BOOL Final);
    VOID BuildResults(PCWSTR Query, UINT RequestId,
                      const SM2SEARCHITEMARRAY &Items,
                      SM2SEARCHITEMARRAY &Results);
    BOOL ScanCancelled(LONG Generation);
    VOID MaybePublishProgress(const SM2SEARCHITEMARRAY &Items,
                              PCWSTR Query, UINT RequestId, DWORD *LastRefresh);
    VOID AddScanItem(IShellItem *ShellItem, UINT Category,
                     SM2SEARCHITEMARRAY &Items,
                     PCWSTR Query, UINT RequestId, DWORD *LastRefresh);
    VOID CollectScanFolder(IShellItem *Folder, BOOL Recursive, BOOL IncludeFolders,
                           UINT Category, SM2SEARCHITEMARRAY &Items,
                           LONG Generation, PCWSTR Query, UINT RequestId,
                           DWORD *LastRefresh);
    VOID ScanCorpus(SM2SEARCHITEMARRAY &Items, LONG Generation,
                    PCWSTR Query, UINT RequestId);
    DWORD ThreadMain();
    static DWORD WINAPI StaticThreadMain(LPVOID Parameter);
};
