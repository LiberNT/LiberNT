/*
 * PROJECT:     shell32
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Shell change notification
 * COPYRIGHT:   Copyright 2020 Katayama Hirofumi MZ (katayama.hirofumi.mz@gmail.com)
 */
#include "shelldesktop.h"
#include "CDirectoryWatcher.h"
#include <process.h>     // for _beginthreadex
#include <libernt/netfolder.h>
#include <assert.h>      // for assert

WINE_DEFAULT_DEBUG_CHANNEL(shcn);

// Notify filesystem change
static inline void
NotifyFileSystemChange(LONG wEventId, LPCWSTR path1, LPCWSTR path2)
{
    SHChangeNotify(wEventId | SHCNE_INTERRUPT, SHCNF_PATHW | SHCNF_FLUSH, path1, path2);
}

// how long a server that was lost is left alone between two attempts
#define WATCH_AGAIN_FIRST_MS 15000
#define WATCH_AGAIN_LAST_MS 240000

// The handle of the APC thread
static HANDLE s_hThreadAPC = NULL;

// Terminate now?
static BOOL s_fTerminateAllWatchers = FALSE;

// The APC thread function for directory watch
static unsigned __stdcall DirectoryWatcherThreadFuncAPC(void *)
{
    while (!s_fTerminateAllWatchers)
    {
#if 1 // FIXME: This is a HACK
        WaitForSingleObjectEx(GetCurrentThread(), INFINITE, TRUE);
#else
        SleepEx(INFINITE, TRUE);
#endif
    }
    return 0;
}

// The APC procedure to add a CDirectoryWatcher and start the directory watch
static void NTAPI _AddDirectoryProcAPC(ULONG_PTR Parameter)
{
    CDirectoryWatcher *pDirectoryWatcher = (CDirectoryWatcher *)Parameter;
    assert(pDirectoryWatcher != NULL);

    pDirectoryWatcher->RestartWatching();
}

// The APC procedure to request termination of a CDirectoryWatcher
static void NTAPI _RequestTerminationAPC(ULONG_PTR Parameter)
{
    CDirectoryWatcher *pDirectoryWatcher = (CDirectoryWatcher *)Parameter;
    assert(pDirectoryWatcher != NULL);

    pDirectoryWatcher->QuitWatching();
}

// The APC procedure to request termination of all the directory watches
static void NTAPI _RequestAllTerminationAPC(ULONG_PTR Parameter)
{
    s_fTerminateAllWatchers = TRUE;
    CloseHandle(s_hThreadAPC);
    s_hThreadAPC = NULL;
}

CDirectoryWatcher::CDirectoryWatcher(HWND hNotifyWnd, LPCWSTR pszDirectoryPath, BOOL fSubTree)
    : m_hDirectory(INVALID_HANDLE_VALUE)
    , m_hNotifyWnd(hNotifyWnd)
    , m_fDead(FALSE)
    , m_fRecursive(fSubTree)
    , m_hThread(NULL)
    , m_fReading(FALSE)
    , m_fLost(FALSE)
    , m_szOldName()
{
    TRACE("%p, '%S'\n", this, pszDirectoryPath);

    GetFullPathNameW(pszDirectoryPath, _countof(m_szDirectoryPath), m_szDirectoryPath, NULL);
    if (!LntIsSlowPath(m_szDirectoryPath))
        Open();
}

void CDirectoryWatcher::Open()
{
    assert(m_hDirectory == INVALID_HANDLE_VALUE);
    if (!PathIsDirectoryW(m_szDirectoryPath))
        return;
    m_dir_list.RemoveAll();
    m_dir_list.Fill(m_szDirectoryPath, m_fRecursive);

    // open the directory to watch changes (for ReadDirectoryChangesW)
    m_hDirectory = CreateFileW(m_szDirectoryPath, FILE_LIST_DIRECTORY,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               NULL, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
                               NULL);
}

/*static*/ CDirectoryWatcher *
CDirectoryWatcher::Create(HWND hNotifyWnd, LPCWSTR pszDirectoryPath, BOOL fSubTree)
{
    CDirectoryWatcher *pDirectoryWatcher =
        new CDirectoryWatcher(hNotifyWnd, pszDirectoryPath, fSubTree);
    if (pDirectoryWatcher->m_hDirectory == INVALID_HANDLE_VALUE && !LntIsSlowPath(pDirectoryWatcher->m_szDirectoryPath))
    {
        ERR("CreateFileW failed\n");
        delete pDirectoryWatcher;
        pDirectoryWatcher = NULL;
    }
    return pDirectoryWatcher;
}

CDirectoryWatcher::~CDirectoryWatcher()
{
    TRACE("%p, '%S'\n", this, m_szDirectoryPath);

    if (m_hDirectory != INVALID_HANDLE_VALUE)
        CloseHandle(m_hDirectory);
    if (m_hThread)
        CloseHandle(m_hThread);
}

unsigned __stdcall CDirectoryWatcher::SlowThreadProc(void *pParameter)
{
    CDirectoryWatcher *pDirectoryWatcher = (CDirectoryWatcher *)pParameter;

    DWORD dwWait = WATCH_AGAIN_FIRST_MS;

    pDirectoryWatcher->Open();
    if (pDirectoryWatcher->m_hDirectory != INVALID_HANDLE_VALUE)
        pDirectoryWatcher->RestartWatching();
    while (!pDirectoryWatcher->IsDead() || pDirectoryWatcher->m_fReading)
    {
        if (!pDirectoryWatcher->m_fLost)
        {
            SleepEx(INFINITE, TRUE);
            continue;
        }
        pDirectoryWatcher->Open();
        if (pDirectoryWatcher->m_hDirectory != INVALID_HANDLE_VALUE)
        {
            pDirectoryWatcher->m_fLost = FALSE;
            dwWait = WATCH_AGAIN_FIRST_MS;
            // nobody saw what changed in between
            NotifyFileSystemChange(SHCNE_UPDATEDIR, pDirectoryWatcher->m_szDirectoryPath, NULL);
            pDirectoryWatcher->RestartWatching();
        }
        else if (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND)
        {
            pDirectoryWatcher->m_fLost = FALSE;
        }
        else
        {
            SleepEx(dwWait, TRUE);
            dwWait = min(2 * dwWait, WATCH_AGAIN_LAST_MS);
        }
    }
    delete pDirectoryWatcher;
    return 0;
}

// the thread of the watcher opens the folder again
void CDirectoryWatcher::Lose()
{
    assert(m_hThread && !m_fReading);
    CloseHandle(m_hDirectory);
    m_hDirectory = INVALID_HANDLE_VALUE;
    m_szOldName[0] = UNICODE_NULL;
    m_fLost = TRUE;
}

void CDirectoryWatcher::Discard()
{
    assert(m_fDead);
    if (!m_hThread)
        delete this;
}

// convert the file action to an event
static DWORD
ConvertActionToEvent(DWORD Action, BOOL fDir)
{
    switch (Action)
    {
        case FILE_ACTION_ADDED:
            return (fDir ? SHCNE_MKDIR : SHCNE_CREATE);
        case FILE_ACTION_REMOVED:
            return (fDir ? SHCNE_RMDIR : SHCNE_DELETE);
        case FILE_ACTION_MODIFIED:
            return (fDir ? SHCNE_UPDATEDIR : SHCNE_UPDATEITEM);
        case FILE_ACTION_RENAMED_OLD_NAME:
            break;
        case FILE_ACTION_RENAMED_NEW_NAME:
            return (fDir ? SHCNE_RENAMEFOLDER : SHCNE_RENAMEITEM);
        default:
            break;
    }
    return 0;
}

// Notify a filesystem notification using pDirectoryWatcher.
void CDirectoryWatcher::ProcessNotification()
{
    PFILE_NOTIFY_INFORMATION pInfo = (PFILE_NOTIFY_INFORMATION)m_buffer;
    WCHAR szName[MAX_PATH], szPath[MAX_PATH];
    DWORD dwEvent, cbName;
    BOOL fDir;
    TRACE("CDirectoryWatcher::ProcessNotification: enter\n");

    // for each entry in m_buffer
    szPath[0] = 0;
    for (;;)
    {
        // get name (relative from m_szDirectoryPath)
        cbName = pInfo->FileNameLength;
        if (sizeof(szName) - sizeof(UNICODE_NULL) < cbName)
        {
            ERR("pInfo->FileName is longer than szName\n");
            break;
        }
        // NOTE: FILE_NOTIFY_INFORMATION.FileName is not null-terminated.
        ZeroMemory(szName, sizeof(szName));
        CopyMemory(szName, pInfo->FileName, cbName);

        // get full path
        lstrcpynW(szPath, m_szDirectoryPath, _countof(szPath));
        PathAppendW(szPath, szName);

        // convert to long pathname if it contains '~'
        if (StrChrW(szPath, L'~') != NULL)
        {
            if (GetLongPathNameW(szPath, szName, _countof(szName)) &&
                !PathIsRelativeW(szName))
            {
                lstrcpynW(szPath, szName, _countof(szPath));
            }
        }

        // convert action to event
        fDir = PathIsDirectoryW(szPath);
        dwEvent = ConvertActionToEvent(pInfo->Action, fDir);

        if (pInfo->Action == FILE_ACTION_RENAMED_NEW_NAME && !m_szOldName[0])
            dwEvent = fDir ? SHCNE_MKDIR : SHCNE_CREATE;

        // convert SHCNE_DELETE to SHCNE_RMDIR if the path is a directory
        if (!fDir && (dwEvent == SHCNE_DELETE) && m_dir_list.ContainsPath(szPath))
        {
            fDir = TRUE;
            dwEvent = SHCNE_RMDIR;
        }

        // update m_dir_list
        switch (dwEvent)
        {
            case SHCNE_MKDIR:
                if (!PathIsDirectoryW(szPath) || !m_dir_list.AddPath(szPath))
                    dwEvent = 0;
                break;
            case SHCNE_CREATE:
                if (!PathFileExistsW(szPath) || PathIsDirectoryW(szPath))
                    dwEvent = 0;
                break;
            case SHCNE_RENAMEFOLDER:
                if (!PathIsDirectoryW(szPath) || !m_dir_list.RenamePath(m_szOldName, szPath))
                    dwEvent = 0;
                break;
            case SHCNE_RENAMEITEM:
                if (!PathFileExistsW(szPath) || PathIsDirectoryW(szPath))
                    dwEvent = 0;
                break;
            case SHCNE_RMDIR:
                if (PathIsDirectoryW(szPath) || !m_dir_list.DeletePath(szPath))
                    dwEvent = 0;
                break;
            case SHCNE_DELETE:
                if (PathFileExistsW(szPath))
                    dwEvent = 0;
                break;
        }

        if (dwEvent != 0)
        {
            // notify
            if (dwEvent == SHCNE_RENAMEITEM || dwEvent == SHCNE_RENAMEFOLDER)
                NotifyFileSystemChange(dwEvent, m_szOldName, szPath);
            else
                NotifyFileSystemChange(dwEvent, szPath, NULL);
        }
        else if (pInfo->Action == FILE_ACTION_RENAMED_OLD_NAME)
        {
            // save path for next FILE_ACTION_RENAMED_NEW_NAME
            lstrcpynW(m_szOldName, szPath, MAX_PATH);
        }

        if (pInfo->Action == FILE_ACTION_RENAMED_NEW_NAME)
            m_szOldName[0] = UNICODE_NULL;

        if (pInfo->NextEntryOffset == 0)
            break; // there is no next entry

        // go next entry
        pInfo = (PFILE_NOTIFY_INFORMATION)((LPBYTE)pInfo + pInfo->NextEntryOffset);
    }

    TRACE("CDirectoryWatcher::ProcessNotification: leave\n");
}

void CDirectoryWatcher::ReadCompletion(DWORD dwErrorCode, DWORD dwNumberOfBytesTransfered)
{
    assert(m_fReading);
    m_fReading = FALSE;

    // If the FSD doesn't support directory change notifications, there's no
    // no need to retry and requeue notification
    if (dwErrorCode == ERROR_INVALID_FUNCTION)
    {
        ERR("ERROR_INVALID_FUNCTION\n");
        return;
    }

    // Also, if the notify operation was canceled (like, user moved to another
    // directory), then, don't requeue notification.
    if (dwErrorCode == ERROR_OPERATION_ABORTED)
    {
        TRACE("ERROR_OPERATION_ABORTED\n");
        if (IsDead())
            Discard();
        else if (m_hThread)
            Lose();
        return;
    }

    // is this watch dead?
    if (IsDead())
    {
        TRACE("IsDead()\n");
        Discard();
        return;
    }

    // a handle of a lost connection fails every request at once
    if (m_hThread && dwErrorCode != ERROR_SUCCESS && dwErrorCode != ERROR_NOTIFY_ENUM_DIR)
    {
        TRACE("'%S': error %lu\n", m_szDirectoryPath, dwErrorCode);
        Lose();
        return;
    }

    // This likely means overflow, so force whole directory refresh.
    if (dwNumberOfBytesTransfered == 0)
    {
        m_szOldName[0] = UNICODE_NULL;
        // do notify a SHCNE_UPDATEDIR
        NotifyFileSystemChange(SHCNE_UPDATEDIR, m_szDirectoryPath, NULL);
    }
    else
    {
        // do notify
        ProcessNotification();
    }

    // restart a watch
    RestartWatching();
}

// The completion routine of ReadDirectoryChangesW.
static void CALLBACK
_NotificationCompletion(DWORD dwErrorCode,
                        DWORD dwNumberOfBytesTransfered,
                        LPOVERLAPPED lpOverlapped)
{
    // MSDN: The hEvent member of the OVERLAPPED structure is not used by the
    // system in this case, so you can use it yourself. We do just this, storing
    // a pointer to the working struct in the overlapped structure.
    CDirectoryWatcher *pDirectoryWatcher = (CDirectoryWatcher *)lpOverlapped->hEvent;
    assert(pDirectoryWatcher != NULL);

    pDirectoryWatcher->ReadCompletion(dwErrorCode, dwNumberOfBytesTransfered);
}

// convert events to notification filter
static DWORD
GetFilterFromEvents(DWORD fEvents)
{
    // FIXME
    return (FILE_NOTIFY_CHANGE_FILE_NAME |
            FILE_NOTIFY_CHANGE_DIR_NAME |
            FILE_NOTIFY_CHANGE_CREATION |
            FILE_NOTIFY_CHANGE_SIZE |
            FILE_NOTIFY_CHANGE_ATTRIBUTES);
}

// Restart a watch by using ReadDirectoryChangesW function
BOOL CDirectoryWatcher::RestartWatching()
{
    if (IsDead())
    {
        Discard();
        return FALSE; // the watch is dead
    }

    // initialize the buffer and the overlapped
    ZeroMemory(m_buffer, sizeof(m_buffer));
    ZeroMemory(&m_overlapped, sizeof(m_overlapped));
    m_overlapped.hEvent = (HANDLE)this;

    // start the directory watch
    DWORD dwFilter = GetFilterFromEvents(SHCNE_ALLEVENTS);
    if (!ReadDirectoryChangesW(m_hDirectory, m_buffer, sizeof(m_buffer),
                               m_fRecursive, dwFilter, NULL,
                               &m_overlapped, _NotificationCompletion))
    {
        ERR("ReadDirectoryChangesW for '%S' failed (error: %ld)\n",
            m_szDirectoryPath, GetLastError());
        if (m_hThread && GetLastError() != ERROR_INVALID_FUNCTION)
            Lose();
        return FALSE; // failure
    }
    m_fReading = TRUE;

    // a server keeps a deleted folder until its last handle is closed, and may not end a watch that started too late
    if (m_hThread && !PathIsDirectoryW(m_szDirectoryPath))
        CancelIo(m_hDirectory);

    return TRUE; // success
}

BOOL CDirectoryWatcher::CreateAPCThread()
{
    if (s_hThreadAPC != NULL)
        return TRUE;

    unsigned tid;
    s_fTerminateAllWatchers = FALSE;
    s_hThreadAPC = (HANDLE)_beginthreadex(NULL, 0, DirectoryWatcherThreadFuncAPC,
                                          NULL, 0, &tid);
    return s_hThreadAPC != NULL;
}

BOOL CDirectoryWatcher::RequestAddWatcher()
{
    if (LntIsSlowPath(m_szDirectoryPath))
    {
        unsigned tid;

        assert(!m_hThread);
        m_hThread = (HANDLE)_beginthreadex(NULL, 0, SlowThreadProc, this, CREATE_SUSPENDED, &tid);
        if (!m_hThread)
            return FALSE;
        ResumeThread(m_hThread);
        return TRUE;
    }

    // create an APC thread for directory watching
    if (!CreateAPCThread())
        return FALSE;

    // request adding the watch
    QueueUserAPC(_AddDirectoryProcAPC, s_hThreadAPC, (ULONG_PTR)this);
    return TRUE;
}

BOOL CDirectoryWatcher::RequestTermination()
{
    if (m_hThread)
    {
        CancelSynchronousIo(m_hThread);
        return QueueUserAPC(_RequestTerminationAPC, m_hThread, (ULONG_PTR)this) != 0;
    }

    if (s_hThreadAPC)
    {
        QueueUserAPC(_RequestTerminationAPC, s_hThreadAPC, (ULONG_PTR)this);
        return TRUE;
    }

    return FALSE;
}

/*static*/ void CDirectoryWatcher::RequestAllWatchersTermination()
{
    if (!s_hThreadAPC)
        return;

    // request termination of all directory watches
    QueueUserAPC(_RequestAllTerminationAPC, s_hThreadAPC, (ULONG_PTR)NULL);
}

void CDirectoryWatcher::QuitWatching()
{
    m_fDead = TRUE;
    m_hNotifyWnd = NULL;
    CancelIo(m_hDirectory);
}

BOOL CDirectoryWatcher::IsDead()
{
    if (m_hNotifyWnd && !::IsWindow(m_hNotifyWnd))
    {
        m_hNotifyWnd = NULL;
        m_fDead = TRUE;
        CancelIo(m_hDirectory);
    }
    return m_fDead;
}
