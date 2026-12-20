/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for AttachThreadInput
 * PROGRAMMERS:     Giannis Adamopoulos
 */

#include "precomp.h"
#include <tlhelp32.h>

typedef struct {
    DWORD tid;
    HANDLE hThread;
    HWND hWnd;
    WCHAR* Desktop;
    HANDLE StartEvent;
    HANDLE QueueStatusEvent;
    DWORD LastQueueStatus;

    MSG_CACHE cache;
} THREAD_DATA;

static THREAD_DATA data[6];
static HHOOK hMouseHookLL = NULL;
static HHOOK hKbdHookLL = NULL;


#define EXPECT_FOREGROUND(expected) ok(GetForegroundWindow() == expected, \
                                       "Expected hwnd%d at the foreground, got hwnd%d\n", \
                                       get_iwnd(expected), get_iwnd(GetForegroundWindow()));

#define EXPECT_ACTIVE(expected) ok(GetActiveWindow() == expected, \
                                   "Expected hwnd%d to be active, got hwnd%d\n", \
                                   get_iwnd(expected), get_iwnd(GetActiveWindow()));

/*
 *  Helper functions
 */

static int get_iwnd(HWND hWnd)
{
    if(hWnd == data[0].hWnd) return 0;
    else if(hWnd == data[1].hWnd) return 1;
    else if(hWnd == data[2].hWnd) return 2;
    else if(hWnd == data[3].hWnd) return 3;
    else if(hWnd == data[4].hWnd) return 4;
    else return -1;
}

LRESULT CALLBACK TestProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    int iwnd = get_iwnd(hWnd);

    if (message == WM_APP + 1)
        return (LRESULT)SetActiveWindow(hWnd);
    if(iwnd >= 0 && message > 0 && message < WM_APP && message != WM_TIMER)
        record_message(&data[iwnd].cache, iwnd, message, SENT, wParam,0);

    return DefWindowProc(hWnd, message, wParam, lParam);
}

static void FlushMessages()
{
    MSG msg;
    LRESULT res;

    while (PeekMessage( &msg, 0, 0, 0, PM_REMOVE ))
    {
        int iwnd = get_iwnd(msg.hwnd);
        if( iwnd >= 0 && msg.message > 0 && msg.message < WM_APP && msg.message != WM_TIMER)
            record_message(&data[0].cache, iwnd, msg.message, POST, msg.wParam,0);
        DispatchMessageA( &msg );
    }

    /* Use SendMessage to sync with the other queues */
    res = SendMessageTimeout(data[1].hWnd, WM_APP, 0,0, SMTO_NORMAL, 1000, NULL);
    ok (res != ERROR_TIMEOUT, "SendMessageTimeout timed out\n");
    res = SendMessageTimeout(data[2].hWnd, WM_APP, 0,0, SMTO_NORMAL, 1000, NULL);
    ok (res != ERROR_TIMEOUT, "SendMessageTimeout timed out\n");
    res = SendMessageTimeout(data[3].hWnd, WM_APP, 0,0, SMTO_NORMAL, 1000, NULL);
    ok (res != ERROR_TIMEOUT, "SendMessageTimeout timed out\n");
    res = SendMessageTimeout(data[4].hWnd, WM_APP, 0,0, SMTO_NORMAL, 1000, NULL);
    ok (res != ERROR_TIMEOUT, "SendMessageTimeout timed out\n");
}

static DWORD WINAPI thread_proc(void *param)
{
    THREAD_DATA* current_data = (THREAD_DATA*)param;
    MSG msg;
    HDESK hdesk = NULL;
    int iwnd;

    if(current_data->Desktop)
    {
        hdesk = CreateDesktopW(current_data->Desktop, NULL, NULL, 0, DESKTOP_ALL_ACCESS, NULL );
        SetThreadDesktop(hdesk);
    }

    /* create test window */
    current_data->hWnd = CreateWindowW(L"TestClass", L"test", WS_OVERLAPPEDWINDOW,
                                       100, 100, 500, 500, NULL, NULL, 0, NULL);
    SetEvent( current_data->StartEvent );

    iwnd = get_iwnd(current_data->hWnd);

    /* Use MsgWaitForMultipleObjects to let the thread process apcs */
    while( GetMessage(&msg, 0,0,0) )
    {
        if(msg.message > 0 && msg.message < WM_APP && msg.message != WM_TIMER )
            record_message(&data[iwnd].cache, iwnd, msg.message, POST, msg.wParam,0);
        DispatchMessage(&msg);
    }

    if(hdesk)
        CloseDesktop(hdesk);

    return 0;
}

BOOL CreateTestThread(int i, WCHAR* Desktop)
{
    DWORD ret;

    data[i].StartEvent = CreateEventW(NULL, 0, 0, NULL);
    data[i].Desktop = Desktop;
    data[i].hThread = CreateThread(NULL, 0, thread_proc, &data[i], 0, &data[i].tid);
    if(!data[i].hThread) goto fail;
    ret = WaitForSingleObject(data[i].StartEvent, 1000);
    CloseHandle(data[i].StartEvent);
    if(ret == WAIT_TIMEOUT)
    {
fail:
        win_skip("child thread failed to initialize\n");
        return FALSE;
    }
    return TRUE;
}

static LRESULT CALLBACK MouseLLHookProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    LRESULT ret;
    MSLLHOOKSTRUCT* params = (MSLLHOOKSTRUCT*) lParam;

    ret = CallNextHookEx(hMouseHookLL, nCode, wParam, lParam);

    if((params->flags & LLKHF_INJECTED) == 0)
        return TRUE;

    return ret;
}

LRESULT CALLBACK KbdLLHookProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    LRESULT ret;
    KBDLLHOOKSTRUCT* params = (KBDLLHOOKSTRUCT*) lParam;

    ret = CallNextHookEx(hMouseHookLL, nCode, wParam, lParam);

    if((params->flags & LLKHF_INJECTED) == 0)
        return TRUE;

    return ret;
}

BOOLEAN InitThreads()
{
    /* Create a LL hook that drops any physical keyboard and mouse action
       and prevent the user from interfering with the test results */
    if(!IsDebuggerPresent())
    {
        hMouseHookLL = SetWindowsHookExW(WH_MOUSE_LL, MouseLLHookProc, GetModuleHandleW( NULL ), 0);
        ok(hMouseHookLL!=NULL,"failed to set hook\n");
        hKbdHookLL = SetWindowsHookExW(WH_KEYBOARD_LL, KbdLLHookProc, GetModuleHandleW( NULL ), 0);
        ok(hKbdHookLL!=NULL,"failed to set hook\n");
    }

    /* create test clases */
    RegisterSimpleClass(TestProc, L"TestClass");

    memset(&data[0], 0, sizeof(data[0]));

    data[0].tid = GetCurrentThreadId();

    /* create test window */
    data[0].hWnd = CreateWindowW(L"TestClass", L"test", WS_OVERLAPPEDWINDOW,
                                 100, 100, 500, 500, NULL, NULL, 0, NULL);
    if(!data[0].hWnd)
    {
        win_skip("CreateWindowW failed\n");
        return FALSE;
    }

    /* create thread1(same desktop) */
    if(!CreateTestThread(1, NULL)) return FALSE;

    /* create thread2(same desktop) */
    if(!CreateTestThread(2, NULL)) return FALSE;

    /* create thread3(different desktop) */
    if(!CreateTestThread(3, L"ThreadTestDesktop")) return FALSE;

    /* create thread4(different desktop) */
    if(!CreateTestThread(4, L"ThreadTestDesktop")) return FALSE;

    return TRUE;
}

static void cleanup_attachments()
{
    int i,j;
    BOOL ret;

    for(i = 0; i< 4; i++)
    {
        for(j = 0; j< 4; j++)
        {
            ret = AttachThreadInput(data[i].tid,data[j].tid, FALSE);
            ok(ret==0, "expected AttachThreadInput to fail\n");
        }
    }
}




/*
 *  The actual tests
 */

void Test_SimpleParameters()
{
    BOOL ret;
    /* FIXME: acording to msdn xp doesn't set last error but vista+ does*/

    /* test wrong thread */
    ret = AttachThreadInput( 0, 1, TRUE);
    ok(ret==0, "expected AttachThreadInput to fail\n");

    /* test same thread */
    ret = AttachThreadInput( data[1].tid, data[1].tid, TRUE);
    ok(ret==0, "expected AttachThreadInput to fail\n");

    /* try to attach to a thread on another desktop*/
    ret = AttachThreadInput( data[2].tid,data[3].tid, TRUE);
    ok(ret==0, "expected AttachThreadInput to fail\n");
    if(ret == 1 )
        AttachThreadInput( data[2].tid,data[3].tid, FALSE);

    /* test other desktop to this */
    ret = AttachThreadInput( data[3].tid,data[2].tid, TRUE);
    ok(ret==0, "expected AttachThreadInput to fail\n");
    if(ret == 1 )
        AttachThreadInput( data[3].tid,data[2].tid, FALSE);

    /* attach two threads that are both in ThreadTestDesktop */
    {
        /* Attach thread 3 and 4 */
        ret = AttachThreadInput( data[3].tid,data[4].tid, TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");

        /* cleanup previous attachment */
        ret = AttachThreadInput( data[3].tid,data[4].tid, FALSE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
    }

    {
        /* Attach thread 1 and 2 */
        ret = AttachThreadInput( data[1].tid,data[2].tid, TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");

        /* attach already attached*/
        ret = AttachThreadInput( data[1].tid,data[2].tid, TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");

        /* attach in the opposite order */
        ret = AttachThreadInput( data[2].tid,data[1].tid, TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");

        /* Now try to detach 0 from 1 */
        ret = AttachThreadInput( data[0].tid,data[1].tid, FALSE);
        ok(ret==0, "expected AttachThreadInput to fail\n");

        /* also try to detach 3 from 2 */
        ret = AttachThreadInput( data[3].tid,data[2].tid, FALSE);
        ok(ret==0, "expected AttachThreadInput to fail\n");

        /* cleanup previous attachment */
        ret = AttachThreadInput( data[1].tid,data[2].tid, FALSE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");

        ret = AttachThreadInput( data[2].tid,data[1].tid, FALSE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");

        ret = AttachThreadInput( data[1].tid,data[2].tid, FALSE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
    }

    /* test triple attach */
    {
        ret = AttachThreadInput( data[0].tid, data[1].tid, TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
        ret = AttachThreadInput( data[1].tid, data[2].tid, TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");

        /* try to detach 2 and 0 */
        ret = AttachThreadInput( data[0].tid, data[2].tid, FALSE);
        ok(ret==0, "expected AttachThreadInput to fail\n");
        ret = AttachThreadInput( data[2].tid, data[0].tid, FALSE);
        ok(ret==0, "expected AttachThreadInput to fail\n");

        /* try to to attach 0 to 2. it works! */
        ret = AttachThreadInput( data[0].tid, data[2].tid, TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");

        ret = AttachThreadInput( data[0].tid, data[2].tid, FALSE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");

        /* detach in inverse order */
        ret = AttachThreadInput( data[0].tid, data[1].tid, FALSE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
        ret = AttachThreadInput( data[1].tid, data[2].tid, FALSE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
    }

    /* test detaching in thread cleanup */
    {
        ret = AttachThreadInput( data[0].tid, data[1].tid, TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
        ret = AttachThreadInput( data[0].tid, data[1].tid, TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
        ret = AttachThreadInput( data[1].tid, data[2].tid, TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
        ret = AttachThreadInput( data[1].tid, data[2].tid, TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");

        TerminateThread(data[1].hThread, 0);

        ret = AttachThreadInput( data[0].tid, data[1].tid, FALSE);
        ok(ret==0, "expected AttachThreadInput to fail\n");
        ret = AttachThreadInput( data[1].tid, data[2].tid, FALSE);
        ok(ret==0, "expected AttachThreadInput to fail\n");

        /* Create Thread1 again */
        CreateTestThread(1, NULL);
    }

}

void Test_Focus() //Focus Active Capture Foreground Capture
{
    BOOL ret;

    trace("Thread hWnd0 0x%p hWnd1 0x%p\n",data[0].hWnd, data[1].hWnd);
    /* Window 1 is in the foreground */
    SetForegroundWindow(data[1].hWnd);
    SetActiveWindow(data[0].hWnd);
    FlushMessages();

    EXPECT_FOREGROUND(data[1].hWnd);
    EXPECT_ACTIVE(data[0].hWnd);

    /* attach thread 0 to 1 */
    {
        ret = AttachThreadInput( data[0].tid, data[1].tid , TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
        FlushMessages();

        EXPECT_FOREGROUND(data[1].hWnd);
        EXPECT_ACTIVE(data[1].hWnd);

        ret = AttachThreadInput( data[0].tid, data[1].tid , FALSE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
    }

    EXPECT_FOREGROUND(data[1].hWnd);
    EXPECT_ACTIVE(0);

    SetForegroundWindow(data[1].hWnd);
    SetActiveWindow(data[0].hWnd);
    FlushMessages();

    EXPECT_FOREGROUND(data[1].hWnd);
    EXPECT_ACTIVE(data[0].hWnd);

    /* attach thread 1 to 0 */
    {
        ret = AttachThreadInput( data[1].tid, data[0].tid , TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
        FlushMessages();

        EXPECT_FOREGROUND(data[1].hWnd);
        EXPECT_ACTIVE(data[1].hWnd);

        ret = AttachThreadInput( data[1].tid, data[0].tid , FALSE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
    }

    /* Window 0 is in the foreground */
    SetForegroundWindow(data[0].hWnd);
    SetActiveWindow(data[1].hWnd);
    FlushMessages();

    EXPECT_FOREGROUND(data[0].hWnd);
    EXPECT_ACTIVE(data[0].hWnd);

    /* attach thread 0 to 1 */
    {
        ret = AttachThreadInput( data[0].tid, data[1].tid , TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
        FlushMessages();

        EXPECT_FOREGROUND(data[0].hWnd);
        EXPECT_ACTIVE(data[0].hWnd);

        SetForegroundWindow(data[0].hWnd);
        SetActiveWindow(data[1].hWnd);
        FlushMessages();

        EXPECT_FOREGROUND(data[1].hWnd);
        EXPECT_ACTIVE(data[1].hWnd);

        ret = AttachThreadInput( data[0].tid, data[1].tid , FALSE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
    }

    EXPECT_FOREGROUND(data[1].hWnd);
    EXPECT_ACTIVE(0);

    SetForegroundWindow(data[0].hWnd);
    SetActiveWindow(data[1].hWnd);
    FlushMessages();

    EXPECT_FOREGROUND(data[0].hWnd);
    EXPECT_ACTIVE(data[0].hWnd);

    /* attach thread 1 to 0 */
    {
        ret = AttachThreadInput( data[1].tid, data[0].tid , TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
        FlushMessages();

        EXPECT_FOREGROUND(data[0].hWnd);
        EXPECT_ACTIVE(data[0].hWnd);

        SetForegroundWindow(data[0].hWnd);
        SetActiveWindow(data[1].hWnd);
        FlushMessages();

        EXPECT_FOREGROUND(data[1].hWnd);
        EXPECT_ACTIVE(data[1].hWnd);

        ret = AttachThreadInput( data[1].tid, data[0].tid , FALSE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
    }
}

/* test some functions like PostMessage and SendMessage that shouldn't be affected */
void Test_UnaffectedMessages()
{
    BOOL ret;
    LRESULT res;

    EMPTY_CACHE_(&data[0].cache);
    EMPTY_CACHE_(&data[1].cache);

    /* test that messages posted before and after attachment are unaffected
       and that we don't receive a meassage from a window we shouldn't */
    PostMessage(data[0].hWnd, WM_USER, 0,0);
    PostMessage(data[1].hWnd, WM_USER, 1,0);

    {
        MSG_ENTRY Thread0_chain[]={
          {0,WM_USER, POST, 0, 0},
          {0,WM_USER, POST, 2, 0},
          {0,0}};
        MSG_ENTRY Thread1_chain[]={
          {1,WM_USER, POST, 1, 0},
          {1,WM_USER, POST, 3, 0},
          {0,0}};

        ret = AttachThreadInput( data[1].tid, data[0].tid , TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");

        PostMessage(data[0].hWnd, WM_USER, 2,0);
        PostMessage(data[1].hWnd, WM_USER, 3,0);

        FlushMessages();
        Sleep(100);

        COMPARE_CACHE_(&data[0].cache, Thread0_chain);
        COMPARE_CACHE_(&data[1].cache, Thread1_chain);

        ret = AttachThreadInput( data[1].tid, data[0].tid , FALSE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
    }

    /* test messages send to the wrong thread */
    res = SendMessageTimeout(data[0].hWnd, WM_USER, 0,0, SMTO_NORMAL, 1000, NULL);
    ok (res != ERROR_TIMEOUT, "SendMessageTimeout timed out\n");
    res = SendMessageTimeout(data[1].hWnd, WM_USER, 1,0, SMTO_NORMAL, 1000, NULL);
    ok (res != ERROR_TIMEOUT, "SendMessageTimeout timed out\n");

    {
        MSG_ENTRY Thread0_chain[]={
          {0,WM_USER, SENT, 0, 0},
          {0,WM_USER, SENT, 2, 0},
          {0,0}};
        MSG_ENTRY Thread1_chain[]={
          {1,WM_USER, SENT, 1, 0},
          {1,WM_USER, SENT, 3, 0},
          {1,WM_MOUSEMOVE, SENT, 0, 0},
          {0,0}};

        ret = AttachThreadInput( data[2].tid, data[1].tid , TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");

        res = SendMessageTimeout(data[0].hWnd, WM_USER, 2,0, SMTO_NORMAL, 1000, NULL);
        ok (res != ERROR_TIMEOUT, "SendMessageTimeout timed out\n");
        res = SendMessageTimeout(data[1].hWnd, WM_USER, 3,0, SMTO_NORMAL, 1000, NULL);
        ok (res != ERROR_TIMEOUT, "SendMessageTimeout timed out\n");

        /* Try to send a fake input message */
        res = SendMessageTimeout(data[1].hWnd, WM_MOUSEMOVE, 0,0, SMTO_NORMAL, 1000, NULL);
        ok (res != ERROR_TIMEOUT, "SendMessageTimeout timed out\n");

        COMPARE_CACHE_(&data[0].cache, Thread0_chain);
        COMPARE_CACHE_(&data[1].cache, Thread1_chain);

        ret = AttachThreadInput( data[2].tid, data[1].tid , FALSE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
    }

    /* todo: test keyboard layout that shouldn't be affected */
}

void Test_SendInput()
{
    MSG_ENTRY Thread1_chain[]={
          {1,WM_KEYDOWN, POST, VK_SHIFT, 0},
          {1,WM_KEYUP, POST, VK_SHIFT, 0},
          {0,0}};
    MSG_ENTRY Thread0_chain[]={
          {0,WM_KEYDOWN, POST, VK_SHIFT, 0},
          {0,WM_KEYUP, POST, VK_SHIFT, 0},
          {0,0}};

    BOOL ret;

    //trace("Thread hWnd0 0x%p hWnd1 0x%p\n",data[0].hWnd, data[1].hWnd);

    /* First try sending input without attaching. It will go to the foreground */
    {
        SetForegroundWindow(data[1].hWnd);
        SetActiveWindow(data[0].hWnd);

        ok(GetForegroundWindow() == data[1].hWnd, "wrong foreground got 0x%p\n",GetForegroundWindow());
        ok(GetActiveWindow() == data[0].hWnd, "wrong active got 0x%p\n",GetActiveWindow());

        FlushMessages();
        EMPTY_CACHE_(&data[0].cache);
        EMPTY_CACHE_(&data[1].cache);

        keybd_event(VK_SHIFT, 0,0,0);
        keybd_event(VK_SHIFT, 0,KEYEVENTF_KEYUP,0);
        Sleep(100);
        FlushMessages();

        COMPARE_CACHE_(&data[0].cache, empty_chain);
        COMPARE_CACHE_(&data[1].cache, Thread1_chain);
    }

    /* Next attach and send input. It will go to the same thread as before */
    { //                          from           to
        ret = AttachThreadInput( data[1].tid, data[0].tid , TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");

        FlushMessages();
        EMPTY_CACHE_(&data[0].cache);
        EMPTY_CACHE_(&data[1].cache);

        keybd_event(VK_SHIFT, 0,0,0);
        keybd_event(VK_SHIFT, 0,KEYEVENTF_KEYUP,0);
        Sleep(100);
        FlushMessages();

        COMPARE_CACHE_(&data[0].cache, empty_chain);
        COMPARE_CACHE_(&data[1].cache, Thread1_chain);
    }

    /* Now set foreground and active again. Input will go to thread 0 */
    {
        SetForegroundWindow(data[1].hWnd);
        SetActiveWindow(data[0].hWnd);
        FlushMessages();

        ok(GetForegroundWindow() == data[0].hWnd, "wrong foreground got 0x%p\n",GetForegroundWindow());
        ok(GetActiveWindow() == data[0].hWnd, "wrong active got 0x%p\n",GetActiveWindow());

        EMPTY_CACHE_(&data[0].cache);
        EMPTY_CACHE_(&data[1].cache);

        keybd_event(VK_SHIFT, 0,0,0);
        keybd_event(VK_SHIFT, 0,KEYEVENTF_KEYUP,0);
        Sleep(100);
        FlushMessages();

        COMPARE_CACHE_(&data[0].cache, Thread0_chain);
        COMPARE_CACHE_(&data[1].cache, empty_chain);

        ret = AttachThreadInput( data[1].tid, data[0].tid , FALSE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
    }

    /* Attach in the opposite order and send input */
    {
        ret = AttachThreadInput( data[0].tid, data[1].tid , TRUE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");

        FlushMessages();
        EMPTY_CACHE_(&data[0].cache);
        EMPTY_CACHE_(&data[1].cache);

        keybd_event(VK_SHIFT, 0,0,0);
        keybd_event(VK_SHIFT, 0,KEYEVENTF_KEYUP,0);
        Sleep(100);
        FlushMessages();

        COMPARE_CACHE_(&data[0].cache, Thread0_chain);
        COMPARE_CACHE_(&data[1].cache, empty_chain);
    }

    /* Now set foreground and active again. Input will go to thread 0 */
    {
        SetForegroundWindow(data[1].hWnd);
        SetActiveWindow(data[0].hWnd);
        FlushMessages();

        ok(GetForegroundWindow() == data[0].hWnd, "wrong foreground got 0x%p\n",GetForegroundWindow());
        ok(GetActiveWindow() == data[0].hWnd, "wrong active got 0x%p\n",GetActiveWindow());

        EMPTY_CACHE_(&data[0].cache);
        EMPTY_CACHE_(&data[1].cache);

        keybd_event(VK_SHIFT, 0,0,0);
        keybd_event(VK_SHIFT, 0,KEYEVENTF_KEYUP,0);
        Sleep(100);
        FlushMessages();

        COMPARE_CACHE_(&data[0].cache, Thread0_chain);
        COMPARE_CACHE_(&data[1].cache, empty_chain);

        ret = AttachThreadInput( data[0].tid, data[1].tid , FALSE);
        ok(ret==1, "expected AttachThreadInput to succeed\n");
    }
}

typedef struct
{
    HANDLE ReadyEvent;
    HANDLE SwitchEvent;
    HANDLE SwitchedEvent;
    HANDLE ExitEvent;
    HDESK hdesk;
    BOOL SwitchResult;
    DWORD SwitchError;
} DESKTOP_SWITCH_DATA;

static DWORD WINAPI desktop_switch_proc(void *param)
{
    DESKTOP_SWITCH_DATA *sd = param;
    MSG msg;

    PeekMessageW(&msg, NULL, 0, 0, PM_NOREMOVE);
    SetEvent(sd->ReadyEvent);
    WaitForSingleObject(sd->SwitchEvent, INFINITE);
    SetLastError(0xdeadbeef);
    sd->SwitchResult = SetThreadDesktop(sd->hdesk);
    sd->SwitchError = GetLastError();
    SetEvent(sd->SwitchedEvent);
    WaitForSingleObject(sd->ExitEvent, INFINITE);
    return 0;
}

static DWORD WINAPI queue_partner_proc(void *param)
{
    MSG msg;

    PeekMessageW(&msg, NULL, 0, 0, PM_NOREMOVE);
    SetEvent((HANDLE)param);
    while (GetMessageW(&msg, NULL, 0, 0))
        DispatchMessageW(&msg);
    return 0;
}

static HANDLE StartSwitchThread(DESKTOP_SWITCH_DATA *sd, HDESK hdesk, DWORD *tid)
{
    HANDLE hThread;

    memset(sd, 0, sizeof(*sd));
    sd->hdesk = hdesk;
    sd->ReadyEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    sd->SwitchEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    sd->SwitchedEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    sd->ExitEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    hThread = CreateThread(NULL, 0, desktop_switch_proc, sd, 0, tid);
    ok(hThread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    if (hThread)
        WaitForSingleObject(sd->ReadyEvent, INFINITE);
    return hThread;
}

static void SwitchThreadDesktop(DESKTOP_SWITCH_DATA *sd)
{
    SetEvent(sd->SwitchEvent);
    WaitForSingleObject(sd->SwitchedEvent, INFINITE);
    ok(sd->SwitchResult, "SetThreadDesktop failed, error %lu\n", sd->SwitchError);
}

static void StopSwitchThread(DESKTOP_SWITCH_DATA *sd, HANDLE hThread)
{
    DWORD code = 0xdeadbeef;

    SetEvent(sd->ExitEvent);
    ok(WaitForSingleObject(hThread, INFINITE) == WAIT_OBJECT_0, "switch thread did not exit\n");
    ok(GetExitCodeThread(hThread, &code) && code == 0, "switch thread exit code %lu\n", code);
    CloseHandle(hThread);
    CloseHandle(sd->ReadyEvent);
    CloseHandle(sd->SwitchEvent);
    CloseHandle(sd->SwitchedEvent);
    CloseHandle(sd->ExitEvent);
}

void Test_DesktopSwitchAfterAttach()
{
    DESKTOP_SWITCH_DATA sd;
    HANDLE hSwitch, hPartner, hReady;
    DWORD SwitchTid, PartnerTid, code = 0xdeadbeef;
    HDESK hdesk;
    BOOL ret;

    hdesk = CreateDesktopW(L"AttachSwitchDesktop", NULL, NULL, 0, DESKTOP_ALL_ACCESS, NULL);
    ok(hdesk != NULL, "CreateDesktopW failed, error %lu\n", GetLastError());
    if (!hdesk)
        return;

    SetForegroundWindow(data[0].hWnd);
    ok(GetForegroundWindow() == data[0].hWnd, "hwnd0 is not at the foreground, got 0x%p\n", GetForegroundWindow());

    hSwitch = StartSwitchThread(&sd, hdesk, &SwitchTid);
    if (hSwitch)
    {
        ret = AttachThreadInput(SwitchTid, data[0].tid, TRUE);
        ok(ret == TRUE, "AttachThreadInput failed, error %lu\n", GetLastError());

        SwitchThreadDesktop(&sd);
        ok(GetForegroundWindow() == data[0].hWnd,
           "the attached thread switching desktop changed the foreground to 0x%p\n", GetForegroundWindow());

        SetForegroundWindow(data[0].hWnd);
        ok(GetForegroundWindow() == data[0].hWnd, "hwnd0 is not at the foreground, got 0x%p\n", GetForegroundWindow());

        StopSwitchThread(&sd, hSwitch);

        ok(GetForegroundWindow() == data[0].hWnd,
           "the attached thread exiting on another desktop changed the foreground to 0x%p\n", GetForegroundWindow());

        SetLastError(0xdeadbeef);
        ret = AttachThreadInput(SwitchTid, data[0].tid, FALSE);
        ok(ret == FALSE, "detaching an exited thread succeeded\n");
    }

    hReady = CreateEventW(NULL, FALSE, FALSE, NULL);
    hPartner = CreateThread(NULL, 0, queue_partner_proc, hReady, 0, &PartnerTid);
    ok(hPartner != NULL, "CreateThread failed, error %lu\n", GetLastError());
    if (!hPartner)
    {
        CloseHandle(hReady);
        CloseDesktop(hdesk);
        return;
    }
    WaitForSingleObject(hReady, INFINITE);
    CloseHandle(hReady);

    hSwitch = StartSwitchThread(&sd, hdesk, &SwitchTid);
    if (hSwitch)
    {
        ret = AttachThreadInput(SwitchTid, PartnerTid, TRUE);
        ok(ret == TRUE, "AttachThreadInput failed, error %lu\n", GetLastError());

        SwitchThreadDesktop(&sd);

        ret = AttachThreadInput(SwitchTid, PartnerTid, TRUE);
        ok(ret == FALSE, "AttachThreadInput across desktops succeeded\n");

        SetLastError(0xdeadbeef);
        ret = AttachThreadInput(SwitchTid, PartnerTid, FALSE);
        ok(ret == FALSE, "detaching across desktops succeeded\n");
        ok(GetLastError() == ERROR_ACCESS_DENIED, "expected ERROR_ACCESS_DENIED, got %lu\n", GetLastError());

        StopSwitchThread(&sd, hSwitch);

        ret = AttachThreadInput(SwitchTid, PartnerTid, FALSE);
        ok(ret == FALSE, "detaching an exited thread succeeded\n");
    }

    ret = AttachThreadInput(PartnerTid, GetCurrentThreadId(), TRUE);
    ok(ret == TRUE, "AttachThreadInput failed, error %lu\n", GetLastError());
    ret = AttachThreadInput(PartnerTid, GetCurrentThreadId(), FALSE);
    ok(ret == TRUE, "AttachThreadInput detach failed, error %lu\n", GetLastError());

    ret = PostThreadMessageW(PartnerTid, WM_QUIT, 0, 0);
    ok(ret == TRUE, "PostThreadMessageW failed, error %lu\n", GetLastError());
    ok(WaitForSingleObject(hPartner, INFINITE) == WAIT_OBJECT_0, "partner thread did not exit\n");
    ok(GetExitCodeThread(hPartner, &code) && code == 0, "partner thread exit code %lu\n", code);
    CloseHandle(hPartner);
    CloseDesktop(hdesk);
}

static BOOL CALLBACK count_windows_proc(HWND hwnd, LPARAM lParam)
{
    (*(ULONG *)lParam)++;
    return TRUE;
}

void Test_OtherSessionThreads()
{
    HANDLE hSnap;
    THREADENTRY32 te;
    DWORD MySession = 0, Session = 0, LastPid = 0, LastSession = 0;
    BOOL LastValid = FALSE, ret;
    ULONG Tested = 0, Posted = 0, WrongError = 0, Enumerated = 0, EnumSucceeded = 0, Attached = 0;
    DWORD FirstBadTid = 0, Error;
    ULONG Count;

    ok(ProcessIdToSessionId(GetCurrentProcessId(), &MySession), "ProcessIdToSessionId failed, error %lu\n", GetLastError());

    Count = 0;
    SetLastError(0xdeadbeef);
    ret = EnumThreadWindows(0xfffffffc, count_windows_proc, (LPARAM)&Count);
    trace("EnumThreadWindows on a nonexistent thread ID returned %d, error %lu, %lu callbacks\n", ret, GetLastError(), Count);

    hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    ok(hSnap != INVALID_HANDLE_VALUE, "CreateToolhelp32Snapshot failed, error %lu\n", GetLastError());
    if (hSnap == INVALID_HANDLE_VALUE)
        return;

    te.dwSize = sizeof(te);
    for (ret = Thread32First(hSnap, &te); ret; ret = Thread32Next(hSnap, &te))
    {
        if (te.th32OwnerProcessID == 0)
            continue;
        if (te.th32OwnerProcessID != LastPid)
        {
            LastPid = te.th32OwnerProcessID;
            LastValid = ProcessIdToSessionId(LastPid, &Session);
            LastSession = Session;
        }
        if (!LastValid || LastSession == MySession)
            continue;

        Tested++;

        SetLastError(0xdeadbeef);
        if (PostThreadMessageW(te.th32ThreadID, WM_NULL, 0, 0))
        {
            Posted++;
            if (!FirstBadTid) FirstBadTid = te.th32ThreadID;
        }
        else
        {
            Error = GetLastError();
            if (Error != ERROR_INVALID_THREAD_ID)
            {
                WrongError++;
                if (!FirstBadTid) FirstBadTid = te.th32ThreadID;
                trace("PostThreadMessageW to tid %lu (session %lu) failed with %lu\n", te.th32ThreadID, LastSession, Error);
            }
        }

        Count = 0;
        if (EnumThreadWindows(te.th32ThreadID, count_windows_proc, (LPARAM)&Count))
            EnumSucceeded++;
        if (Count)
        {
            Enumerated++;
            if (!FirstBadTid) FirstBadTid = te.th32ThreadID;
        }

        if (AttachThreadInput(GetCurrentThreadId(), te.th32ThreadID, TRUE))
        {
            Attached++;
            if (!FirstBadTid) FirstBadTid = te.th32ThreadID;
            AttachThreadInput(GetCurrentThreadId(), te.th32ThreadID, FALSE);
        }
    }
    CloseHandle(hSnap);

    if (!Tested)
    {
        skip("No thread of another session is visible from session %lu\n", MySession);
        return;
    }

    trace("Tested %lu threads of other sessions from session %lu\n", Tested, MySession);
    ok(Posted == 0, "PostThreadMessageW reached %lu threads of other sessions (first tid %lu)\n", Posted, FirstBadTid);
    ok(WrongError == 0, "PostThreadMessageW failed with an error other than ERROR_INVALID_THREAD_ID for %lu threads\n", WrongError);
    ok(Enumerated == 0, "EnumThreadWindows enumerated windows of %lu threads of other sessions (first tid %lu)\n", Enumerated, FirstBadTid);
    ok(EnumSucceeded == Tested, "EnumThreadWindows returned FALSE for %lu threads of other sessions\n", Tested - EnumSucceeded);
    ok(Attached == 0, "AttachThreadInput attached to %lu threads of other sessions (first tid %lu)\n", Attached, FirstBadTid);
}

static void GetSharing(char *Out)
{
    int x, y;

    for (y = 0; y < 3; y++)
    {
        SendMessageW(data[y].hWnd, WM_APP + 1, 0, 0);
        for (x = 0; x < 3; x++)
        {
            GUITHREADINFO Info = {sizeof(Info)};

            GetGUIThreadInfo(data[x].tid, &Info);
            *Out++ = Info.hwndActive == data[y].hWnd ? '1' : '0';
        }
        *Out++ = ' ';
    }
    Out[-1] = 0;
}

void Test_AttachChains()
{
    static const struct
    {
        int Attach[4];
        int Detach[4];
        const char *Attached;
        const char *OneDetached;
    } Tests[] =
    {
        {{0, 1, 1, 2}, {0, 1, 1, 2}, "111 111 111", "100 011 011"},
        {{0, 1, 2, 1}, {0, 1, 2, 1}, "111 111 111", "100 011 011"},
        {{0, 1, 2, 0}, {0, 1, 2, 0}, "111 111 111", "101 010 101"},
        {{0, 1, 1, 0}, {0, 1, 1, 0}, "110 110 001", "110 110 001"},
        {{0, 1, 1, 2}, {1, 2, 0, 1}, "111 111 111", "110 110 001"},
        {{0, 1, 2, 0}, {2, 0, 0, 1}, "111 111 111", "110 110 001"},
    };
    char Sharing[16];
    unsigned i;
    int j;

    GetSharing(Sharing);
    ok(!strcmp(Sharing, "100 010 001"), "Threads share queues before the test: %s\n", Sharing);
    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        for (j = 0; j < 4; j += 2)
            ok(AttachThreadInput(data[Tests[i].Attach[j]].tid, data[Tests[i].Attach[j + 1]].tid, TRUE),
               "Test %u: attaching %d to %d failed with %lu\n", i, Tests[i].Attach[j], Tests[i].Attach[j + 1], GetLastError());
        GetSharing(Sharing);
        ok(!strcmp(Sharing, Tests[i].Attached), "Test %u: after attaching, sharing %s, expected %s\n", i, Sharing, Tests[i].Attached);
        ok(AttachThreadInput(data[Tests[i].Detach[0]].tid, data[Tests[i].Detach[1]].tid, FALSE),
           "Test %u: detaching %d from %d failed with %lu\n", i, Tests[i].Detach[0], Tests[i].Detach[1], GetLastError());
        GetSharing(Sharing);
        ok(!strcmp(Sharing, Tests[i].OneDetached), "Test %u: after one detach, sharing %s, expected %s\n", i, Sharing, Tests[i].OneDetached);
        ok(AttachThreadInput(data[Tests[i].Detach[2]].tid, data[Tests[i].Detach[3]].tid, FALSE),
           "Test %u: detaching %d from %d failed with %lu\n", i, Tests[i].Detach[2], Tests[i].Detach[3], GetLastError());
        GetSharing(Sharing);
        ok(!strcmp(Sharing, "100 010 001"), "Test %u: after both detaches, sharing %s\n", i, Sharing);
    }
}

static BOOL Attach(int From, int To, BOOL Link)
{
    return AttachThreadInput(data[From].tid, data[To].tid, Link);
}

static void cleanup_extra_thread()
{
    int i;

    for (i = 0; i < 5; i++)
    {
        AttachThreadInput(data[i].tid, data[5].tid, FALSE);
        AttachThreadInput(data[5].tid, data[i].tid, FALSE);
    }
}

void Test_AttachGroupToGroup()
{
    char Sharing[16];

    ok(Attach(0, 1, TRUE), "attaching 0 to 1 failed with %lu\n", GetLastError());
    ok(Attach(2, 5, TRUE), "attaching 2 to 5 failed with %lu\n", GetLastError());
    GetSharing(Sharing);
    ok(!strcmp(Sharing, "110 110 001"), "two pairs share %s\n", Sharing);
    ok(Attach(1, 2, TRUE), "joining the pairs failed with %lu\n", GetLastError());
    GetSharing(Sharing);
    ok(!strcmp(Sharing, "111 111 111"), "the joined pairs share %s\n", Sharing);
    ok(Attach(1, 2, FALSE), "splitting the pairs failed with %lu\n", GetLastError());
    GetSharing(Sharing);
    ok(!strcmp(Sharing, "110 110 001"), "the split pairs share %s\n", Sharing);
    ok(Attach(0, 1, FALSE), "detaching 0 from 1 failed with %lu\n", GetLastError());
    ok(Attach(2, 5, FALSE), "detaching 2 from 5 failed with %lu\n", GetLastError());
    GetSharing(Sharing);
    ok(!strcmp(Sharing, "100 010 001"), "after detaching the pairs, sharing %s\n", Sharing);
}

void Test_AttachTwice()
{
    char Sharing[16];
    BOOL Ret;

    ok(Attach(1, 2, TRUE), "attaching 1 to 2 failed with %lu\n", GetLastError());
    ok(Attach(1, 2, TRUE), "attaching 1 to 2 again failed with %lu\n", GetLastError());
    ok(Attach(1, 2, FALSE), "detaching 1 from 2 failed with %lu\n", GetLastError());
    GetSharing(Sharing);
    ok(!strcmp(Sharing, "100 011 011"), "after one of two detaches, sharing %s\n", Sharing);
    SetLastError(0xdeadbeef);
    Ret = Attach(1, 2, FALSE);
    ok(Ret, "the second detach failed with %lu\n", GetLastError());
    GetSharing(Sharing);
    ok(!strcmp(Sharing, "100 010 001"), "after both detaches, sharing %s\n", Sharing);
}

void Test_ChainThreadExit()
{
    char Sharing[16];

    ok(Attach(1, 5, TRUE), "attaching 1 to 5 failed with %lu\n", GetLastError());
    ok(Attach(5, 2, TRUE), "attaching 5 to 2 failed with %lu\n", GetLastError());
    GetSharing(Sharing);
    ok(!strcmp(Sharing, "100 011 011"), "threads linked through a third share %s\n", Sharing);
    if (!PostThreadMessageW(data[5].tid, WM_QUIT, 0, 0))
    {
        ok(0, "PostThreadMessage failed with %lu\n", GetLastError());
        return;
    }
    if (WaitForSingleObject(data[5].hThread, 30000) != WAIT_OBJECT_0)
    {
        ok(0, "the linking thread did not end\n");
        return;
    }
    GetSharing(Sharing);
    ok(!strcmp(Sharing, "100 010 001"), "after the linking thread ended, sharing %s\n", Sharing);
    ok(!Attach(1, 2, FALSE), "1 and 2 were still attached after the linking thread ended\n");
}

START_TEST(AttachThreadInput)
{
    if(!InitThreads())
        return;

    Test_SimpleParameters();
    cleanup_attachments();
    Test_Focus();
    cleanup_attachments();
    Test_UnaffectedMessages();
    cleanup_attachments();
    Test_SendInput();
    cleanup_attachments();
    Test_AttachChains();
    cleanup_attachments();
    if (CreateTestThread(5, NULL))
    {
        Test_AttachGroupToGroup();
        cleanup_extra_thread();
        cleanup_attachments();
        Test_AttachTwice();
        cleanup_attachments();
        Test_ChainThreadExit();
        cleanup_extra_thread();
        cleanup_attachments();
    }
    Test_DesktopSwitchAfterAttach();
    Test_OtherSessionThreads();

    if(hMouseHookLL)
        UnhookWindowsHookEx(hMouseHookLL);
    if(hKbdHookLL)
        UnhookWindowsHookEx(hKbdHookLL);

    /* Stop all threads and exit gratefully */
    PostThreadMessage(data[1].tid, WM_QUIT,0,0);
    PostThreadMessage(data[2].tid, WM_QUIT,0,0);
    PostThreadMessage(data[3].tid, WM_QUIT,0,0);
    PostThreadMessage(data[4].tid, WM_QUIT,0,0);
}

