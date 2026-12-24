/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the handles of composition input sinks
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>

#define TARGET_COUNT 5

typedef struct
{
    DWORD Type;
#ifdef _WIN64
    DWORD Padding;
#endif
    HWND hWnd;
    ULONGLONG Reserved[5];
} INPUT_SINK_TARGET;

typedef struct
{
    DWORD Size;
    DWORD Padding;
    INPUT_SINK_TARGET Targets[TARGET_COUNT];
    ULONGLONG Last;
} INPUT_SINK_DESC;

C_ASSERT(sizeof(INPUT_SINK_DESC) == (sizeof(PVOID) == 8 ? 0x128 : 0x100));

/* 32-bit programs must name the size of one of the two forms, 64-bit ones can pass any */
static BOOL
IsAcceptedSize(DWORD Size)
{
    return sizeof(PVOID) == 8 || Size == FIELD_OFFSET(INPUT_SINK_DESC, Targets[4]) || Size == sizeof(INPUT_SINK_DESC);
}

static NTSTATUS (NTAPI *pCreate)(const INPUT_SINK_DESC *, HANDLE *);
static NTSTATUS (NTAPI *pClose)(HANDLE);

START_TEST(CompositionInputSink)
{
    struct { UNICODE_STRING Name; WCHAR Buffer[256]; ULONG Counts[64]; } Type;
    HMODULE Win32u = LoadLibraryW(L"win32u.dll");
    static const DWORD Sizes[] = { 0, 8, 0x40, 0xE8, 0x120, 0x127, 0x128, 0x1000, 0xC8, 0x100 };
    INPUT_SINK_DESC Desc = { sizeof(Desc) };
    NTSTATUS Status;
    HANDLE Handle;
    ULONG Length;
    HWND Window;
    UINT i, j;

    pCreate = (void *)GetProcAddress(Win32u, "NtCreateCompositionInputSink");
    pClose = (void *)GetProcAddress(Win32u, "NtCloseCompositionInputSink");
    ok(pCreate && pClose, "the functions are missing\n");
    if (!pCreate || !pClose)
        return;
    GetDesktopWindow();

    Status = pCreate(NULL, &Handle);
    ok(Status == STATUS_INVALID_PARAMETER, "got 0x%08lx\n", Status);
    Status = pCreate(&Desc, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "got 0x%08lx\n", Status);
    Status = pCreate((const INPUT_SINK_DESC *)0x10, &Handle);
    ok(Status == STATUS_ACCESS_VIOLATION, "got 0x%08lx\n", Status);
    Status = pCreate(&Desc, (HANDLE *)0x10);
    ok(Status == STATUS_ACCESS_VIOLATION, "got 0x%08lx\n", Status);

    for (i = 0; i < 0x140; i += 4)
    {
        Desc.Size = i;
        Handle = NULL;
        Status = pCreate(&Desc, &Handle);
        ok(Status == (IsAcceptedSize(i) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER), "size %x: got 0x%08lx\n", i, Status);
        ok((Handle != NULL) == IsAcceptedSize(i), "size %x: handle %p\n", i, Handle);
        if (!NT_SUCCESS(Status))
            continue;
        Status = pClose(Handle);
        ok(Status == STATUS_SUCCESS, "size %x: got 0x%08lx\n", i, Status);
        Status = pClose(Handle);
        ok(Status == STATUS_INVALID_HANDLE, "size %x: got 0x%08lx for a closed handle\n", i, Status);
    }

    Desc.Size = sizeof(Desc);
    Window = CreateWindowExW(0, L"STATIC", NULL, 0, 0, 0, 9, 9, HWND_MESSAGE, NULL, NULL, NULL);
    for (i = 0; i < TARGET_COUNT; i++)
    {
        for (j = 0; j < 9; j++)
        {
            memset(Desc.Targets, 0, sizeof(Desc.Targets));
            Desc.Targets[i].Type = j < 8 ? j : ~0u;
            Desc.Targets[i].hWnd = Window;
            Status = pCreate(&Desc, &Handle);
            ok(Status == (j <= 2 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER), "target %u of type %lx: got 0x%08lx\n", i,
               Desc.Targets[i].Type, Status);
            if (NT_SUCCESS(Status))
                pClose(Handle);
        }
    }

    for (i = 0; i < TARGET_COUNT; i++)
    {
        for (j = 0; j < ARRAYSIZE(Sizes); j++)
        {
            memset(Desc.Targets, 0, sizeof(Desc.Targets));
            Desc.Targets[i].Type = 9;
            Desc.Size = Sizes[j];
            Status = pCreate(&Desc, &Handle);
            ok(Status == (i < 4 || Sizes[j] >= sizeof(Desc) || !IsAcceptedSize(Sizes[j]) ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS),
               "size %lx, bad target %u: got 0x%08lx\n", Sizes[j], i, Status);
            if (NT_SUCCESS(Status))
                pClose(Handle);
        }
        Desc.Size = sizeof(Desc);
        Desc.Targets[i].Type = 2;
        Desc.Targets[i].hWnd = (HWND)(ULONG_PTR)0x1234;
        Status = pCreate(&Desc, &Handle);
        ok(Status == STATUS_INVALID_PARAMETER, "target %u, bad window: got 0x%08lx\n", i, Status);
        Desc.Targets[i].hWnd = GetDesktopWindow();
        Status = pCreate(&Desc, &Handle);
        ok(Status == STATUS_INVALID_PARAMETER, "target %u, desktop: got 0x%08lx\n", i, Status);
    }
    DestroyWindow(Window);

    memset(Desc.Targets, 0, sizeof(Desc.Targets));
    Status = pCreate(&Desc, &Handle);
    ok(Status == STATUS_SUCCESS, "got 0x%08lx\n", Status);
    memset(&Type, 0, sizeof(Type));
    Status = NtQueryObject(Handle, ObjectTypeInformation, &Type, sizeof(Type), &Length);
    ok(Status == STATUS_SUCCESS, "got 0x%08lx\n", Status);
    ok(Type.Name.Buffer && !wcscmp(Type.Name.Buffer, L"Composition"), "the type is %s\n", wine_dbgstr_w(Type.Name.Buffer));
    ok(CloseHandle(Handle), "error %lu\n", GetLastError());

    Status = pClose(NULL);
    ok(Status == STATUS_INVALID_HANDLE, "got 0x%08lx\n", Status);
    Status = pClose((HANDLE)(ULONG_PTR)0x1234);
    ok(Status == STATUS_INVALID_HANDLE, "got 0x%08lx\n", Status);
    Handle = CreateEventW(NULL, FALSE, FALSE, NULL);
    Status = pClose(Handle);
    ok(Status == STATUS_SUCCESS, "got 0x%08lx for an event\n", Status);
    ok(!CloseHandle(Handle), "the event was still open\n");
}
