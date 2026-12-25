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
    BOOL RequestTermination();
    void ReadCompletion(DWORD dwErrorCode, DWORD dwNumberOfBytesTransfered);

protected:
    HWND m_hNotifyWnd;
    BOOL m_fDead;
    BOOL m_fRecursive;
    HANDLE m_hThread; // of its own where the folder is slow, it deletes the watcher
    BOOL m_fReading;
    BOOL m_fLost; // the handle belonged to a connection that is gone
    CDirectoryList m_dir_list;
    WCHAR m_szOldName[MAX_PATH]; // of a rename whose new name comes with the next notification
    OVERLAPPED m_overlapped;
    DWORD m_buffer[0x1000 / sizeof(DWORD)];

    BOOL CreateAPCThread();
    void Open();
    void Lose();
    void Discard();
    static unsigned __stdcall SlowThreadProc(void *pParameter);
    void ProcessNotification();
    CDirectoryWatcher(HWND hNotifyWnd, LPCWSTR pszDirectoryPath, BOOL fSubTree);
};
