/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests BroadcastSystemMessage with messages that carry a pointer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#ifdef _WIN64
#define KERNEL_ADDRESS ((LPARAM)0xFFFF800000000000ULL)
#else
#define KERNEL_ADDRESS ((LPARAM)0x80000000UL)
#endif
#define TEXT_LENGTH 1000

static UINT Awaited;
static ULONG Received, Usable;
static LPARAM Sent;

static LRESULT CALLBACK
ReplyProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    MEMORY_BASIC_INFORMATION Info;
    ULONG i;

    if (!Awaited || Msg != Awaited)
        return DefWindowProcW(hWnd, Msg, wParam, lParam);

    Received++;
    if (lParam != Sent &&
        VirtualQuery((PVOID)lParam, &Info, sizeof(Info)) == sizeof(Info) &&
        Info.State == MEM_COMMIT &&
        (Info.Protect & (PAGE_READWRITE | PAGE_WRITECOPY)))
    {
        Usable++;
        if (Msg != LB_GETITEMRECT)
        {
            for (i = 0; i < TEXT_LENGTH; i++)
                ((PWSTR)lParam)[i] = L'x';
            ((PWSTR)lParam)[TEXT_LENGTH] = 0;
            return TEXT_LENGTH;
        }
    }
    return 0;
}

START_TEST(BroadcastPointer)
{
    static const UINT Messages[] = { LB_GETTEXT, CB_GETLBTEXT, LB_GETITEMRECT };
    static const struct { DWORD Flags; BOOL Delivered; } Modes[] =
    {
        /* Without BSF_FORCEIFHUNG a hung window of another program can end the broadcast */
        { BSF_FORCEIFHUNG, TRUE }, { BSF_FORCEIFHUNG | BSF_SENDNOTIFYMESSAGE, FALSE },
        { BSF_POSTMESSAGE, FALSE }, { BSF_SENDNOTIFYMESSAGE, FALSE }
    };
    static WCHAR Buffer[2048];
    WNDCLASSW Class = { 0 };
    HWND Windows[3];
    MSG Msg;
    ULONG i, j, Kernel;

    Class.lpfnWndProc = ReplyProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"BroadcastPointer";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    for (i = 0; i < _countof(Windows); i++)
    {
        Windows[i] = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, Class.hInstance, NULL);
        ok(Windows[i] != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    }

    for (i = 0; i < _countof(Messages); i++)
    {
        for (j = 0; j < _countof(Modes); j++)
        {
            for (Kernel = 0; Kernel < 2; Kernel++)
            {
                ULONG Expected = Modes[j].Delivered && !Kernel ? _countof(Windows) : 0;
                DWORD Recipients = BSM_APPLICATIONS;

                RtlZeroMemory(Buffer, sizeof(Buffer));
                Received = Usable = 0;
                Sent = Kernel ? KERNEL_ADDRESS : (LPARAM)Buffer;
                Awaited = Messages[i];
                BroadcastSystemMessageW(Modes[j].Flags, &Recipients, Messages[i], 0, Sent);
                while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
                    DispatchMessageW(&Msg);
                Awaited = 0;
                ok(Received == Expected, "Message 0x%x flags 0x%lx kernel address %lu: %lu windows got it, expected %lu\n",
                   Messages[i], Modes[j].Flags, Kernel, Received, Expected);
                ok(Usable == Expected, "Message 0x%x flags 0x%lx kernel address %lu: %lu windows got a buffer of their own, expected %lu\n",
                   Messages[i], Modes[j].Flags, Kernel, Usable, Expected);
            }
        }
    }

    for (i = 0; i < _countof(Windows); i++)
        DestroyWindow(Windows[i]);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
