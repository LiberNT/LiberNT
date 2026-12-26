/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Work for a folder window on a thread of its own
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "cabinet.h"
#include "backgroundjob.h"

#define NDEBUG
#include <debug.h>

CBackgroundJob::CBackgroundJob(HWND window, UINT message, ULONG ticket) :
    m_Window(window), m_Ticket(ticket), m_Refs(1), m_Cancelled(FALSE), m_Message(message), m_Thread(NULL), m_Module(NULL)
{
}

CBackgroundJob::~CBackgroundJob()
{
    if (m_Thread)
        CloseHandle(m_Thread);
}

/* the caller's reference stays with the caller, whatever comes of it */
BOOL
CBackgroundJob::Start()
{
    ASSERT(!m_Thread);
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)ThreadProc, &m_Module))
        return FALSE;
    m_Thread = CreateThread(NULL, 0, ThreadProc, this, CREATE_SUSPENDED, NULL);
    if (!m_Thread)
    {
        FreeLibrary(m_Module);
        return FALSE;
    }
    InterlockedIncrement(&m_Refs);
    ResumeThread(m_Thread);
    return TRUE;
}

void
CBackgroundJob::Release()
{
    LONG refs = InterlockedDecrement(&m_Refs);

    ASSERT(refs >= 0);
    if (!refs)
        delete this;
}

void
CBackgroundJob::ReleaseLate(HWND window, UINT first, UINT last)
{
    MSG late;

    while (PeekMessageW(&late, window, first, last, PM_REMOVE))
    {
        /* WM_QUIT passes every filter, after all other messages */
        if (late.message == WM_QUIT)
        {
            PostQuitMessage((int)late.wParam);
            break;
        }
        ASSERT(late.message >= first && late.message <= last);
        ASSERT(late.lParam);
        ((CBackgroundJob *)late.lParam)->Release();
    }
}

/* the thread stops at its next step where the server cannot be asked to forget the call */
void
CBackgroundJob::Cancel()
{
    InterlockedExchange(&m_Cancelled, TRUE);
    if (m_Thread)
        CancelSynchronousIo(m_Thread);
}

DWORD WINAPI
CBackgroundJob::ThreadProc(PVOID parameter)
{
    CBackgroundJob *job = (CBackgroundJob *)parameter;
    HMODULE module = job->m_Module;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    job->Run();
    if (SUCCEEDED(hr))
        CoUninitialize();
    if (job->IsCancelled() || !PostMessageW(job->m_Window, job->m_Message, job->m_Ticket, (LPARAM)job))
        job->Release();
    FreeLibraryAndExitThread(module, 0);
}
