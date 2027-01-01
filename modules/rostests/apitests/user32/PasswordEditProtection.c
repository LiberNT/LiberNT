/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that WM_GETTEXT sent across process boundaries to an edit
 *              control with ES_PASSWORD returns no text, both for plain edit
 *              controls and for edit controls created inside a comctl32 v6
 *              activation context (versioned window class registration).
 *              The win32k message dispatch must identify the edit class by its
 *              non-versioned class atom or the protection never engages for
 *              v6-manifested applications.
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winbase.h>
#include <stdio.h>

typedef struct _CHILDRESULT
{
    LONG PlainChars;
    DWORD PlainError;
    LONG V6Chars;
    DWORD V6Error;
} CHILDRESULT, *PCHILDRESULT;

static VOID
RunChild(HWND Plain, HWND V6, HANDLE Pipe)
{
    CHILDRESULT Result;
    WCHAR Buffer[32];
    LRESULT Count;
    DWORD Written;

    ZeroMemory(&Result, sizeof(Result));
    Result.PlainChars = -1;
    Result.V6Chars = -1;

    SetLastError(0);
    ZeroMemory(Buffer, sizeof(Buffer));
    Count = SendMessageW(Plain, WM_GETTEXT, ARRAYSIZE(Buffer), (LPARAM)Buffer);
    Result.PlainChars = (LONG)Count;
    Result.PlainError = GetLastError();
    trace("child: plain edit ret %ld error %lu first %u\n", (long)Count, Result.PlainError, Buffer[0]);

    if (V6)
    {
        SetLastError(0);
        ZeroMemory(Buffer, sizeof(Buffer));
        Count = SendMessageW(V6, WM_GETTEXT, ARRAYSIZE(Buffer), (LPARAM)Buffer);
        Result.V6Chars = (LONG)Count;
        Result.V6Error = GetLastError();
        trace("child: v6 edit ret %ld error %lu first %u\n", (long)Count, Result.V6Error, Buffer[0]);
    }

    WriteFile(Pipe, &Result, sizeof(Result), &Written, NULL);
}

static BOOL
WriteV6Manifest(PCWSTR Path)
{
    static const char Manifest[] =
        "<?xml version='1.0' encoding='UTF-8' standalone='yes'?>"
        "<assembly xmlns='urn:schemas-microsoft-com:asm.v1' manifestVersion='1.0'>"
        "<assemblyIdentity version='1.0.0.0' processorArchitecture='*' "
        "name='PasswordEditProtection' type='win32'/>"
        "<dependency><dependentAssembly>"
        "<assemblyIdentity type='win32' name='Microsoft.Windows.Common-Controls' "
        "version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'/>"
        "</dependentAssembly></dependency>"
        "</assembly>";
    HANDLE File;
    DWORD Written;
    BOOL Ret = FALSE;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File != INVALID_HANDLE_VALUE)
    {
        Ret = WriteFile(File, Manifest, sizeof(Manifest) - 1, &Written, NULL);
        CloseHandle(File);
    }
    return Ret;
}

static HWND
CreateV6Edit(HWND Parent, PCWSTR ManifestPath)
{
    ACTCTXW Act = { sizeof(Act) };
    HANDLE Context;
    ULONG_PTR Cookie = 0;
    HWND Edit = NULL;

    Act.lpSource = ManifestPath;
    Context = CreateActCtxW(&Act);
    if (Context == INVALID_HANDLE_VALUE)
    {
        trace("CreateActCtxW failed, error %lu\n", GetLastError());
        return NULL;
    }
    if (ActivateActCtx(Context, &Cookie))
    {
        Edit = CreateWindowW(L"EDIT", NULL,
                             WS_CHILD | WS_VISIBLE | ES_PASSWORD,
                             230, 44, 160, 24, Parent, NULL, GetModuleHandleW(NULL), NULL);
        DeactivateActCtx(0, Cookie);
    }
    ReleaseActCtx(Context);
    return Edit;
}

START_TEST(PasswordEditProtection)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);
    WNDCLASSW Class = { 0 };
    WCHAR ManifestPath[MAX_PATH];
    WCHAR CommandLine[1024];
    WCHAR SelfPath[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE ReadPipe = NULL, WritePipe = NULL;
    HWND Window = NULL, PlainEdit = NULL, V6Edit = NULL;
    CHILDRESULT Result = { -1, 0, -1, 0 };
    WCHAR Buffer[32];
    LRESULT Chars;
    DWORD Read;
    int i;

    if (Count >= 5 && !strcmp(Arguments[2], "child"))
    {
        HWND Plain = NULL, V6 = NULL;
        HANDLE Pipe;

        if (sscanf(Arguments[3], "%p", &Plain) != 1 ||
            sscanf(Arguments[4], "%p", &V6) != 1 ||
            Count < 6 || sscanf(Arguments[5], "%p", &Pipe) != 1)
            ExitProcess(4);
        RunChild(Plain, V6, Pipe);
        ExitProcess(0);
    }

    /* --- parent setup --- */
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"PasswordEditProtectionClass";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed\n");

    Window = CreateWindowW(Class.lpszClassName, L"PasswordEditProtection",
                           WS_OVERLAPPEDWINDOW, 100, 100, 460, 320,
                           NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "test window creation failed\n");
    if (!Window)
        return;

    PlainEdit = CreateWindowW(L"EDIT", NULL,
                              WS_CHILD | WS_VISIBLE | ES_PASSWORD,
                              230, 10, 160, 24, Window, NULL, GetModuleHandleW(NULL), NULL);
    ok(PlainEdit != NULL, "plain edit creation failed\n");
    SetWindowTextW(PlainEdit, L"s3cr3t");

    GetTempPathW(ARRAYSIZE(ManifestPath), ManifestPath);
    wcscat(ManifestPath, L"pwtest-v6.manifest");
    if (WriteV6Manifest(ManifestPath))
        V6Edit = CreateV6Edit(Window, ManifestPath);
    if (V6Edit)
        SetWindowTextW(V6Edit, L"v6pass");
    else
        skip("v6 activation context edit unavailable\n");

    /* control: same-process read must succeed on both */
    SetLastError(0);
    ZeroMemory(Buffer, sizeof(Buffer));
    Chars = SendMessageW(PlainEdit, WM_GETTEXT, ARRAYSIZE(Buffer), (LPARAM)Buffer);
    ok(Chars == 6, "same-process read plain edit returned %ld, expected 6\n", (long)Chars);
    ok(Buffer[0] == L's', "same-process plain text mismatch\n");

    if (V6Edit)
    {
        ZeroMemory(Buffer, sizeof(Buffer));
        Chars = SendMessageW(V6Edit, WM_GETTEXT, ARRAYSIZE(Buffer), (LPARAM)Buffer);
        ok(Chars == 6, "same-process read v6 edit returned %ld, expected 6\n", (long)Chars);
    }

    /* --- cross-process child --- */
    if (!CreatePipe(&ReadPipe, &WritePipe, &Inherit, 0))
    {
        ok(FALSE, "CreatePipe failed\n");
        goto Done;
    }

    GetModuleFileNameW(NULL, SelfPath, ARRAYSIZE(SelfPath));
    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" PasswordEditProtection child %p %p %p",
             SelfPath, PlainEdit, V6Edit, WritePipe);
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcess failed, error %lu\n", GetLastError());
        goto Done;
    }
    CloseHandle(WritePipe);
    WritePipe = NULL;

    /* pump messages until the child exits: cross-process SendMessage needs it */
    for (i = 0; i < 400; i++)
    {
        MSG Message;

        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
        if (WaitForSingleObject(Process.hProcess, 10) == WAIT_OBJECT_0)
            break;
    }

    ZeroMemory(&Result, sizeof(Result));
    Result.PlainChars = -1;
    Result.V6Chars = -1;
    if (!ReadFile(ReadPipe, &Result, sizeof(Result), &Read, NULL) || Read != sizeof(Result))
    {
        ok(FALSE, "no result received from the child process\n");
    }

    trace("cross-process plain: chars %ld error %lu\n", (long)Result.PlainChars, Result.PlainError);
    ok(Result.PlainChars == 0,
       "cross-process read of plain password edit returned %ld characters, expected 0 (protected)\n",
       (long)Result.PlainChars);
    ok(Result.PlainError == ERROR_ACCESS_DENIED,
       "cross-process read of plain password edit error %lu, expected ERROR_ACCESS_DENIED (Windows 11 behavior)\n",
       Result.PlainError);

    if (V6Edit)
    {
        trace("cross-process v6: chars %ld error %lu\n", (long)Result.V6Chars, Result.V6Error);
        ok(Result.V6Chars == 0,
           "cross-process read of v6 password edit returned %ld characters, expected 0 (protected)\n",
           (long)Result.V6Chars);
        ok(Result.V6Error == ERROR_ACCESS_DENIED,
           "cross-process read of v6 password edit error %lu, expected ERROR_ACCESS_DENIED (Windows 11 behavior)\n",
           Result.V6Error);
    }

    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);

Done:
    if (ReadPipe)
        CloseHandle(ReadPipe);
    if (WritePipe)
        CloseHandle(WritePipe);
    DeleteFileW(ManifestPath);
    if (Window)
        DestroyWindow(Window);
}
