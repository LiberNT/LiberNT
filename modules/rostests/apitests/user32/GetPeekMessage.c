/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for GetMessage/PeekMessage
 * PROGRAMMERS:     Thomas Faber <thomas.faber@reactos.org>
 */

#include "precomp.h"

void Test_GetMessage(HWND hWnd)
{
    MSG msg;

    SetLastError(DNS_ERROR_RCODE_NXRRSET);

    ok(GetMessage(&msg, hWnd, 0, 0) == -1, "\n");
    ok(GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "GetLastError() = %lu\n", GetLastError());
}

void Test_PeekMessage(HWND hWnd)
{
    MSG msg;

    SetLastError(DNS_ERROR_RCODE_NXRRSET);

    ok(PeekMessage(&msg, hWnd, 0, 0, PM_NOREMOVE) == 0, "\n");
    ok(GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "GetLastError() = %lu\n", GetLastError());
}

static void
CheckPostedMessage(HWND Filter, UINT Message, UINT Flags, HWND Expected, WPARAM Tag)
{
    MSG Msg = {0};
    BOOL Found = PeekMessageW(&Msg, Filter, Message, Message, Flags);

    ok(Found && Msg.hwnd == Expected && Msg.message == Message && Msg.wParam == Tag,
       "Filter %p, flags %#x: expected %p tag %Iu, got %d, %p message %#x tag %Iu\n",
       Filter, Flags, Expected, Tag, Found, Msg.hwnd, Msg.message, Msg.wParam);
}

static void
TestChildFilter(void)
{
    const UINT Message = WM_APP + 1;
    HINSTANCE Instance = GetModuleHandleW(NULL);
    HWND Parent, Child, Grandchild, Popup;
    MSG Msg = {0};
    BOOL Result;

    Parent = CreateWindowW(L"STATIC", NULL, WS_POPUP, 0, 0, 100, 100, NULL, NULL, Instance, NULL);
    ok(Parent != NULL, "Creating parent failed: %lu\n", GetLastError());
    if (!Parent)
        return;

    Popup = CreateWindowW(L"STATIC", NULL, WS_POPUP, 0, 0, 10, 10, Parent, NULL, Instance, NULL);
    Child = CreateWindowW(L"STATIC", NULL, WS_CHILD, 0, 0, 10, 10, Parent, NULL, Instance, NULL);
    Grandchild = CreateWindowW(L"STATIC", NULL, WS_CHILD, 0, 0, 5, 5, Child, NULL, Instance, NULL);
    ok(Popup && Child && Grandchild, "Could not create the window hierarchy\n");
    if (!Popup || !Child || !Grandchild)
        goto cleanup;

    /* A parent filter skips an owned popup and thread messages, preserving their order. */
    ok(PostMessageW(Popup, Message, 1, 0), "Posting to the owned popup failed\n");
    ok(PostThreadMessageW(GetCurrentThreadId(), Message, 2, 0), "Posting to the thread failed\n");
    ok(PostMessageW(Grandchild, Message, 3, 0), "Posting to the grandchild failed\n");
    ok(PostMessageW(Child, Message, 4, 0), "Posting to the child failed\n");
    Result = PostMessageW(Parent, Message, 5, 0);
    ok(Result, "Posting to the parent failed\n");
    if (!Result)
        goto cleanup;

    CheckPostedMessage(Parent, Message, PM_NOREMOVE, Grandchild, 3);
    CheckPostedMessage(Parent, Message, PM_REMOVE, Grandchild, 3);
    CheckPostedMessage(Parent, Message, PM_REMOVE, Child, 4);
    CheckPostedMessage(Parent, Message, PM_REMOVE, Parent, 5);
    Result = PeekMessageW(&Msg, Parent, Message, Message, PM_NOREMOVE);
    ok(!Result, "Unexpected match %p\n", Msg.hwnd);
    CheckPostedMessage(NULL, Message, PM_REMOVE, Popup, 1);
    CheckPostedMessage((HWND)-1, Message, PM_REMOVE, NULL, 2);

    /* An exact match behind the child keeps GetMessage from blocking on a broken filter. */
    ok(PostMessageW(Child, WM_LBUTTONUP, 0, 0), "Posting to the child failed\n");
    Result = PostMessageW(Parent, WM_LBUTTONUP, 0, 0);
    ok(Result, "Posting to the parent failed\n");
    if (Result)
    {
        Result = GetMessageW(&Msg, Parent, WM_LBUTTONUP, WM_LBUTTONUP);
        ok(Result > 0 && Msg.hwnd == Child && Msg.message == WM_LBUTTONUP,
           "GetMessage returned %d, window %p, message %#x\n", Result, Msg.hwnd, Msg.message);
        CheckPostedMessage(Parent, WM_LBUTTONUP, PM_REMOVE, Parent, 0);
    }

cleanup:
    while (PeekMessageW(&Msg, NULL, Message, Message, PM_REMOVE))
        ;
    DestroyWindow(Parent);
}

START_TEST(GetPeekMessage)
{
    HWND hWnd = CreateWindowExW(0, L"EDIT", L"miau", 0, CW_USEDEFAULT, CW_USEDEFAULT,
        CW_USEDEFAULT, CW_USEDEFAULT, NULL, NULL, GetModuleHandle(NULL), NULL);
    ok(hWnd != INVALID_HANDLE_VALUE, "\n");
    /* make sure we pass an invalid handle to GetMessage/PeekMessage */
    ok(DestroyWindow(hWnd), "\n");

    Test_GetMessage(hWnd);
    Test_PeekMessage(hWnd);
    TestChildFilter();
}
