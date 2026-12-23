/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Work for a folder window on a thread of its own
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

/* The window gets the message once the work is done, with the ticket as wParam and the job, which it then releases, as
 * lParam. After Cancel there is no message for work that was not done yet. */
class CBackgroundJob
{
public:
    BOOL Start();
    void Cancel();
    void Release();
    static void ReleaseLate(HWND window, UINT first, UINT last);

protected:
    CBackgroundJob(HWND window, UINT message, ULONG ticket);
    virtual ~CBackgroundJob();
    virtual void Run() = 0;
    BOOL IsCancelled() { return InterlockedCompareExchange(&m_Cancelled, 0, 0); }

    const HWND m_Window;
    const ULONG m_Ticket;

private:
    static DWORD WINAPI ThreadProc(PVOID parameter);

    LONG m_Refs;
    LONG m_Cancelled;
    const UINT m_Message;
    HANDLE m_Thread;
    HMODULE m_Module;
};
