/*
 * PROJECT:     shell32
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Shell change notification
 * COPYRIGHT:   Copyright 2020 Katayama Hirofumi MZ (katayama.hirofumi.mz@gmail.com)
 */
#pragma once

#include "CDirectoryList.h"

// NOTE: Regard to asynchronous procedure call (APC), please see:
// https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-sleepex

class CDirectoryWatcher
{
public:
    HANDLE m_hDirectory;
    WCHAR m_szDirectoryPath[MAX_PATH];

    static CDirectoryWatcher *Create(HWND hNotifyWnd, LPCWSTR pszDirectoryPath, BOOL fSubTree);
    static void RequestAllWatchersTermination();
    ~CDirectoryWatcher();

    BOOL IsDead();
    BOOL RestartWatching();
    void QuitWatching();
    BOOL RequestAddWatcher();
    BOOL TerminateAndWait();
    void ReadCompletion(DWORD dwErrorCode, DWORD dwNumberOfBytesTransfered);
    void CompleteIo();
    void AddRef();
    void Release();

protected:
    HWND m_hNotifyWnd;
    LONG m_Refs;
    HANDLE m_Terminated;
    BOOL m_fDead;
    BOOL m_fRecursive;
    BOOL m_Watching;
    CDirectoryList m_dir_list;
    OVERLAPPED m_overlapped;
    DWORD m_buffer[0x1000 / sizeof(DWORD)];

    BOOL CreateAPCThread();
    BOOL RequestTermination();
    void CloseDirectory();
    void FinishTermination();
    void ProcessNotification();
    CDirectoryWatcher(HWND hNotifyWnd, LPCWSTR pszDirectoryPath, BOOL fSubTree);
};
